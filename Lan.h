#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstring>
#include <vector>
#include "Models.h"
#include "Missions.h"
#include "Start.h"
#include "Publication.h"
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace ghost::lan
{
constexpr int capacity=8;
constexpr int maxBones=42;
constexpr DWORD timeout=2000;
constexpr BYTE protocol=23;
using Secret=std::array<BYTE,32>;

// FNV-1a identifies accidental setup differences. The local SHA-256 checks
// still authenticate each checkpoint against the compiled catalogue.
using SetupId=std::array<DWORD,2>;
inline SetupId setupId(const Segment& plan)
{
    if (!plan.first) return {};
    auto append=[](uint64_t& hash,const void* bytes,size_t length) {
        auto p=static_cast<const BYTE*>(bytes);
        for (size_t i=0;i<length;++i) hash=(hash^p[i])*1099511628211ULL;
    };
    static const uint64_t catalogue=[&] {
        uint64_t hash=14695981039346656037ULL;
        for (const auto& cp:checkpoints)
        {
            const BYTE key[]={BYTE(cp.satchel),BYTE(cp.number),BYTE(canonical(cp.number))};
            append(hash,key,sizeof(key));
            append(hash,cp.sha256,64);
        }
        for (const auto& step:missions)
        {
            append(hash,&step.checkpoint,1);
            append(hash,step.thread,strlen(step.thread)+1);
            append(hash,step.pass,strlen(step.pass)+1);
            append(hash,&step.flag,sizeof(step.flag));
        }
        for (unsigned i=1;i<std::size(activities);++i)
        {
            append(hash,activities[i].thread,strlen(activities[i].thread)+1);
            append(hash,&goals[i].maximum,1);
        }
        return hash;
    }();
    uint64_t hash=catalogue;
    append(hash,&plan,sizeof(plan));
    return {DWORD(hash),DWORD(hash>>32)};
}

// The wire format is little endian, IEEE binary32. State carries no pointers,
// paths, cache indices or geometry. Custom saves use a separate packet kind.
struct Pose
{
    Position position, right, forward, up;
    WORD model;
    BYTE area, vehicle;
};
struct Bone { int16_t v[12]; };
// Only the host publishes a phase. A runner's location in GTA is separate
// from the shared race clock (late arrivals can be in menus during a race).
enum class Phase : DWORD { Lobby, Loading, Countdown, Racing, Returning };
// An organizer sends the clock without a player pose, even from gameplay.
enum class Presence : BYTE { World, Title, Loading, Organizer };
struct Control
{
    DWORD epoch;
    LONG elapsed;
    BYTE ready, runners;
    BYTE countdownAck, request;
    Segment segment{};
    SetupId setup{};
    DWORD revision{};
    Phase phase{};
    share::Offer files{};
};
// The game allocates 400 entry/exit slots; allow headroom for limit mods.
constexpr WORD maxDoor=1024;
// CPed::m_pEnex (+0x78C) is set to the entry/exit used when an interior
// loads and cleared outside (0x4406DE). As the save code does (0x5D444C),
// use the linked marker (+0x38) and its index in the pool at 0x96A7D8.
// Two runners in copies of one shared interior then differ by entrance.
inline WORD doorOf(uintptr_t ped)
{
    struct Pool { uintptr_t objects, flags; int size; };
    uintptr_t enex{}, link{}, pool{};
    Pool p{};
    if (!ped || !readAt(ped,0x78C,enex) || !enex) return 0;
    if (readAt(enex,0x38,link) && link) enex=link;
    if (!readAt(0x96A7D8,0,pool) || !pool || !readAt(pool,0,p) || p.size<1 || p.size>maxDoor ||
        enex<p.objects) return 0;
    const uintptr_t offset=enex-p.objects;
    if (offset%0x3C || offset/0x3C>=uintptr_t(p.size)) return 0;
    return WORD(offset/0x3C+1);
}
// Peers are drawn only in the viewer's area, and inside a shared interior
// only when both came in through the same door (or either is unknown).
inline bool sameRoom(BYTE area,WORD door,BYTE peerArea,WORD peerDoor)
{
    return area==peerArea && (!door || !peerDoor || door==peerDoor);
}

struct State
{
    Pose actor, target;
    BYTE entering, count, holding;
    Presence presence;
    Bone bones[maxBones];
    Control control;
    Progress progress;
    // The entry/exit the runner came in through, as a pool index + 1,
    // or 0 outside and after a scripted teleport. Same index on every PC.
    WORD door;
    BYTE retired[2];    // once the host's weather; always zero
    RunnerName name;    // sender's chosen name, NUL padded; empty for none
};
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
    BYTE nonce[12], tag[16], payload[sizeof(State)];
};
#pragma pack(pop)
struct SaveChunk
{
    SaveHash hash;
    DWORD index;
    BYTE bytes[saves::chunkSize];
    BYTE padding[sizeof(State)-sizeof(hash)-sizeof(index)-sizeof(bytes)];
};
struct SharedChunk
{
    SaveHash hash;
    DWORD revision,index;
    BYTE bytes[share::chunk];
    BYTE padding[sizeof(State)-sizeof(hash)-8-sizeof(bytes)];
};
static_assert(sizeof(Header)==16 && sizeof(Pose)==52 && sizeof(State)==1356);
static_assert(sizeof(Datagram)==1400 && sizeof(SaveChunk)==sizeof(State));
static_assert(sizeof(SharedChunk)==sizeof(State));

inline Pose encode(const Sample& s)
{
    return {s.position,s.right,s.forward,s.up,s.model,s.area,BYTE(s.riding)};
}
inline Sample decode(const Pose& p)
{
    Sample s{};
    s.position=p.position;
    s.right=p.right;
    s.forward=p.forward;
    s.up=p.up;
    s.model=p.model;
    s.area=p.area;
    s.riding=p.vehicle!=0;
    return s;
}
inline bool validPose(const Pose& p)
{
    if (p.area>18 || p.vehicle>1 || (p.vehicle ? p.model<400 || p.model>611 : p.model!=0))
        return false;
    auto unit=[](Position a){ return std::abs(dot(a,a)-1.f)<.15f; };
    return bounded(p.position,20000) && unit(p.right) && unit(p.forward) && unit(p.up) &&
        std::abs(dot(p.right,p.forward))<.15f && std::abs(dot(p.right,p.up))<.15f &&
        std::abs(dot(p.up,p.forward))<.15f;
}
inline bool valid(const State& s)
{
    const auto& c=s.control;
    if (!c.files.valid() || (c.files.length && (!c.revision || !c.epoch || c.request ||
        (c.ready && c.files.request)))) return false;
    if (s.presence>Presence::Organizer || c.phase>Phase::Returning) return false;
    const bool organizer=s.presence==Presence::Organizer;
    if (organizer && (c.ready || c.request || c.files.request)) return false;
    if (c.runners)
    {
        if (!c.epoch || bool(c.runners&1)==organizer ||
            c.phase!=(c.elapsed<0 ? Phase::Countdown : Phase::Racing)) return false;
    }
    else if (c.phase==Phase::Countdown || c.phase==Phase::Racing) return false;
    if ((c.phase==Phase::Loading || c.phase==Phase::Returning) && c.ready) return false;
    if (s.retired[0] || s.retired[1] || s.door>maxDoor || (s.door && !s.actor.area) || !s.progress.valid() || !c.segment.valid() || c.ready>1 ||
        c.countdownAck>1 || (c.countdownAck && (!c.ready || !c.epoch || c.runners)) ||
        c.request>saves::chunks || (c.request && (c.ready || c.runners || !c.epoch)) ||
        (c.segment.source && c.segment.hash==SaveHash{}) ||
        (c.segment.source==packSource && !c.files.length) ||
        c.elapsed < -3000 || c.elapsed>86400000 ||
        (!c.runners && c.elapsed))
        return false;
    // A name is empty or cleanName text followed only by NUL padding.
    const size_t nameEnd=strnlen(s.name.data(),s.name.size());
    RunnerName clean{};
    if (nameEnd==s.name.size() || (nameEnd && !cleanName(s.name.data(),nameEnd,clean)))
        return false;
    for (size_t k=nameEnd;k<s.name.size();++k) if (s.name[k]) return false;
    if (s.presence!=Presence::World)
    {
        const Pose empty{};
        return s.holding==1 && !s.entering && !s.count && !s.door && !c.countdownAck &&
            (!c.runners || organizer) && (!c.ready || s.presence==Presence::Title) &&
            !memcmp(&s.actor,&empty,sizeof(Pose)) && !memcmp(&s.target,&empty,sizeof(Pose));
    }
    if (!validPose(s.actor) || s.holding>1 || s.entering>1 ||
        s.count>maxBones || (s.actor.vehicle && (s.count || s.entering)))
        return false;
    if (s.entering && (!validPose(s.target) || !s.target.vehicle || s.actor.area!=s.target.area ||
        !bounded(s.actor.position+s.target.position*-1,80)))
        return false;
    return true;
}
inline bool packBone(const Transform& m, Bone& b)
{
    int i=0;
    for (auto v:{m.x,m.y,m.z,m.t})
        for (auto f:{v.x,v.y,v.z})
        {
            if (!(std::abs(f)<4.f))
                return false;
            b.v[i++]=int16_t(std::round(f*8191.f));
        }
    return true;
}
inline Transform unpackBone(const Bone& b)
{
    auto vec=[&](int i) {
        return Position{b.v[i]/8191.f,b.v[i+1]/8191.f,b.v[i+2]/8191.f};
    };
    return {vec(0),vec(3),vec(6),vec(9)};
}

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
    template<class Payload>
    bool crypt(Datagram& d, Payload& s, bool send) const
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

struct Track
{
    State previous{}, current{};
    uint64_t stamp{};
    DWORD arrived{}, span{};
    bool active(DWORD now) const { return stamp && now-arrived<timeout; }
    void update(const State& s, uint64_t time, DWORD now)
    {
        const auto dt=now-arrived;
        span=active(now) && dt<=200 && !current.holding && !s.holding &&
            current.presence==Presence::World && s.presence==Presence::World ? dt : 0;
        previous=current;
        current=s;
        stamp=time;
        arrived=now;
    }
    float fraction(DWORD now) const
    {
        return span && now-arrived<span ? float(now-arrived)/span : 1.f;
    }
    Sample pose(DWORD now, bool target=false) const
    {
        const auto& p=target ? previous.target : previous.actor;
        const auto& q=target ? current.target : current.actor;
        auto out=decode(q);
        const float f=fraction(now);
        if (f<1 && (!target || previous.entering) && p.model==q.model && p.area==q.area &&
            bounded(p.position+q.position*-1,10))
        {
            out.position=p.position*(1-f)+q.position*f;
            out.right=p.right*(1-f)+q.right*f;
            out.forward=p.forward*(1-f)+q.forward*f;
            out.up=p.up*(1-f)+q.up*f;
        }
        return out;
    }
};

// Internet relay (relay.py). The relay only routes: game keys never leave
// the INI. RelayRoom commits to the host's token. The host's hello lists a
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

class Session
{
    SOCKET sock=INVALID_SOCKET;
    Cipher channels[capacity];
    sockaddr_in endpoints[capacity]{};
    bool started{};
    DWORD sent{};
    uint64_t serial{};
    // Highest accepted stamp per runner, kept across reconnects in this
    // process so a captured datagram cannot be replayed into a new session
    // during the freshness window.
    uint64_t floor[capacity]{};
    DWORD lastForward[capacity]{};
    bool hasSent{};
    RelayConfig relay{};
    DWORD lastHello{};
    bool helloSent{};
    static constexpr DWORD magic=0x314E5247;
    static constexpr DWORD saveMagic=0x31535247;
    static constexpr DWORD sharedMagic=0x31425247;
    static constexpr uint64_t skew=100000000; // ten seconds in FILETIME units

    // Relay link: UDP by default, TCP as fallback or when configured.
    enum class Link : BYTE { udp, down, connecting, tcp } link=Link::udp;
    SOCKET stream=INVALID_SOCKET;
    std::vector<char> streamIn, streamOut;
    bool relayHeard{}, linkStarted{};
    DWORD linkSince{};
    void relaySend(const void* data,int size)
    {
        if (link==Link::udp)
        {
            sendto(sock,static_cast<const char*>(data),size,0,
                reinterpret_cast<const sockaddr*>(&relay.address),addressLength(relay.address));
            return;
        }
        // Like UDP, a packet that does not fit the queue is dropped whole,
        // so the stream never carries a partial frame.
        if (link!=Link::tcp || streamOut.size()+2+size_t(size)>relayTcpQueue) return;
        streamOut.push_back(char(size>>8));
        streamOut.push_back(char(size));
        streamOut.insert(streamOut.end(),static_cast<const char*>(data),static_cast<const char*>(data)+size);
        flushStream();
    }
    void dropStream(DWORD now)
    {
        if (stream!=INVALID_SOCKET) closesocket(stream);
        stream=INVALID_SOCKET;
        streamIn.clear();
        streamOut.clear();
        link=Link::down;
        linkSince=now;
    }
    void flushStream()
    {
        while (link==Link::tcp && !streamOut.empty())
        {
            const int written=send(stream,streamOut.data(),int(streamOut.size()),0);
            if (written>0) streamOut.erase(streamOut.begin(),streamOut.begin()+written);
            else
            {
                if (WSAGetLastError()!=WSAEWOULDBLOCK) dropStream(linkSince);
                break;
            }
        }
    }
    void connectStream(DWORD now)
    {
        dropStream(now);
        stream=socket(relay.address.si_family,SOCK_STREAM,IPPROTO_TCP);
        u_long nonblocking=1;
        BOOL nodelay=TRUE;
        if (stream==INVALID_SOCKET || ioctlsocket(stream,FIONBIO,&nonblocking) ||
            setsockopt(stream,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&nodelay),sizeof(nodelay)) ||
            (connect(stream,reinterpret_cast<const sockaddr*>(&relay.address),addressLength(relay.address)) &&
             WSAGetLastError()!=WSAEWOULDBLOCK))
        {
            dropStream(now);
            return;
        }
        link=Link::connecting;
    }
    // Called once per poll: picks the transport and moves TCP bytes.
    void tend(DWORD now)
    {
        if (!relay.enabled) return;
        if (!linkStarted)
        {
            linkStarted=true;
            linkSince=now;
            if (relay.transport==RelayConfig::tcpOnly) connectStream(now);
        }
        if (link==Link::udp && !relayHeard && relay.transport==RelayConfig::automatic &&
            now-linkSince>=relayTcpAfter)
            connectStream(now);
        if (link==Link::down && now-linkSince>=relayTcpRetry) connectStream(now);
        if (link==Link::connecting)
        {
            fd_set writable, failed;
            FD_ZERO(&writable);
            FD_ZERO(&failed);
            FD_SET(stream,&writable);
            FD_SET(stream,&failed);
            timeval zero{};
            if (select(0,nullptr,&writable,&failed,&zero)>0)
            {
                if (FD_ISSET(stream,&failed)) dropStream(now);
                else
                {
                    link=Link::tcp;
                    linkSince=now;
                    helloSent=joinSent=false;   // register at the new address now
                }
            }
            else if (now-linkSince>=5000) dropStream(now);
        }
        if (link!=Link::tcp) return;
        flushStream();
        char chunk[4096];
        for (int reads=0;reads<16 && link==Link::tcp;++reads)
        {
            const int got=recv(stream,chunk,sizeof(chunk),0);
            if (got>0)
            {
                if (streamIn.size()+size_t(got)>relayTcpQueue) { dropStream(now); break; }
                streamIn.insert(streamIn.end(),chunk,chunk+got);
            }
            else
            {
                if (!got || WSAGetLastError()!=WSAEWOULDBLOCK) dropStream(now);
                break;
            }
        }
    }
    // Next relay packet: from TCP frames, or from the UDP socket.
    int relayReceive(char* buffer,int capacityBytes,SOCKADDR_INET& peer,int& peerLength)
    {
        if (link==Link::udp)
            return recvfrom(sock,buffer,capacityBytes,0,reinterpret_cast<sockaddr*>(&peer),&peerLength);
        if (link!=Link::tcp || streamIn.size()<2) { WSASetLastError(WSAEWOULDBLOCK); return SOCKET_ERROR; }
        const size_t size=size_t(BYTE(streamIn[0]))<<8 | BYTE(streamIn[1]);
        if (streamIn.size()<2+size) { WSASetLastError(WSAEWOULDBLOCK); return SOCKET_ERROR; }
        // Oversized frames are skipped whole, as recvfrom does with WSAEMSGSIZE.
        const int copied=int((std::min)(size,size_t(capacityBytes)));
        memcpy(buffer,streamIn.data()+2,size_t(copied));
        streamIn.erase(streamIn.begin(),streamIn.begin()+2+ptrdiff_t(size));
        peer=relay.address;
        return size>size_t(capacityBytes) ? int(capacityBytes)+1 : copied;
    }
    template<class Payload>
    void transmit(int to,int runner,Payload& state,DWORD kind=magic)
    {
        Datagram d{};
        serial=(std::max)(serial+1,wallTime());
        d.header={serial,kind,BYTE(slot),BYTE(to),BYTE(runner),protocol};
        if (channels[slot ? slot : to].crypt(d,state,true))
            {
            if (!relay.enabled)
                sendto(sock,reinterpret_cast<const char*>(&d),sizeof(d),0,
                    reinterpret_cast<const sockaddr*>(&endpoints[to]),sizeof(sockaddr_in));
            else
            {
                struct { RelayUp head; Datagram body; } out{};
                static_assert(sizeof(out)==sizeof(RelayUp)+sizeof(Datagram));
                out.head={relayUpMagic,relayVersion,BYTE(slot),BYTE(to),0,relay.room,relay.token};
                out.body=d;
                relaySend(&out,sizeof(out));
            }
        }
    }
#pragma pack(push,1)
    struct JoinPayload
    {
        uint64_t client;
        BYTE seat;
        BYTE padding[sizeof(State)-sizeof(uint64_t)-1];
    };
#pragma pack(pop)
    static_assert(sizeof(JoinPayload)==sizeof(State));
    static constexpr DWORD joinMagic=0x314A5247; // "GRJ1"
    static constexpr BYTE unseated=255;
    uint64_t client{}, seatClient[capacity]{};
    DWORD seatAt[capacity]{}, lastJoin{};
    bool joinSent{};
    // Send a datagram built here to the host or relay (to = seat or 0).
    void sendRaw(Datagram& d,int from,int to,const sockaddr_in* direct)
    {
        if (relay.enabled)
        {
            struct { RelayUp head; Datagram body; } out{};
            out.head={relayUpMagic,relayVersion,BYTE(from),BYTE(to),0,relay.room,relay.token};
            out.body=d;
            relaySend(&out,sizeof(out));
        }
        else if (direct)
            sendto(sock,reinterpret_cast<const char*>(&d),sizeof(d),0,
                reinterpret_cast<const sockaddr*>(direct),sizeof(sockaddr_in));
    }
    void requestSeat(DWORD now)
    {
        if (!joining() || (joinSent && now-lastJoin<500)) return;
        Datagram d{};
        serial=(std::max)(serial+1,wallTime());
        d.header={serial,joinMagic,unseated,0,unseated,protocol};
        JoinPayload p{client,0,{}};
        if (channels[0].crypt(d,p,true)) sendRaw(d,unseated,0,&endpoints[0]);
        lastJoin=now;
        joinSent=true;
    }
    // Host: give a joining client a seat (the relay's choice when relayed).
    // Guest: adopt the seat the host confirmed for this client ID.
    void handleJoin(Datagram& d,const sockaddr_in& source,int relaySeat,DWORD now)
    {
        const auto& h=d.header;
        const auto clock=wallTime();
        JoinPayload p{};
        if (h.version!=protocol || !channels[0].ready()) return;
        if (h.stamp<clock-skew || h.stamp>clock+skew)
        {
            // Host: answer a genuine joiner with a seatless reply (seat 0
            // is never adopted) so its fresh stamp shows the guest the skew.
            if (noteSkew<JoinPayload>(d,channels[0],clock,now) && slot==0 && h.from==unseated)
            {
                const int seat=relay.enabled ? relaySeat : 1;
                if (seat<1 || seat>=capacity) return;
                Datagram reply{};
                serial=(std::max)(serial+1,wallTime());
                reply.header={serial,joinMagic,0,BYTE(seat),0,protocol};
                JoinPayload none{};
                if (channels[0].crypt(reply,none,true)) sendRaw(reply,0,seat,&source);
            }
            return;
        }
        if (!channels[0].crypt(d,p,false) || !p.client) return;
        if (slot==0)
        {
            if (h.from!=unseated || h.to || h.runner!=unseated) return;
            int seat=-1;
            if (relay.enabled) seat=relaySeat;
            else
            {
                for (int i=1;i<capacity && seat<0;++i)
                    if (seatClient[i]==p.client) seat=i;
                for (int i=1;i<capacity && seat<0;++i)
                    if (!tracks[i].active(now) && (!seatClient[i] || now-seatAt[i]>5000)) seat=i;
            }
            if (seat<1 || seat>=capacity || !channels[seat].ready()) return;
            if (!relay.enabled) endpoints[seat]=source;
            seatClient[seat]=p.client;
            seatAt[seat]=now;
            Datagram reply{};
            serial=(std::max)(serial+1,wallTime());
            reply.header={serial,joinMagic,0,BYTE(seat),0,protocol};
            JoinPayload accept{p.client,BYTE(seat),{}};
            if (channels[0].crypt(reply,accept,true)) sendRaw(reply,0,seat,&endpoints[seat]);
        }
        else if (joining())
        {
            if (h.from || h.runner || h.to<1 || h.to>=capacity || p.client!=client || p.seat!=h.to ||
                (!relay.enabled && (source.sin_addr.s_addr!=endpoints[0].sin_addr.s_addr ||
                                    source.sin_port!=endpoints[0].sin_port)) ||
                !channels[h.to].ready())
                return;
            slot=h.to;
        }
    }
    // A packet that authenticates but lies outside the freshness window
    // comes from a room member whose Windows clock differs from ours. It is
    // still dropped; the offset is only remembered for the HUD. Decrypting
    // does not change d. At most one check per 100 ms.
    int64_t skewSeconds{};
    DWORD skewSeen{}, skewTried{};
    bool skewKnown{}, skewTriedOnce{};
    template<class Payload>
    bool noteSkew(Datagram& d,const Cipher& c,uint64_t clock,DWORD now)
    {
        if (skewTriedOnce && now-skewTried<100) return false;
        skewTried=now;
        skewTriedOnce=true;
        Payload p{};
        const bool genuine=c.ready() && c.crypt(d,p,false);
        if (genuine)
        {
            skewSeconds=(int64_t(d.header.stamp)-int64_t(clock))/10000000;
            skewSeen=now;
            skewKnown=true;
        }
        SecureZeroMemory(&p,sizeof(p));
        return genuine;
    }
    // The host announces its address and the invited guest digests about
    // once a second, so guests can reach it before any state was sent.
    void hello(DWORD now)
    {
        if (!relay.enabled || slot || (helloSent && now-lastHello<1000)) return;
        struct { RelayUp head; RelayId guests[capacity-1]; } out{};
        out.head={relayUpMagic,relayVersion,0,relayHello,0,relay.room,relay.token};
        for (int i=1;i<capacity;++i) out.guests[i-1]=relay.guests[i];
        relaySend(&out,sizeof(out));
        lastHello=now;
        helloSent=true;
    }
public:
    int slot=-1;
    Track tracks[capacity]{};
    saves::Transfer transfer;
    share::Publication publication;
    int localPort() const
    {
        sockaddr_in bound{};
        int n=sizeof(bound);
        return getsockname(sock,reinterpret_cast<sockaddr*>(&bound),&n)==0 ? ntohs(bound.sin_port) : 0;
    }
    bool online() const { return slot>=0; }
    // A room code guest waiting for its seat: online, but not yet a runner.
    bool joining() const { return slot==capacity; }
    // Seconds the other PC's clock is ahead (negative: behind), if a
    // genuine packet was refused for its timestamp in the last 5 s.
    int clockSkew(DWORD now) const
    {
        return skewKnown && now-skewSeen<5000 ? int(skewSeconds) : 0;
    }
    // Relay link for the HUD: TCP fallback in use, or nothing heard yet.
    bool overTcp() const { return relay.enabled && link==Link::tcp; }
    bool relayQuiet(DWORD now) const
    {
        return relay.enabled && linkStarted && !relayHeard && now-linkSince>=relayTcpAfter+3000;
    }
    void close()
    {
        if (sock!=INVALID_SOCKET) closesocket(sock);
        sock=INVALID_SOCKET;
        dropStream(0);
        link=Link::udp;
        relayHeard=linkStarted=false;
        skewKnown=skewTriedOnce=false;
        for (auto& c:channels) c.close();
        for (int i=0;i<capacity;++i) floor[i]=(std::max)(floor[i],tracks[i].stamp);
        for (auto& t:tracks) t={};
        for (auto& tick:lastForward) tick=0;
        transfer={};
        publication={};
        SecureZeroMemory(&relay,sizeof(relay));
        if (started) WSACleanup();
        started=hasSent=helloSent=joinSent=false;
        client=0;
        for (auto& c:seatClient) c=0;
        slot=-1;
    }
    bool open(Config& cfg)
    {
        if (online() || (!cfg.join && (cfg.slot<0 || cfg.slot>=capacity)) ||
            (cfg.join && cfg.keys[0]==Secret{}) ||
            (!cfg.relay.enabled && !privateAddress(cfg.host)) ||
            cfg.port>65535 || (cfg.port<1024 && !(cfg.port==0 && cfg.slot==0 &&
            cfg.host.s_addr==htonl(INADDR_LOOPBACK)))) return false;
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2,2),&wsa)) return false;
        started=true;
        // Relay mode follows the relay's address family; LAN mode is IPv4.
        SOCKADDR_INET local{};
        if (cfg.relay.enabled && !cfg.relay.address.si_family)
        {
            // Configs built in code may give only an IPv4 host and port.
            cfg.relay.address.si_family=AF_INET;
            cfg.relay.address.Ipv4.sin_addr=cfg.host;
            cfg.relay.address.Ipv4.sin_port=htons(u_short(cfg.port));
        }
        const bool v6=cfg.relay.enabled && cfg.relay.address.si_family==AF_INET6;
        sock=socket(v6 ? AF_INET6 : AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        sockaddr_in host{};
        host.sin_family=AF_INET;
        host.sin_addr=cfg.host;
        host.sin_port=htons(u_short(cfg.port));
        endpoints[0]=host;
        local.Ipv4=host;
        if (v6)
        {
            local={};
            local.si_family=AF_INET6;
            if (IN6_IS_ADDR_LOOPBACK(&cfg.relay.address.Ipv6.sin6_addr))
                local.Ipv6.sin6_addr=in6addr_loopback;
            for (auto& e:endpoints) e={};
        }
        else if (cfg.relay.enabled)
        {
            local.Ipv4.sin_addr.s_addr=ntohl(cfg.host.s_addr)>>24==127 ? cfg.host.s_addr : INADDR_ANY;
            local.Ipv4.sin_port=0;
            for (auto& e:endpoints) e=host;
        }
        else if (cfg.slot || cfg.join)
        {
            if (ntohl(cfg.host.s_addr)>>24!=127) local.Ipv4.sin_addr.s_addr=INADDR_ANY;
            local.Ipv4.sin_port=0;
        }
        BOOL exclusive=TRUE;
        u_long nonblocking=1;
        if (sock==INVALID_SOCKET ||
            setsockopt(sock,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive)) ||
            bind(sock,reinterpret_cast<const sockaddr*>(&local),addressLength(local)) ||
            ioctlsocket(sock,FIONBIO,&nonblocking))
        {
            close();
            return false;
        }
        // Windows reports an ICMP port unreachable from an earlier sendto as
        // WSAECONNRESET on the next recvfrom. Departed guests would otherwise
        // interrupt polling. Best effort: poll() also skips the error.
        constexpr DWORD udpConnReset=_WSAIOW(IOC_VENDOR,12); // SIO_UDP_CONNRESET
        BOOL report=FALSE;
        DWORD returned{};
        WSAIoctl(sock,udpConnReset,&report,sizeof(report),nullptr,0,&returned,nullptr,nullptr);
        bool any=false;
        for (int i=1;i<capacity;++i)
        {
            if ((!cfg.join && cfg.slot && cfg.slot!=i) || cfg.keys[i]==Secret{}) continue;
            if (!channels[i].open(cfg.keys[i])) { close(); return false; }
            any=true;
        }
        if (cfg.keys[0]!=Secret{} && (cfg.join || !cfg.slot) && !channels[0].open(cfg.keys[0]))
            any=false;
        if (!any || (cfg.join && !randomClient(client))) { close(); return false; }
        relay=cfg.relay;
        slot=cfg.join ? capacity : cfg.slot;
        return true;
    }
    bool due(DWORD now) const { return online() && !joining() && (!hasSent || now-sent>=50); }
    void sendState(DWORD now, State& local,bool transition=false)
    {
        if (!online() || joining() || (!transition && !due(now)) || !valid(local)) return;
        sent=!transition && hasSent && now-sent<100 ? sent+50 : now;
        hasSent=true;
        if (slot) transmit(0,slot,local);
        else for (int i=1;i<capacity;++i)
        {
            if (!tracks[i].active(now)) continue;
            transmit(i,0,local);
            const auto& guest=tracks[i].current.control;
            const auto& host=local.control;
            if (host.files.length)
            {
                if (!publication.installed || !host.files.same(publication.offer) ||
                    !guest.files.same(host.files) || guest.revision!=host.revision ||
                    guest.setup!=host.setup || guest.epoch!=host.epoch || !guest.files.request ||
                    guest.files.request>host.files.count()) continue;
                SharedChunk part{};
                part.hash=publication.hash;
                part.revision=host.revision;
                const DWORD first=guest.files.request-1;
                for (DWORD k=first;k<first+4 && k<host.files.count();++k)
                {
                    part.index=k;
                    const DWORD offset=k*share::chunk;
                    memcpy(part.bytes,publication.data.data()+offset,(std::min)(share::chunk,host.files.length-offset));
                    transmit(i,0,part,sharedMagic);
                }
                continue;
            }
            if (!guest.request || !host.segment.source || host.runners ||
                guest.epoch!=host.epoch || guest.revision!=host.revision || guest.setup!=host.setup || !transfer.block ||
                !transfer.verified || transfer.hash!=host.segment.hash) continue;
            // At most four 1 KiB chunks per guest per state interval. A
            // dropped chunk is requested again by the next guest snapshot.
            SaveChunk part{};
            part.hash=transfer.hash;
            const DWORD first=guest.request-1;
            for (DWORD k=first;k<first+4 && k<saves::chunks;++k)
            {
                part.index=k;
                memcpy(part.bytes,transfer.block->data()+k*saves::chunkSize,sizeof(part.bytes));
                transmit(i,0,part,saveMagic);
            }
        }
    }
    void poll(DWORD now)
    {
        if (!online()) return;
        tend(now);
        hello(now);
        requestSeat(now);
        // Bound both validation work and amplification even on a busy LAN.
        for (int budget=0;budget<32;++budget)
        {
            struct { RelayDown head; Datagram body; } in{};
            static_assert(sizeof(in)==sizeof(RelayDown)+sizeof(Datagram));
            Datagram& d=in.body;
            sockaddr_in source{};
            int length=sizeof(source);
            SOCKADDR_INET peer{};
            int peerLength=sizeof(peer);
            int size=relay.enabled ?
                relayReceive(reinterpret_cast<char*>(&in),sizeof(in),peer,peerLength) :
                recvfrom(sock,reinterpret_cast<char*>(&d),sizeof(d),0,
                    reinterpret_cast<sockaddr*>(&source),&length);
            if (size==SOCKET_ERROR)
            {
                const int error=WSAGetLastError();
                if (error==WSAEMSGSIZE || error==WSAECONNRESET) continue;
                break;
            }
            const auto& h=d.header;
            const bool join=h.magic==joinMagic;
            int relaySeat=-1;
            if (relay.enabled)
            {
                // Only the configured relay may deliver, naming the sender it
                // authenticated by token. GCM still authenticates the content.
                if (!sameAddress(peer,relay.address) || size<int(sizeof(RelayDown)) ||
                    in.head.magic!=relayDownMagic || in.head.version!=relayVersion || in.head.zero)
                    continue;
                // The relay acknowledges hellos and seat requests: the link works.
                if (size==int(sizeof(RelayDown)) && in.head.from==relayHello && in.head.to==relayHello)
                {
                    relayHeard=true;
                    continue;
                }
                if (size!=int(sizeof(in))) continue;
                relayHeard=true;
                if (join)
                {
                    // Host: the relay names the seat it gave the joiner.
                    // Guest: the reply is addressed to the seat we were given.
                    if (slot==0 ? in.head.to!=0 || h.from!=unseated :
                        !joining() || in.head.from!=0 || in.head.to!=h.to)
                        continue;
                    relaySeat=in.head.from;
                }
                else if (in.head.to!=slot || in.head.from!=h.from)
                    continue;
                size=sizeof(d);
                source=endpoints[0];
            }
            if (join)
            {
                if (size==sizeof(d) && (relay.enabled || privateAddress(source.sin_addr)))
                    handleJoin(d,source,relaySeat,now);
                continue;
            }
            if (joining()) continue;
            if (size!=sizeof(d) || (!relay.enabled && !privateAddress(source.sin_addr)) ||
                (h.magic!=magic && h.magic!=saveMagic && h.magic!=sharedMagic) ||
                h.version!=protocol || h.to!=slot || h.runner>=capacity || h.runner==slot)
                continue;
            if (slot)
            {
                if (h.from || source.sin_addr.s_addr!=endpoints[0].sin_addr.s_addr ||
                    source.sin_port!=endpoints[0].sin_port) continue;
            }
            else if (h.from!=h.runner) continue;

            auto& track=tracks[h.runner];
            const auto clock=wallTime();
            if (h.stamp<clock-skew || h.stamp>clock+skew)
            {
                if (h.magic==magic) noteSkew<State>(d,channels[slot ? slot : h.runner],clock,now);
                continue;
            }
            if (h.magic==sharedMagic)
            {
                if (!slot || h.runner || !publication.offer.request || publication.failed) continue;
                SharedChunk part{};
                if (channels[slot].crypt(d,part,false))
                    publication.accept(part.hash,part.revision,part.index,part.bytes);
                continue;
            }
            if (h.magic==saveMagic)
            {
                if (!slot || h.runner || !transfer.request()) continue;
                SaveChunk part{};
                if (channels[slot].crypt(d,part,false))
                    transfer.accept(part.hash,part.index,part.bytes);
                continue;
            }
            if (h.stamp<=(std::max)(track.stamp,floor[h.runner]) ||
                (track.active(now) && now-track.arrived<15 && !slot))
                continue;
            State state{};
            if (!channels[slot ? slot : h.runner].crypt(d,state,false) || !valid(state) ||
                (!h.runner && (state.control.countdownAck || state.control.request || state.control.files.request ||
                    (state.control.files.length && !state.control.segment.first))) ||
                (h.runner!=0 && (state.presence==Presence::Organizer || state.control.phase!=Phase::Lobby ||
                    state.control.runners || state.control.segment.first)))
                continue;
            track.update(state,h.stamp,now);
            if (!slot)
            {
                endpoints[h.runner]=source;
                // In an eight-player relay room the host normally forwards
                // 7*6*20 snapshots/s. While a guest is fetching, its requests
                // need full rate only at the host. Leave capacity for chunks.
                if (relay.enabled && state.control.files.request && lastForward[h.runner] &&
                    now-lastForward[h.runner]<250) continue;
                lastForward[h.runner]=now;
                for (int i=1;i<capacity;++i)
                    if (i!=h.runner && tracks[i].active(now))
                        transmit(i,h.runner,state);
            }
        }
    }
};

// With no room file, the demo room creates an ephemeral pair bound only to loopback.
// The second socket receives P1 through the normal relay and returns P2.
class Mirror
{
    Session client;
public:
    bool active() const { return client.online(); }
    void close() { client.close(); }
    bool open(Session& host)
    {
        Config cfg{};
        cfg.host.s_addr=htonl(INADDR_LOOPBACK);
        if (BCryptGenRandom(nullptr,cfg.keys[1].data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
            return false;
        bool ok=host.open(cfg);
        if (ok)
        {
            cfg.slot=1;
            cfg.port=host.localPort();
            ok=cfg.port>0 && client.open(cfg);
        }
        SecureZeroMemory(&cfg,sizeof(cfg));
        if (!ok) host.close();
        return ok;
    }
    void frame(DWORD now, const State& initial)
    {
        if (!active()) return;
        client.poll(now);
        const auto& host=client.tracks[0];
        if (!client.due(now)) return;
        // After a slow load both endpoints may have expired. Like a real
        // guest, keep sending so the host can learn our address again.
        State reply=host.active(now) ? host.current : initial;
        reply.name={};
        const auto clock=reply.control;
        const bool world=reply.presence==Presence::World;
        reply.control={clock.epoch,0,BYTE(world),0,BYTE(world && clock.runners && clock.elapsed<0),0,{},clock.setup,clock.revision};
        reply.control.files=clock.files;
        if (world) reply.actor.position.x+=4;
        if (reply.entering) reply.target.position.x+=4;
        client.sendState(now,reply);
    }
};
}
