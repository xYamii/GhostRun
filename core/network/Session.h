#pragma once
#include "Directory.h"
#include <type_traits>
#include "core/packs/Transfer.h"
#include "core/packs/Publication.h"

namespace ghost::lan
{
struct SaveChunk
{
    SaveHash hash;
    DWORD index;
    BYTE bytes[saves::chunkSize];
    BYTE padding[payloadBytes-sizeof(hash)-sizeof(index)-sizeof(bytes)];
};
struct SharedChunk
{
    SaveHash hash;
    DWORD revision,index;
    BYTE bytes[share::chunk];
    BYTE padding[payloadBytes-sizeof(hash)-8-sizeof(bytes)];
};
static_assert(sizeof(SaveChunk)==payloadBytes && sizeof(SharedChunk)==payloadBytes);

template<class State>
struct PeerHistory
{
    State previous{}, current{};
    uint64_t stamp{};
    DWORD arrived{}, span{};
    bool active(DWORD now) const { return stamp && now-arrived<timeout; }
    bool urgent(const State&) const { return false; }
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
};

// One instantiation per game. Its codec owns the snapshot layout, protocol
// discriminator, validation and the save/replay types accepted by the host.
template<class Codec>
class RoomSession
{
    using State=typename Codec::State;
    using Track=typename Codec::Track;
    static constexpr BYTE protocol=Codec::version;
    static_assert(std::is_trivially_copyable_v<State> && sizeof(State)==payloadBytes);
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
    // Optional authenticated echo. Older peers ignore the extra datagram.
    // Keep probes out of snapshot ordering, liveness and endpoint selection.
    static constexpr DWORD pingMagic=0x31505247;
    struct Probe
    {
        DWORD id;
        WORD milliseconds[capacity];
        BYTE padding[payloadBytes-sizeof(DWORD)-capacity*sizeof(WORD)];
    };
    struct Meter
    {
        uint64_t stamp{};
        DWORD sent{},sample{},id{};
        WORD ms{};
        bool pending{};
    };
    Meter meters[capacity]{};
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
    SOCKET discovery=INVALID_SOCKET;
    directory::Listing listing{};
    void announce(DWORD now)
    {
        if (!listed()) return;
        listing.players=1;
        for (int i=1;i<capacity;++i) if (tracks[i].active(now)) ++listing.players;
        if (discovery==INVALID_SOCKET) return;
        for (int i=0;i<4;++i)
        {
            directory::Packet request{};
            sockaddr_in source{};
            int length=sizeof(source);
            const int size=recvfrom(discovery,reinterpret_cast<char*>(&request),sizeof(request),0,
                reinterpret_cast<sockaddr*>(&source),&length);
            if (size==SOCKET_ERROR) break;
            if (size!=sizeof(request) || request.magic!=directory::queryMagic || request.protocol!=protocol ||
                !privateAddress(source.sin_addr) || ntohs(source.sin_port)<1024) continue;
            directory::Packet reply{};
            reply.magic=directory::replyMagic;
            reply.protocol=protocol;
            reply.request=request.request;
            reply.count=1;
            reply.entries[0]=listing;
            sendto(sock,reinterpret_cast<char*>(&reply),sizeof(reply),0,
                reinterpret_cast<sockaddr*>(&source),length);
        }
    }
    void hello(DWORD now)
    {
        if (!relay.enabled || slot || (helloSent && now-lastHello<1000)) return;
        struct { RelayUp head; RelayId guests[capacity-1]; directory::Listing listing; } out{};
        out.head={relayUpMagic,relayVersion,0,relayHello,0,relay.room,relay.token};
        for (int i=1;i<capacity;++i) out.guests[i-1]=relay.guests[i];
        out.listing=listing;
        relaySend(&out,listed() ? sizeof(out) : offsetof(decltype(out),listing));
        lastHello=now;
        helloSent=true;
    }
public:
    int slot=-1;
    Track tracks[capacity]{};
    typename Codec::Transfer transfer;
    typename Codec::Publication publication;
    // Browse on an isolated worker session. Reuse the game's relay framing
    // and UDP-to-TCP fallback. No game keys or seats are needed to browse.
    bool browse(const RelayConfig& target,std::vector<directory::Entry>& found,bool localOnly=false)
    {
        using namespace directory;
        if (started) return false;
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2,2),&wsa)) return false;
        started=true;
        struct Cleanup { RoomSession& owner; ~Cleanup() { owner.close(); } } cleanup{*this};
        relay=target;
        sock=socket(relay.enabled ? relay.address.si_family : AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        u_long nonblocking=1;
        BOOL broadcast=TRUE;
        if (sock==INVALID_SOCKET || ioctlsocket(sock,FIONBIO,&nonblocking) ||
            (!relay.enabled && setsockopt(sock,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<char*>(&broadcast),sizeof(broadcast))))
            return false;
        sockaddr_in lan{};
        lan.sin_family=AF_INET;
        lan.sin_port=htons(discoveryPort);
        lan.sin_addr.s_addr=localOnly ? htonl(INADDR_LOOPBACK) : INADDR_BROADCAST;
        Packet ask{};
        ask.magic=queryMagic;
        ask.protocol=protocol;
        if (!invite::random(&ask.request,sizeof(ask.request))) return false;
        const DWORD start=GetTickCount();
        DWORD last=start-500;
        bool sentQuery=false;
        while (GetTickCount()-start<(relay.enabled ? 6500u : 1100u))
        {
            const DWORD now=GetTickCount();
            tend(now);
            if (now-last>=400)
            {
                if (relay.enabled) relaySend(&ask,sizeof(ask));
                else if (sendto(sock,reinterpret_cast<char*>(&ask),sizeof(ask),0,
                    reinterpret_cast<sockaddr*>(&lan),sizeof(lan))==sizeof(ask)) sentQuery=true;
                last=now;
            }
            for (int i=0;i<32;++i)
            {
                Packet reply{};
                SOCKADDR_INET peer{};
                int len=sizeof(peer);
                const int size=relayReceive(reinterpret_cast<char*>(&reply),sizeof(reply),peer,len);
                if (size==SOCKET_ERROR) break;
                if (size!=sizeof(reply) || reply.magic!=replyMagic || reply.request!=ask.request ||
                    reply.protocol!=protocol || reply.count>8) continue;
                if (relay.enabled)
                {
                    if (!sameAddress(peer,relay.address) || (reply.cursor &&
                        (reply.cursor!=ask.cursor+reply.count || !reply.count || reply.cursor>512))) continue;
                    relayHeard=true;
                }
                else if (peer.si_family!=AF_INET || !privateAddress(peer.Ipv4.sin_addr) ||
                    ntohs(peer.Ipv4.sin_port)<1024 || reply.count!=1) continue;
                for (int j=0;j<reply.count && found.size()<512;++j)
                {
                    const auto& item=reply.entries[j];
                    if (!directory::valid(item,protocol,relay.enabled) ||
                        std::any_of(found.begin(),found.end(),[&](const Entry& e) {
                            return e.listing.header.id==item.header.id;
                        })) continue;
                    found.push_back({item,peer.Ipv4.sin_addr,ntohs(peer.Ipv4.sin_port)});
                }
                if (!relay.enabled) continue;
                if (!reply.cursor || found.size()>=512) return true;
                ask.cursor=reply.cursor;
                if (!invite::random(&ask.request,sizeof(ask.request))) return false;
                last=now-500;
                break;
            }
            Sleep(10);
        }
        return relay.enabled ? !found.empty() : sentQuery;
    }
    bool advertise(const directory::Listing& item)
    {
        if (slot || !directory::valid(item,protocol,relay.enabled) ||
            (relay.enabled && item.header.id!=relay.room)) return false;
        if (!relay.enabled)
        {
            discovery=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
            sockaddr_in address{};
            address.sin_family=AF_INET;
            address.sin_port=htons(directory::discoveryPort);
            sockaddr_in bound{};
            int length=sizeof(bound);
            if (getsockname(sock,reinterpret_cast<sockaddr*>(&bound),&length)) return false;
            if (ntohl(bound.sin_addr.s_addr)>>24==127) address.sin_addr=bound.sin_addr;
            u_long nonblocking=1;
            if (discovery==INVALID_SOCKET || ioctlsocket(discovery,FIONBIO,&nonblocking) ||
                bind(discovery,reinterpret_cast<sockaddr*>(&address),sizeof(address))) return false;
        }
        listing=item;
        helloSent=false;
        return true;
    }
    bool listed() const { return listing.players!=0; }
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
        if (discovery!=INVALID_SOCKET) closesocket(discovery);
        discovery=INVALID_SOCKET;
        if (listed() && relay.enabled)
        {
            listing={};
            helloSent=false;
            hello(GetTickCount()); // Withdraw promptly. Idle listings also expire.
        }
        listing={};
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
        for (auto& m:meters) m={};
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
        if (!online() || joining() || (!transition && !due(now)) || !Codec::valid(local)) return;
        sent=!transition && hasSent && now-sent<100 ? sent+50 : now;
        hasSent=true;
        if (slot) transmit(0,slot,local);
        else for (int i=1;i<capacity;++i)
        {
            if (!tracks[i].active(now)) continue;
            transmit(i,0,local);
            probe(i,now);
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
            if (!guest.request || !Codec::hasSave(host.segment) || host.runners ||
                guest.epoch!=host.epoch || guest.revision!=host.revision || guest.setup!=host.setup || !transfer.block ||
                !transfer.verified || transfer.hash!=Codec::saveHash(host.segment)) continue;
            // At most four 1 KiB chunks per guest per state interval. A
            // dropped chunk is requested again by the next guest snapshot.
            SaveChunk part{};
            part.hash=transfer.hash;
            const DWORD first=guest.request-1;
            for (DWORD k=first;k<first+4 && k<Codec::Transfer::chunks;++k)
            {
                part.index=k;
                memcpy(part.bytes,transfer.block->data()+k*saves::chunkSize,sizeof(part.bytes));
                transmit(i,0,part,saveMagic);
            }
        }
    }
    // Round trip to the host including both game loops. Never subtract
    // timestamps from different PCs. Zero means no recent measurement.
    int latency(int seat,DWORD now) const
    {
        if (seat<=0 || seat>=capacity) return 0;
        const auto& m=meters[seat];
        return now-m.sample<5000 ? m.ms : 0;
    }
private:
    void probe(int seat,DWORD now)
    {
        auto& m=meters[seat];
        if (m.id && now-m.sent<1200) return;
        m.sent=now;
        m.pending=true;
        Probe packet{};
        packet.id=++m.id;
        for (int i=1;i<capacity;++i)
            if (tracks[i].active(now)) packet.milliseconds[i]=WORD(latency(i,now));
        transmit(seat,0,packet,pingMagic);
    }
    void echo(Datagram& d,DWORD now)
    {
        const auto& h=d.header;
        if ((slot && h.runner) || !tracks[h.runner].active(now)) return;
        auto& m=meters[h.runner];
        Probe packet{};
        if (h.stamp<=m.stamp || !channels[slot ? slot : h.runner].crypt(d,packet,false)) return;
        if (slot)
        {
            if (m.stamp && now-m.sent<500) return;
            m.sent=now;
            for (int i=1;i<capacity;++i)
            {
                meters[i].ms=packet.milliseconds[i];
                meters[i].sample=now;
            }
            transmit(0,slot,packet,pingMagic);
        }
        else
        {
            if (!m.pending || packet.id!=m.id || now-m.sent>=1200) return;
            m.pending=false;
            m.sample=now;
            m.ms=WORD((std::max)(1UL,now-m.sent));
        }
        m.stamp=h.stamp;
    }
public:
    void poll(DWORD now)
    {
        if (!online()) return;
        tend(now);
        announce(now);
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
                (h.magic!=magic && h.magic!=pingMagic && h.magic!=saveMagic && h.magic!=sharedMagic) ||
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
            if (h.magic==pingMagic) { echo(d,now); continue; }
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
            if (h.stamp<=(std::max)(track.stamp,floor[h.runner])) continue;
            // A one-shot transition before a blocking load can arrive in
            // the same poll as a normal snapshot. Throttle ordinary repeats.
            const bool rapid=!slot && track.active(now) && now-track.arrived<15;
            State state{};
            if (!channels[slot ? slot : h.runner].crypt(d,state,false) || !Codec::valid(state) ||
                (!h.runner && (state.control.countdownAck || state.control.request || state.control.files.request ||
                    (state.control.files.length && !Codec::selected(state.control.segment)))) ||
                (h.runner!=0 && (state.presence==Presence::Organizer || state.control.phase!=Phase::Lobby ||
                    state.control.runners || Codec::selected(state.control.segment))))
                continue;
            if (rapid && !track.urgent(state)) continue;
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
template<class Codec>
class LoopbackRoom
{
    using State=typename Codec::State;
    using Session=RoomSession<Codec>;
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
        if (world) Codec::offsetDemo(reply);
        client.sendState(now,reply);
    }
};
}
