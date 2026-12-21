#pragma once
#include "Transport.h"
#include <iphlpapi.h>
#include <cctype>
#pragma comment(lib,"iphlpapi.lib")
#include <string>
#include <vector>

// In-game rooms without room.py. The host creates a room from the pause menu and
// shares the room code privately. A guest copies it and chooses Join
// to save GhostRunLAN.ini. Treat both the code and file as secrets.
namespace ghost::lan::invite
{
// Per-game settings file beside the plugin:
//   [Player] Name=Kacper            shown to everyone in the room
//            RelayTransport=tcp     optional: auto (default), udp or tcp
//   [Host]   Relay=relay.example.com:29571   Internet room through relay.py
//            Address=192.168.1.25  LAN room (default: this PC's LAN address)
//            Port=29570            LAN port
struct Settings
{
    RunnerName name{};
    RelayConfig::Transport transport=RelayConfig::automatic;
    std::wstring relay, address;
    int port=29570;
};
inline Settings loadSettings(const wchar_t* path)
{
    Settings s;
    wchar_t text[128]{};
    auto len=GetPrivateProfileStringW(L"Player",L"Name",L"",text,128,path);
    cleanName(text,len,s.name);
    GetPrivateProfileStringW(L"Player",L"RelayTransport",L"auto",text,128,path);
    if (!_wcsicmp(text,L"udp")) s.transport=RelayConfig::udpOnly;
    else if (!_wcsicmp(text,L"tcp")) s.transport=RelayConfig::tcpOnly;
    len=GetPrivateProfileStringW(L"Host",L"Relay",L"",text,128,path);
    s.relay.assign(text,len);
    len=GetPrivateProfileStringW(L"Host",L"Address",L"",text,128,path);
    s.address.assign(text,len);
    s.port=int(GetPrivateProfileIntW(L"Host",L"Port",29570,path));
    return s;
}

inline bool sha256(const void* data,size_t size,BYTE (&out)[32])
{
    BCRYPT_ALG_HANDLE alg{};
    const bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptHash(alg,nullptr,0,static_cast<PUCHAR>(const_cast<void*>(data)),ULONG(size),out,32)>=0;
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
inline RelayId label(const char* prefix,const RelayId& token)
{
    BYTE input[48]{}, out[32]{};
    const size_t n=strlen(prefix);
    memcpy(input,prefix,n);
    memcpy(input+n,token.data(),token.size());
    RelayId id{};
    if (sha256(input,n+token.size(),out)) memcpy(id.data(),out,id.size());
    SecureZeroMemory(input,sizeof(input));
    return id;
}
inline bool random(void* p,size_t n)
{
    return BCryptGenRandom(nullptr,static_cast<PUCHAR>(p),ULONG(n),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
}

inline std::string hex(const BYTE* p,size_t n)
{
    static const char digits[]="0123456789abcdef";
    std::string s;
    for (size_t i=0;i<n;++i) { s+=digits[p[i]>>4]; s+=digits[p[i]&15]; }
    return s;
}

// RFC 4648 base64url without padding.
inline std::string encode64(const std::vector<BYTE>& in)
{
    static const char table[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i=0;i<in.size();i+=3)
    {
        const DWORD v=DWORD(in[i])<<16 | (i+1<in.size() ? DWORD(in[i+1])<<8 : 0) |
            (i+2<in.size() ? in[i+2] : 0);
        out+=table[v>>18&63];
        out+=table[v>>12&63];
        if (i+1<in.size()) out+=table[v>>6&63];
        if (i+2<in.size()) out+=table[v&63];
    }
    return out;
}
inline bool decode64(const std::string& in,std::vector<BYTE>& out)
{
    out.clear();
    if (in.size()%4==1) return false;
    DWORD v=0;
    int bits=0;
    for (char c:in)
    {
        int d=c>='A' && c<='Z' ? c-'A' : c>='a' && c<='z' ? c-'a'+26 :
            c>='0' && c<='9' ? c-'0'+52 : c=='-' ? 62 : c=='_' ? 63 : -1;
        if (d<0) return false;
        v=v<<6|DWORD(d);
        bits+=6;
        if (bits>=8) { bits-=8; out.push_back(BYTE(v>>bits)); }
    }
    return !(v&((1u<<bits)-1));   // reject non-canonical trailing bits
}

// Room code payload, version 2:
//   version, flags (bit 0 relay), port (LE16), address length,
//   address (IPv4, [IPv6] or DNS name, no port), room secret (32),
//   relay only: room id (16), shared guest token (16);
//   then SHA-256(previous)[0..4).
// The host keeps its own relay token, so code holders cannot act as host.
struct Invite
{
    bool relay{};
    int port{};
    std::string address;
    Secret secret{};
    RelayId room{}, token{};
};
constexpr char prefix[]="GR2-";

inline std::string pack(const Invite& v)
{
    std::vector<BYTE> b{2,BYTE(v.relay ? 1 : 0),BYTE(v.port),BYTE(v.port>>8),BYTE(v.address.size())};
    b.insert(b.end(),v.address.begin(),v.address.end());
    b.insert(b.end(),v.secret.begin(),v.secret.end());
    if (v.relay)
    {
        b.insert(b.end(),v.room.begin(),v.room.end());
        b.insert(b.end(),v.token.begin(),v.token.end());
    }
    BYTE sum[32]{};
    sha256(b.data(),b.size(),sum);
    b.insert(b.end(),sum,sum+4);
    auto text=prefix+encode64(b);
    SecureZeroMemory(b.data(),b.size());
    return text;
}

// Accepts one code, optionally with a label such as "Room code: " before it.
inline bool unpack(std::string text,Invite& v)
{
    v={};
    while (!text.empty() && strchr("\r\n \t",text.back())) text.pop_back();
    const auto at=text.find(prefix);
    if (at==std::string::npos || text.find(prefix,at+1)!=std::string::npos) return false;
    for (size_t k=0;k<at;++k)
        if (!(isalpha(BYTE(text[k])) || strchr(": \t",text[k]))) return false;
    std::vector<BYTE> b;
    if (!decode64(text.substr(at+strlen(prefix)),b) || b.size()<5+1+32+4) return false;
    BYTE sum[32]{};
    sha256(b.data(),b.size()-4,sum);
    bool ok=!memcmp(sum,b.data()+b.size()-4,4) && b[0]==2 && b[1]<=1;
    const size_t length=ok ? b[4] : 0;
    const size_t at2=5+length;
    if (ok && length && length<=63 && b.size()==at2+32+(b[1] ? 32 : 0)+4)
    {
        v.relay=b[1]!=0;
        v.port=b[2]|b[3]<<8;
        v.address.assign(reinterpret_cast<const char*>(b.data()+5),length);
        memcpy(v.secret.data(),b.data()+at2,32);
        if (v.relay)
        {
            memcpy(v.room.data(),b.data()+at2+32,16);
            memcpy(v.token.data(),b.data()+at2+48,16);
        }
        for (char c:v.address)
            if (!(isalnum(BYTE(c)) || strchr("-.:[]",c))) ok=false;
        ok=ok && v.port>=1024 && v.secret!=Secret{} && (!v.relay || (v.room!=RelayId{} && v.token!=RelayId{}));
    }
    else ok=false;
    SecureZeroMemory(b.data(),b.size());
    if (!ok) v={};
    return ok;
}

// The guest's GhostRunLAN.ini for a room code.
inline std::string guestConfig(const Invite& v)
{
    std::string s="[LAN]\r\n";
    if (v.relay)
        s+="Relay="+v.address+":"+std::to_string(v.port)+"\r\nRelayRoom="+hex(v.room.data(),16)+
            "\r\nRelayToken="+hex(v.token.data(),16)+"\r\n";
    else
        s+="Host="+v.address+"\r\nPort="+std::to_string(v.port)+"\r\n";
    s+="Join=1\r\nRoomKey="+hex(v.secret.data(),32)+"\r\n";
    return s;
}

// This PC's first private IPv4 address, for LAN rooms without Address=.
// Picks the private IPv4 of an adapter that is up and has a default
// gateway: the real home network, not a VirtualBox/VPN host-only adapter
// (192.168.56.1 has no gateway). Falls back to the first private address.
inline std::string gatewayAddress()
{
    ULONG size=16384;
    std::vector<BYTE> buffer;
    ULONG result=ERROR_BUFFER_OVERFLOW;
    for (int tries=0;tries<3 && result==ERROR_BUFFER_OVERFLOW;++tries)
    {
        buffer.resize(size);
        result=GetAdaptersAddresses(AF_INET,GAA_FLAG_INCLUDE_GATEWAYS|GAA_FLAG_SKIP_ANYCAST|
            GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,nullptr,
            reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),&size);
    }
    if (result!=NO_ERROR) return {};
    for (auto* a=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());a;a=a->Next)
    {
        if (a->OperStatus!=IfOperStatusUp || a->IfType==IF_TYPE_SOFTWARE_LOOPBACK || !a->FirstGatewayAddress)
            continue;
        for (auto* u=a->FirstUnicastAddress;u;u=u->Next)
        {
            const auto* sa=u->Address.lpSockaddr;
            if (!sa || sa->sa_family!=AF_INET) continue;
            const auto addr=reinterpret_cast<const sockaddr_in*>(sa)->sin_addr;
            if (!privateAddress(addr) || ntohl(addr.s_addr)>>24==127) continue;
            char text[16]{};
            InetNtopA(AF_INET,&addr,text,sizeof(text));
            return text;
        }
    }
    return {};
}
inline std::string lanAddress()
{
    if (auto best=gatewayAddress(); !best.empty()) return best;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2),&wsa)) return {};
    std::string found;
    char name[256]{};
    ADDRINFOA hints{}, *list{};
    hints.ai_family=AF_INET;
    if (!gethostname(name,sizeof(name)) && !getaddrinfo(name,nullptr,&hints,&list))
    {
        for (auto* a=list;a && found.empty();a=a->ai_next)
        {
            const auto addr=reinterpret_cast<sockaddr_in*>(a->ai_addr)->sin_addr;
            if (privateAddress(addr) && ntohl(addr.s_addr)>>24!=127)
            {
                char text[16]{};
                InetNtopA(AF_INET,&addr,text,sizeof(text));
                found=text;
            }
        }
        freeaddrinfo(list);
    }
    WSACleanup();
    return found;
}

struct Room
{
    std::string hostConfig, code;
};

// Splits "host:port" or "[v6]:port"; the host part keeps its brackets.
inline bool splitRelay(const std::string& relay,std::string& host,int& port)
{
    const auto colon=relay.rfind(':');
    if (colon==std::string::npos || colon==0 || colon+1==relay.size() || relay.size()-colon>6) return false;
    for (size_t k=colon+1;k<relay.size();++k) if (!isdigit(BYTE(relay[k]))) return false;
    host=relay.substr(0,colon);
    port=atoi(relay.c_str()+colon+1);
    if (port<1024 || port>65535 || host.size()>63) return false;
    if (host[0]=='[')
    {
        IN6_ADDR a{};
        return host.size()>2 && host.back()==']' &&
            InetPtonA(AF_INET6,host.substr(1,host.size()-2).c_str(),&a)==1;
    }
    std::wstring wide(host.begin(),host.end());
    in_addr a{};
    return InetPtonA(AF_INET,host.c_str(),&a)==1 || hostName(wide.c_str());
}

// Settings are ASCII. Other characters become '?', which validation rejects.
inline std::string narrow(const std::wstring& w)
{
    std::string s;
    for (auto c:w) s+=c>0 && c<128 ? char(c) : '?';
    return s;
}

// A fresh room: new secret, keys and relay tokens. LAN rooms use Address=
// (or this PC's LAN address); relay rooms use Relay=.
inline bool create(const Settings& settings,Room& room,const char*& error)
{
    room={};
    Invite v{};
    if (!settings.relay.empty())
    {
        if (!splitRelay(narrow(settings.relay),v.address,v.port)) { error="Check Relay= in settings"; return false; }
        v.relay=true;
    }
    else
    {
        v.address=settings.address.empty() ? lanAddress() : narrow(settings.address);
        in_addr a{};
        if (v.address.empty() || InetPtonA(AF_INET,v.address.c_str(),&a)!=1 || !privateAddress(a))
        { error="Set [Host] Address= to this PC's LAN IP"; return false; }
        v.port=settings.port;
        if (v.port<1024 || v.port>65535) { error="Check [Host] Port= in settings"; return false; }
    }
    RelayId hostToken{};
    if (!random(v.secret.data(),32) || !random(hostToken.data(),16) || !random(v.token.data(),16))
    { error="Random generator failed"; return false; }
    std::string& h=room.hostConfig;
    h="[LAN]\r\n";
    if (v.relay)
    {
        v.room=label("ghostrun room",hostToken);
        h+="Relay="+narrow(settings.relay)+"\r\nRelayRoom="+hex(v.room.data(),16)+
            "\r\nRelayToken="+hex(hostToken.data(),16)+"\r\n";
        const auto guest=hex(label("ghostrun slot",v.token).data(),16);
        for (int i=1;i<capacity;++i) h+="RelayGuest"+std::to_string(i)+"="+guest+"\r\n";
    }
    else
    {
        v.token={};
        h+="Host="+v.address+"\r\nPort="+std::to_string(v.port)+"\r\n";
    }
    h+="Slot=0\r\nRoomKey="+hex(v.secret.data(),32)+"\r\n";
    room.code=pack(v);
    SecureZeroMemory(&v.secret,sizeof(v.secret));
    SecureZeroMemory(&hostToken,sizeof(hostToken));
    return true;
}

// Replace a file atomically. Configs hold keys, so they are written whole.
inline bool writeFile(const wchar_t* path,const std::string& text)
{
    std::wstring temp=std::wstring(path)+L".tmp";
    HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    const bool ok=WriteFile(h,text.data(),DWORD(text.size()),&written,nullptr) &&
        written==text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(temp.c_str(),path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

inline bool readFile(const wchar_t* path,std::string& text)
{
    text.clear();
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    char buffer[1024];
    DWORD got{};
    const bool ok=ReadFile(h,buffer,sizeof(buffer),&got,nullptr) && got<sizeof(buffer);
    CloseHandle(h);
    if (ok) text.assign(buffer,got);
    SecureZeroMemory(buffer,sizeof(buffer));
    return ok;
}
inline bool readClipboard(std::string& text)
{
    text.clear();
    if (!OpenClipboard(nullptr)) return false;
    if (HANDLE data=GetClipboardData(CF_UNICODETEXT))
        if (auto p=static_cast<const wchar_t*>(GlobalLock(data)))
        {
            // Codes are ASCII; anything else makes the text unusable.
            const auto limit=std::min<size_t>(4096,GlobalSize(data)/sizeof(wchar_t));
            for (size_t k=0;k<limit && p[k];++k) text+=p[k]<128 ? char(p[k]) : '?';
            GlobalUnlock(data);
        }
    CloseClipboard();
    return !text.empty();
}
inline bool writeClipboard(const std::string& text)
{
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,(text.size()+1)*sizeof(wchar_t));
    if (!memory) return false;
    auto p=static_cast<wchar_t*>(GlobalLock(memory));
    if (!p) { GlobalFree(memory); return false; }
    for (size_t k=0;k<text.size();++k) p[k]=wchar_t(BYTE(text[k]));
    p[text.size()]=0;
    GlobalUnlock(memory);
    bool ok=false;
    if (OpenClipboard(nullptr))
    {
        ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory)!=nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(memory);
    return ok;
}
struct Clipboard
{
    static bool read(std::string& text) { return readClipboard(text); }
    static bool write(const std::string& text) { return writeClipboard(text); }
};
}
