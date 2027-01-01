#pragma once
#include "core/WindowsApi.h"
#include <ws2tcpip.h>
#include <bcrypt.h>
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"bcrypt.lib")
#include <algorithm>
#include <cstring>
#include <vector>
#include <cstdint>
#include <string>
#include "core/racing/Names.h"
#include "core/lobby/Control.h"

namespace ghost::lan
{
constexpr DWORD timeout=2000;
using Secret=std::array<BYTE,32>;
// The relay permits 1400 bytes including the header, nonce and tag.
constexpr size_t payloadBytes=1356;
struct Header
{
    uint64_t stamp;
    DWORD magic;
    BYTE from, to, runner, version;
};
#pragma pack(push,4)
struct Datagram
{
    Header header;
    BYTE nonce[12], tag[16], payload[payloadBytes];
};
#pragma pack(pop)
static_assert(sizeof(Header)==16 && sizeof(Datagram)==1400);

class Cipher
{
    BCRYPT_ALG_HANDLE provider{};
    BCRYPT_KEY_HANDLE key{};
public:
    Cipher()=default;
    bool ready() const { return key!=nullptr; }
    Cipher(const Cipher&)=delete;
    Cipher& operator=(const Cipher&)=delete;
    void close()
    {
        if (key) BCryptDestroyKey(key);
        if (provider) BCryptCloseAlgorithmProvider(provider,0);
        provider=nullptr;
        key=nullptr;
    }
    bool open(Secret& secret)
    {
        return BCryptOpenAlgorithmProvider(&provider,BCRYPT_AES_ALGORITHM,nullptr,0)>=0 &&
            BCryptSetProperty(provider,BCRYPT_CHAINING_MODE,
                (PUCHAR)BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM),0)>=0 &&
            BCryptGenerateSymmetricKey(provider,&key,nullptr,0,secret.data(),32,0)>=0;
    }
    template<class Packet,class Payload>
    bool crypt(Packet& d, Payload& s, bool send) const
    {
        static_assert(sizeof(Payload)==sizeof(d.payload));
        if (!key || (send && BCryptGenRandom(nullptr,d.nonce,sizeof(d.nonce),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0))
            return false;
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce=d.nonce;
        info.cbNonce=sizeof(d.nonce);
        info.pbTag=d.tag;
        info.cbTag=sizeof(d.tag);
        info.pbAuthData=reinterpret_cast<PUCHAR>(&d.header);
        info.cbAuthData=sizeof(d.header);
        ULONG done{};
        auto data=reinterpret_cast<PUCHAR>(&s);
        auto result=send ? BCryptEncrypt(key,data,sizeof(s),&info,nullptr,0,d.payload,sizeof(s),&done,0)
                         : BCryptDecrypt(key,d.payload,sizeof(s),&info,nullptr,0,data,sizeof(s),&done,0);
        return result>=0 && done==sizeof(s);
    }
    // For data of any size. The caller chooses a nonce it never uses for other data.
    bool crypt(BYTE (&nonce)[12],BYTE (&tag)[16],const BYTE* in,BYTE* out,ULONG size,bool seal) const
    {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce=nonce;
        info.cbNonce=sizeof(nonce);
        info.pbTag=tag;
        info.cbTag=sizeof(tag);
        ULONG done{};
        const auto from=const_cast<PUCHAR>(in);
        const auto result=!key ? -1 : seal ? BCryptEncrypt(key,from,size,&info,nullptr,0,out,size,&done,0)
                                           : BCryptDecrypt(key,from,size,&info,nullptr,0,out,size,&done,0);
        return result>=0 && done==size;
    }
};

inline bool privateAddress(in_addr addr)
{
    const auto ip=ntohl(addr.s_addr);
    return ip>>24==127 || ip>>24==10 || ip>>16==0xC0A8 || ip>>20==0xAC1;
}
inline uint64_t wallTime()
{
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;
}

// Internet relay (relay.py). RelayRoom commits to the host's token.
// The host's hello lists a
// digest of each guest token so only invited guests can use their slot.
using RelayId=std::array<BYTE,16>;
struct RelayConfig
{
    bool enabled{};
    SOCKADDR_INET address{};      // IPv4 or IPv6 relay endpoint
    RelayId room{}, token{};
    RelayId guests[capacity]{};   // host only: slot digests, [0] unused
    // auto: UDP, then TCP to the same address and port when the relay has
    // not answered within three seconds (UDP blocked or not forwarded).
    enum Transport : BYTE { automatic, udpOnly, tcpOnly } transport=automatic;
};
#pragma pack(push,1)
struct RelayUp { DWORD magic; BYTE version, from, to, zero; RelayId room, token; };
struct RelayDown { DWORD magic; BYTE version, from, to, zero; };
#pragma pack(pop)
static_assert(sizeof(RelayUp)==40 && sizeof(RelayDown)==8);
constexpr DWORD relayUpMagic=0x4C525247, relayDownMagic=0x44525247; // "GRRL", "GRRD"
constexpr BYTE relayVersion=1, relayHello=255;
// TCP carries the same packets, each after a 2-byte big-endian length.
constexpr DWORD relayTcpAfter=3000, relayTcpRetry=3000;
constexpr size_t relayTcpQueue=65536;
inline int addressLength(const SOCKADDR_INET& a)
{
    return a.si_family==AF_INET6 ? int(sizeof(sockaddr_in6)) : int(sizeof(sockaddr_in));
}
inline bool sameAddress(const SOCKADDR_INET& a,const SOCKADDR_INET& b)
{
    if (a.si_family!=b.si_family) return false;
    if (a.si_family==AF_INET)
        return a.Ipv4.sin_port==b.Ipv4.sin_port && a.Ipv4.sin_addr.s_addr==b.Ipv4.sin_addr.s_addr;
    return a.si_family==AF_INET6 && a.Ipv6.sin6_port==b.Ipv6.sin6_port &&
        !memcmp(&a.Ipv6.sin6_addr,&b.Ipv6.sin6_addr,sizeof(IN6_ADDR));
}

struct Config
{
    int slot{}, port{};
    in_addr host{};
    Secret keys[capacity]{};
    RunnerNames names{};
    RelayConfig relay{};
    // Room code guests: no fixed slot. keys[0] is the room's join key and
    // the host or relay assigns a seat. Hosts with keys[0] accept joins.
    bool join{};
};

// Lower-case hex of exactly 2*size digits.
inline bool parseHex(const wchar_t* hex,size_t length,BYTE* out,size_t size)
{
    if (length!=2*size) return false;
    for (size_t k=0;k<2*size;++k)
    {
        const auto c=hex[k];
        const int v=c>=L'0' && c<=L'9' ? c-L'0' : c>=L'a' && c<=L'f' ? c-L'a'+10 : -1;
        if (v<0) return false;
        out[k/2]=BYTE(out[k/2]*16+v);
    }
    return true;
}
// A DNS name such as relay.example.com. Letters, digits, '-' and '.' only.
inline bool hostName(const wchar_t* name)
{
    const size_t n=wcslen(name);
    if (!n || n>63 || name[0]==L'-' || name[0]==L'.' || name[n-1]==L'-' || name[n-1]==L'.')
        return false;
    for (size_t k=0;k<n;++k)
    {
        const auto c=name[k];
        if (!((c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') || (c>=L'0' && c<=L'9') || c==L'-' || c==L'.'))
            return false;
    }
    return true;
}
// Resolve on connect. Windows orders results by RFC 6724, so an IPv6 address is
// tried first only when this PC has working IPv6. Blocks briefly on lookup.
inline bool resolveRelay(const wchar_t* name,int port,SOCKADDR_INET& out)
{
    if (!hostName(name)) return false;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2),&wsa)) return false;
    ADDRINFOW hints{}, *list{};
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_DGRAM;
    hints.ai_protocol=IPPROTO_UDP;
    bool ok=false;
    if (!GetAddrInfoW(name,nullptr,&hints,&list))
    {
        for (auto* a=list;a && !ok;a=a->ai_next)
        {
            if (a->ai_family==AF_INET6 && a->ai_addrlen>=sizeof(sockaddr_in6))
            {
                out={};
                memcpy(&out.Ipv6,a->ai_addr,sizeof(sockaddr_in6));
                out.Ipv6.sin6_port=htons(u_short(port));
                ok=true;
            }
            else if (a->ai_family==AF_INET && a->ai_addrlen>=sizeof(sockaddr_in))
            {
                out={};
                memcpy(&out.Ipv4,a->ai_addr,sizeof(sockaddr_in));
                out.Ipv4.sin_port=htons(u_short(port));
                ok=true;
            }
        }
        FreeAddrInfoW(list);
    }
    WSACleanup();
    return ok;
}
inline bool loadRelay(const wchar_t* path,Config& cfg)
{
    wchar_t text[68]{};
    auto read=[&](const wchar_t* field,RelayId& id) {
        id={};
        const auto len=GetPrivateProfileStringW(L"LAN",field,L"",text,68,path);
        const bool ok=parseHex(text,len,id.data(),id.size()) && id!=RelayId{};
        SecureZeroMemory(text,sizeof(text));
        return ok;
    };
    // IPv4 "203.0.113.5:29571" or IPv6 "[2001:db8::1]:29571".
    wchar_t address[64]{};
    GetPrivateProfileStringW(L"LAN",L"Relay",L"",address,64,path);
    auto colon=wcsrchr(address,L':');
    if (!colon) return false;
    *colon=0;
    const wchar_t* digits=colon+1;
    if (!*digits || wcsspn(digits,L"0123456789")!=wcslen(digits) || wcslen(digits)>5) return false;
    const int port=_wtoi(digits);
    auto& relay=cfg.relay.address;
    relay={};
    const size_t length=wcslen(address);
    if (address[0]==L'[')
    {
        if (length<3 || address[length-1]!=L']') return false;
        address[length-1]=0;
        relay.si_family=AF_INET6;
        relay.Ipv6.sin6_port=htons(u_short(port));
        if (InetPtonW(AF_INET6,address+1,&relay.Ipv6.sin6_addr)!=1) return false;
    }
    else if (InetPtonW(AF_INET,address,&relay.Ipv4.sin_addr)==1)
    {
        relay.si_family=AF_INET;
        relay.Ipv4.sin_port=htons(u_short(port));
        cfg.host=relay.Ipv4.sin_addr;
    }
    else if (!resolveRelay(address,port,relay))
        return false;
    else if (relay.si_family==AF_INET)
        cfg.host=relay.Ipv4.sin_addr;
    if (port<1024 || port>65535 ||
        !read(L"RelayRoom",cfg.relay.room) || !read(L"RelayToken",cfg.relay.token))
        return false;
    cfg.port=port;
    wchar_t mode[8]{};
    GetPrivateProfileStringW(L"LAN",L"RelayTransport",L"auto",mode,8,path);
    if (!_wcsicmp(mode,L"udp")) cfg.relay.transport=RelayConfig::udpOnly;
    else if (!_wcsicmp(mode,L"tcp")) cfg.relay.transport=RelayConfig::tcpOnly;
    else if (_wcsicmp(mode,L"auto")) return false;
    if (!cfg.slot)
        for (int i=1;i<capacity;++i)
        {
            wchar_t field[]=L"RelayGuest0";
            field[10]=wchar_t(L'0'+i);
            if (GetPrivateProfileStringW(L"LAN",field,L"",text,68,path) && !read(field,cfg.relay.guests[i]))
                return false;
        }
    cfg.relay.enabled=true;
    return true;
}
static_assert(capacity==std::tuple_size_v<RunnerNames>);
// Names are cosmetic and optional. Keep 1-12 printable ASCII characters
// the HUD font can draw. Anything else falls back to the slot number.
inline void loadNames(const wchar_t* path,RunnerNames& names)
{
    for (int i=0;i<capacity;++i)
    {
        wchar_t field[]=L"Name0", text[32]{};
        field[4]=wchar_t(L'0'+i);
        const auto len=GetPrivateProfileStringW(L"LAN",field,L"",text,32,path);
        cleanName(text,len,names[i]);
    }
}
// Room codes share one secret. Key 0 protects seat requests and key i
// (1-7) seat i, so every holder of the code can take any free seat.
inline bool roomKeys(const Secret& secret,Config& cfg)
{
    BCRYPT_ALG_HANDLE alg{};
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) return false;
    bool ok=true;
    for (int i=0;i<capacity && ok;++i)
    {
        BYTE input[13+32]{};
        memcpy(input,"ghostrun key",12);
        input[12]=BYTE(i);
        memcpy(input+13,secret.data(),32);
        ok=BCryptHash(alg,nullptr,0,input,sizeof(input),cfg.keys[i].data(),32)>=0;
        SecureZeroMemory(input,sizeof(input));
    }
    BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
inline bool randomClient(uint64_t& id)
{
    do if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&id),sizeof(id),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0) return false;
    while (!id);
    return true;
}
inline bool load(const wchar_t* path, Config& cfg)
{
    cfg.slot=int(GetPrivateProfileIntW(L"LAN",L"Slot",99,path));
    cfg.port=int(GetPrivateProfileIntW(L"LAN",L"Port",0,path));
    // RoomKey= replaces Key1..Key7. With Join=1 the seat is assigned later.
    wchar_t room[68]{};
    const auto roomLength=GetPrivateProfileStringW(L"LAN",L"RoomKey",L"",room,68,path);
    cfg.join=roomLength && GetPrivateProfileIntW(L"LAN",L"Join",0,path)==1;
    if (cfg.join) cfg.slot=capacity;
    else if (cfg.slot<0 || cfg.slot>=capacity || (roomLength && cfg.slot)) return false;
    if (roomLength)
    {
        Secret secret{};
        const bool parsed=parseHex(room,roomLength,secret.data(),secret.size()) && secret!=Secret{} &&
            roomKeys(secret,cfg);
        SecureZeroMemory(room,sizeof(room));
        SecureZeroMemory(&secret,sizeof(secret));
        if (!parsed) return false;
    }
    wchar_t ip[32]{};
    if (GetPrivateProfileStringW(L"LAN",L"Relay",L"",ip,32,path))
    {
        if (!loadRelay(path,cfg)) return false;
    }
    else
    {
        GetPrivateProfileStringW(L"LAN",L"Host",L"",ip,32,path);
        if (cfg.port<1024 || cfg.port>65535 ||
            InetPtonW(AF_INET,ip,&cfg.host)!=1 || !privateAddress(cfg.host))
            return false;
    }
    bool any=roomLength!=0;
    for (int i=1;i<capacity && !roomLength;++i)
    {
        if (cfg.slot && cfg.slot!=i) continue;
        wchar_t field[]=L"Key0", hex[68]{};
        field[3]=wchar_t(L'0'+i);
        const auto len=GetPrivateProfileStringW(L"LAN",field,L"",hex,68,path);
        if (!len) continue;
        const bool parsed=parseHex(hex,len,cfg.keys[i].data(),cfg.keys[i].size());
        SecureZeroMemory(hex,sizeof(hex));
        if (!parsed) return false;
        if (cfg.keys[i]==Secret{}) return false;
        any=true;
    }
    loadNames(path,cfg.names);
    return any;
}
}
