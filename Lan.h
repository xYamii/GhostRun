#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstring>
#include "Models.h"
#include "Missions.h"
#include "Start.h"
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace ghost::lan
{
constexpr int capacity=8;
constexpr int maxBones=42;
constexpr DWORD timeout=2000;
using Secret=std::array<BYTE,32>;

// Protocol 6 is little endian, IEEE binary32. Never transmit game pointers,
// local cache indices, strings, or geometry. All fields are authenticated.
struct Pose
{
    Position position, right, forward, up;
    WORD model;
    BYTE area, vehicle;
};
struct Bone { int16_t v[12]; };
struct Control
{
    DWORD epoch;
    LONG elapsed;
    BYTE ready, runners;
    WORD reserved;
    Segment segment{};
};
struct State
{
    Pose actor, target;
    BYTE entering, count, holding, reserved;
    Bone bones[maxBones];
    Control control;
    Progress progress;
    WeatherFrame weather;
};
struct Header
{
    uint64_t stamp;
    DWORD magic;
    BYTE from, to, runner, version;
};
struct Datagram
{
    Header header;
    BYTE nonce[12], tag[16], payload[sizeof(State)];
};
static_assert(sizeof(Header)==16 && sizeof(Pose)==52 && sizeof(State)==1152);
static_assert(sizeof(Datagram)==1200);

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
    if (!s.weather.valid() || !s.progress.valid() || !c.segment.valid() || c.ready>1 || c.reserved || c.elapsed < -3000 || c.elapsed>86400000 ||
        (c.runners && (!(c.runners&1) || !c.epoch)) || (!c.runners && c.elapsed))
        return false;
    if (!validPose(s.actor) || s.reserved || s.holding>1 || s.entering>1 ||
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
    bool crypt(Datagram& d, State& s, bool send) const
    {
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
        span=active(now) && dt<=200 && !current.holding && !s.holding ? dt : 0;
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

struct Config
{
    int slot{}, port{};
    in_addr host{};
    Secret keys[capacity]{};
};
inline bool load(const wchar_t* path, Config& cfg)
{
    cfg.slot=int(GetPrivateProfileIntW(L"LAN",L"Slot",99,path));
    cfg.port=int(GetPrivateProfileIntW(L"LAN",L"Port",0,path));
    wchar_t ip[32]{};
    GetPrivateProfileStringW(L"LAN",L"Host",L"",ip,32,path);
    if (cfg.slot<0 || cfg.slot>=capacity || cfg.port<1024 || cfg.port>65535 ||
        InetPtonW(AF_INET,ip,&cfg.host)!=1 || !privateAddress(cfg.host))
        return false;
    bool any=false;
    for (int i=1;i<capacity;++i)
    {
        if (cfg.slot && cfg.slot!=i) continue;
        wchar_t field[]=L"Key0", hex[68]{};
        field[3]=wchar_t(L'0'+i);
        const auto len=GetPrivateProfileStringW(L"LAN",field,L"",hex,68,path);
        if (!len) continue;
        if (len!=64) return false;
        for (int k=0;k<64;++k)
        {
            const auto c=hex[k];
            const int v=c>=L'0' && c<=L'9' ? c-L'0' : c>=L'a' && c<=L'f' ? c-L'a'+10 : -1;
            if (v<0) return false;
            auto& byte=cfg.keys[i][k/2];
            byte=BYTE(byte*16+v);
        }
        SecureZeroMemory(hex,sizeof(hex));
        if (cfg.keys[i]==Secret{}) return false;
        any=true;
    }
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
    bool hasSent{};
    static constexpr DWORD magic=0x314E5247;
    static constexpr uint64_t skew=100000000; // ten seconds in FILETIME units

    void transmit(int to,int runner,State& state)
    {
        Datagram d{};
        serial=(std::max)(serial+1,wallTime());
        d.header={serial,magic,BYTE(slot),BYTE(to),BYTE(runner),6};
        if (channels[slot ? slot : to].crypt(d,state,true))
            sendto(sock,reinterpret_cast<const char*>(&d),sizeof(d),0,
                reinterpret_cast<const sockaddr*>(&endpoints[to]),sizeof(sockaddr_in));
    }
public:
    int slot=-1;
    Track tracks[capacity]{};
    int localPort() const
    {
        sockaddr_in bound{};
        int n=sizeof(bound);
        return getsockname(sock,reinterpret_cast<sockaddr*>(&bound),&n)==0 ? ntohs(bound.sin_port) : 0;
    }
    bool online() const { return slot>=0; }
    void close()
    {
        if (sock!=INVALID_SOCKET) closesocket(sock);
        sock=INVALID_SOCKET;
        for (auto& c:channels) c.close();
        for (auto& t:tracks) t={};
        if (started) WSACleanup();
        started=hasSent=false;
        slot=-1;
    }
    bool open(Config& cfg)
    {
        if (online() || cfg.slot<0 || cfg.slot>=capacity || !privateAddress(cfg.host) ||
            cfg.port>65535 || (cfg.port<1024 && !(cfg.port==0 && cfg.slot==0 &&
            cfg.host.s_addr==htonl(INADDR_LOOPBACK)))) return false;
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2,2),&wsa)) return false;
        started=true;
        sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        sockaddr_in host{};
        host.sin_family=AF_INET;
        host.sin_addr=cfg.host;
        host.sin_port=htons(u_short(cfg.port));
        endpoints[0]=host;
        sockaddr_in local=host;
        if (cfg.slot)
        {
            if (ntohl(cfg.host.s_addr)>>24!=127) local.sin_addr.s_addr=INADDR_ANY;
            local.sin_port=0;
        }
        BOOL exclusive=TRUE;
        u_long nonblocking=1;
        if (sock==INVALID_SOCKET ||
            setsockopt(sock,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive)) ||
            bind(sock,reinterpret_cast<const sockaddr*>(&local),sizeof(local)) ||
            ioctlsocket(sock,FIONBIO,&nonblocking))
        {
            close();
            return false;
        }
        bool any=false;
        for (int i=1;i<capacity;++i)
        {
            if ((cfg.slot && cfg.slot!=i) || cfg.keys[i]==Secret{}) continue;
            if (!channels[i].open(cfg.keys[i])) { close(); return false; }
            any=true;
        }
        if (!any) { close(); return false; }
        slot=cfg.slot;
        return true;
    }
    bool due(DWORD now) const { return online() && (!hasSent || now-sent>=50); }
    void sendState(DWORD now, State& local)
    {
        if (!due(now) || !valid(local)) return;
        sent=hasSent && now-sent<100 ? sent+50 : now;
        hasSent=true;
        if (slot) transmit(0,slot,local);
        else
            for (int i=1;i<capacity;++i)
                if (tracks[i].active(now)) transmit(i,0,local);
    }
    void poll(DWORD now)
    {
        if (!online()) return;
        // Bound both validation work and amplification even on a busy LAN.
        for (int budget=0;budget<32;++budget)
        {
            Datagram d{};
            sockaddr_in source{};
            int length=sizeof(source);
            int size=recvfrom(sock,reinterpret_cast<char*>(&d),sizeof(d),0,
                reinterpret_cast<sockaddr*>(&source),&length);
            if (size==SOCKET_ERROR)
            {
                if (WSAGetLastError()==WSAEMSGSIZE) continue;
                break;
            }
            const auto& h=d.header;
            if (size!=sizeof(d) || !privateAddress(source.sin_addr) || h.magic!=magic ||
                h.version!=6 || h.to!=slot || h.runner>=capacity || h.runner==slot)
                continue;
            if (slot)
            {
                if (h.from || source.sin_addr.s_addr!=endpoints[0].sin_addr.s_addr ||
                    source.sin_port!=endpoints[0].sin_port) continue;
            }
            else if (h.from!=h.runner) continue;

            auto& track=tracks[h.runner];
            const auto clock=wallTime();
            if (h.stamp<=track.stamp || h.stamp<clock-skew || h.stamp>clock+skew ||
                (track.active(now) && now-track.arrived<15 && !slot))
                continue;
            State state{};
            if (!channels[slot ? slot : h.runner].crypt(d,state,false) || !valid(state) ||
                (h.runner!=0 && (state.control.runners || state.control.segment.first || state.weather.from)))
                continue;
            track.update(state,h.stamp,now);
            if (!slot)
            {
                endpoints[h.runner]=source;
                for (int i=1;i<capacity;++i)
                    if (i!=h.runner && tracks[i].active(now))
                        transmit(i,h.runner,state);
            }
        }
    }
};

// With no room file, F8 creates an ephemeral pair bound only to loopback.
// The second socket receives P1 through the normal relay and returns P2.
class Mirror
{
    Session client;
    uint64_t echoed{};
public:
    bool active() const { return client.online(); }
    void close() { client.close(); echoed=0; }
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
        if (!client.due(now) || (echoed && host.stamp==echoed)) return;
        State reply=host.stamp ? host.current : initial;
        reply.weather={};
        reply.control={reply.control.epoch,0,1,0,0};
        reply.actor.position.x+=4;
        if (reply.entering) reply.target.position.x+=4;
        client.sendState(now,reply);
        echoed=host.stamp;
    }
};
}
