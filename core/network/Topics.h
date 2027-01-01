#pragma once
#include "Invite.h"
#include <cstdlib>
#include <functional>

// Client for the relay's topic rooms (class Topics in relay.py). Nobody hosts:
// each member publishes to the relay, which copies the update to the members
// subscribed to its topic and keeps the newest one for those who come later.
namespace ghost::topics
{
using lan::RelayId;
using lan::Secret;
using Transport=lan::RelayConfig::Transport;

// Everything a room needs follows from the relay address and one secret.
// Treat the code as a password: whoever has it can join and read the room.
struct Code
{
    std::string address;            // IPv4, [IPv6] or DNS name
    int port{};
    Secret secret{};
};
constexpr char codePrefix[]="GRT1-";

inline bool parseRelay(const std::string& text,Code& code) { return lan::invite::splitRelay(text,code.address,code.port); }

inline std::string pack(const Code& code)
{
    std::vector<BYTE> b{BYTE(code.port),BYTE(code.port>>8),BYTE(code.address.size())};
    b.insert(b.end(),code.address.begin(),code.address.end());
    b.insert(b.end(),code.secret.begin(),code.secret.end());
    BYTE sum[32]{};
    lan::invite::sha256(b.data(),b.size(),sum);
    b.insert(b.end(),sum,sum+4);
    return codePrefix+lan::invite::encode64(b);
}

// Finds one code in text such as a chat message.
inline bool unpack(const std::string& text,Code& code)
{
    code={};
    const auto at=text.find(codePrefix);
    if (at==std::string::npos || text.find(codePrefix,at+1)!=std::string::npos) return false;
    const auto begin=at+strlen(codePrefix);
    auto end=begin;
    while (end<text.size() && (isalnum(BYTE(text[end])) || text[end]=='-' || text[end]=='_')) ++end;
    std::vector<BYTE> b;
    if (!lan::invite::decode64(text.substr(begin,end-begin),b) || b.size()<3 || b.size()!=size_t(3+b[2]+32+4)) return false;
    BYTE sum[32]{};
    lan::invite::sha256(b.data(),b.size()-4,sum);
    if (memcmp(sum,b.data()+b.size()-4,4)) return false;
    const std::string relay=std::string(b.begin()+3,b.begin()+3+b[2])+":"+std::to_string(b[0]|b[1]<<8);
    if (!parseRelay(relay,code)) { code={}; return false; }
    memcpy(code.secret.data(),b.data()+3+b[2],32);
    return code.secret!=Secret{};
}

class Keys
{
    Secret secret{};
    void derive(const char* purpose,const std::string& name,BYTE (&out)[32]) const
    {
        std::string input=purpose;
        input.append(reinterpret_cast<const char*>(secret.data()),secret.size());
        input+=name;
        lan::invite::sha256(input.data(),input.size(),out);
        SecureZeroMemory(input.data(),input.size());
    }
public:
    RelayId room{}, token{};
    explicit Keys(const Secret& from) : secret(from)
    {
        BYTE out[32];
        derive("ghostrun topic token","",out);
        memcpy(token.data(),out,16);
        room=lan::invite::label("ghostrun topic room",token);
    }
    Secret payload() const
    {
        Secret key{};
        BYTE out[32];
        derive("ghostrun topic key","",out);
        memcpy(key.data(),out,32);
        return key;
    }
    // The relay sees which members share a topic, but not its name.
    uint64_t topic(const std::string& name) const
    {
        BYTE out[32];
        derive("ghostrun topic name",name,out);
        uint64_t id;
        memcpy(&id,out,8);
        return id;
    }
};

#pragma pack(push,1)
struct Up { DWORD magic; BYTE version,kind; WORD zero; uint64_t cookie; };
struct Down { DWORD magic; BYTE version,kind,from,zero; };
struct Subscribe { Up up; RelayId room,token; uint64_t client; };
struct UpdateHeader { uint64_t topic; DWORD sequence; BYTE stream,zero[3]; };
template<size_t Size> struct Update { UpdateHeader header; BYTE nonce[12],tag[16],payload[Size]; };
#pragma pack(pop)
static_assert(sizeof(Up)==16 && sizeof(Down)==8 && sizeof(Subscribe)==56 && sizeof(Update<1>)==45);
constexpr DWORD upMagic=0x55545247, downMagic=0x44545247;        // "GRTU", "GRTD"
constexpr BYTE version=1;
enum UpKind : BYTE { subscribeKind=1, publishKind, leaveKind };
enum DownKind : BYTE { challengeKind=1, welcomeKind, updateKind, fullKind };
constexpr size_t maxTopics=16, maxPayload=484;

// One UDP or TCP connection to the relay. Never blocks except in wait().
class Link
{
    SOCKET sock=INVALID_SOCKET;
    bool stream{}, connecting{};
    std::vector<BYTE> in, out;

    bool wouldBlock() const { return WSAGetLastError()==WSAEWOULDBLOCK; }
    bool flush()
    {
        while (!out.empty())
        {
            const int sent=::send(sock,reinterpret_cast<const char*>(out.data()),int(out.size()),0);
            if (sent<=0) return wouldBlock();
            out.erase(out.begin(),out.begin()+sent);
        }
        return true;
    }
public:
    Link()=default;
    Link(const Link&)=delete;
    Link& operator=(const Link&)=delete;
    ~Link() { close(); }
    bool tcp() const { return stream; }
    void close()
    {
        if (sock!=INVALID_SOCKET) closesocket(sock);
        sock=INVALID_SOCKET;
        connecting=false;
        in.clear();
        out.clear();
    }
    bool open(const SOCKADDR_INET& address,bool useTcp)
    {
        close();
        stream=useTcp;
        sock=socket(address.si_family,stream ? SOCK_STREAM : SOCK_DGRAM,stream ? IPPROTO_TCP : IPPROTO_UDP);
        u_long on=1;
        if (sock==INVALID_SOCKET || ioctlsocket(sock,FIONBIO,&on)) { close(); return false; }
        if (stream) setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&on),sizeof(on));
        if (connect(sock,reinterpret_cast<const sockaddr*>(&address),lan::addressLength(address)))
        {
            if (!stream || !wouldBlock()) { close(); return false; }
            connecting=true;
        }
        return true;
    }
    // Waits for data for at most this long. False when the connection is lost.
    bool wait(int milliseconds)
    {
        if (sock==INVALID_SOCKET) { Sleep(milliseconds); return false; }
        fd_set readable,writable,failed;
        FD_ZERO(&readable);
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        FD_SET(sock,&readable);
        FD_SET(sock,&failed);
        if (connecting || !out.empty()) FD_SET(sock,&writable);
        const timeval limit{0,milliseconds*1000};
        const int ready=select(0,&readable,&writable,&failed,&limit);
        if (ready<0 || (connecting && FD_ISSET(sock,&failed))) return false;
        if (FD_ISSET(sock,&writable)) { connecting=false; return flush(); }
        return true;
    }
    // Closing TCP with unread data resets the connection and can discard our last
    // words. Say that we are done, then read until the relay closes its side.
    void finish()
    {
        if (!stream || sock==INVALID_SOCKET || connecting) return;
        for (int i=0;i<10 && !out.empty();++i) if (!wait(20)) return;
        shutdown(sock,SD_SEND);
        std::vector<BYTE> ignored;
        for (int i=0;i<25;++i)
        {
            int got;
            while ((got=next(ignored))>0) {}
            if (got<0 || !wait(20)) return;
        }
    }
    bool send(const void* data,size_t size)
    {
        if (sock==INVALID_SOCKET) return false;
        const auto bytes=static_cast<const BYTE*>(data);
        if (!stream)
        {
            ::send(sock,static_cast<const char*>(data),int(size),0);    // UDP may lose it anyway
            return true;
        }
        // Positions are worthless when late. Skip new ones while a connection stalls.
        if (out.size()+size+2>4096) return true;
        out.push_back(BYTE(size>>8));
        out.push_back(BYTE(size));
        out.insert(out.end(),bytes,bytes+size);
        return connecting || flush();
    }
    // 1 with a packet, 0 with nothing to read, -1 when the connection is lost.
    int next(std::vector<BYTE>& packet)
    {
        BYTE buffer[2048];
        for (;;)
        {
            if (stream && in.size()>=2)
            {
                const size_t size=size_t(in[0])<<8|in[1];
                if (size>sizeof(buffer)) return -1;
                if (in.size()>=2+size)
                {
                    packet.assign(in.begin()+2,in.begin()+2+size);
                    in.erase(in.begin(),in.begin()+2+size);
                    return 1;
                }
            }
            if (sock==INVALID_SOCKET) return -1;
            if (connecting) return 0;
            const int got=recv(sock,reinterpret_cast<char*>(buffer),sizeof(buffer),0);
            if (stream && !got) return -1;
            if (got<0)
            {
                if (wouldBlock()) return 0;
                // UDP: the relay's port was closed a moment ago, or an odd packet.
                if (!stream && (WSAGetLastError()==WSAECONNRESET || WSAGetLastError()==WSAEMSGSIZE)) continue;
                return -1;
            }
            if (stream) in.insert(in.end(),buffer,buffer+got);
            else { packet.assign(buffer,buffer+got); return 1; }
        }
    }
};

// May look up a name, which can take seconds.
inline bool resolve(const Code& code,SOCKADDR_INET& address)
{
    address={};
    std::string bare=code.address.front()=='[' ? code.address.substr(1,code.address.size()-2) : code.address;
    // Windows answers with ::1 first, where a relay on 127.0.0.1 does not listen.
    if (!_stricmp(bare.c_str(),"localhost")) bare="127.0.0.1";
    const std::wstring wide(bare.begin(),bare.end());
    if (InetPtonW(AF_INET6,wide.c_str(),&address.Ipv6.sin6_addr)==1)
    {
        address.si_family=AF_INET6;
        address.Ipv6.sin6_port=htons(u_short(code.port));
        return true;
    }
    address={};
    if (InetPtonW(AF_INET,wide.c_str(),&address.Ipv4.sin_addr)==1)
    {
        address.si_family=AF_INET;
        address.Ipv4.sin_port=htons(u_short(code.port));
        return true;
    }
    return lan::resolveRelay(wide.c_str(),code.port,address);
}

// A member of one room. Everything runs on the thread that calls poll().
class Client
{
public:
    enum class State { Connecting, Online, Full, Unreachable };
    static constexpr int64_t repeat=1000, tryFor=3000, silence=5000;

    Client(const Code& code,Transport transport)
        : keys(code.secret), code(code), transport(transport), useTcp(transport==lan::RelayConfig::tcpOnly)
    {
        WSADATA wsa{};
        started=!WSAStartup(MAKEWORD(2,2),&wsa);
        Secret key=keys.payload();
        usable=started && cipher.open(key) && lan::randomClient(id);
        SecureZeroMemory(&key,sizeof(key));
        SecureZeroMemory(&this->code.secret,sizeof(Secret));
    }
    ~Client()
    {
        link.close();
        cipher.close();
        if (started) WSACleanup();
    }
    Client(const Client&)=delete;
    Client& operator=(const Client&)=delete;

    const Keys keys;
    uint64_t client() const { return id; }
    State state() const { return current; }
    bool tcp() const { return link.tcp(); }
    // The relay's clock, for doing something at the same moment everywhere.
    // False until it is known, or when the relay is too old to send it.
    bool relayTime(int64_t now,int64_t& out) const
    {
        if (clocks.empty()) return false;
        const auto best=std::min_element(clocks.begin(),clocks.end(),
            [](const Clock& a,const Clock& b) { return a.trip<b.trip; });
        out=now+best->ahead;
        return true;
    }

    void subscribe(std::vector<uint64_t> wanted)
    {
        if (wanted.size()>maxTopics) wanted.resize(maxTopics);
        if (wanted==topics) return;
        topics=std::move(wanted);
        nextSubscribe=0;
    }
    template<class T> void publish(BYTE stream,uint64_t topic,const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T> && sizeof(T)<=maxPayload);
        if (current!=State::Online) return;
#pragma pack(push,1)
        struct { Up up; Update<sizeof(T)> update; } packet{{upMagic,version,publishKind,0,cookie},{}};
#pragma pack(pop)
        packet.update.header={topic,++sequence,stream,{}};
        T copy=value;
        if (cipher.crypt(packet.update,copy,true)) send(&packet,sizeof(packet));
    }
    // Sends a packet that only the relay reads.
    template<class T> void tellRelay(BYTE kind,const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
#pragma pack(push,1)
        const struct { Up up; T value; } packet{{upMagic,version,kind,0,cookie},value};
#pragma pack(pop)
        if (current==State::Online) send(&packet,sizeof(packet));
    }
    void tellRelay(BYTE kind,const void* body,size_t size)
    {
        const Up up{upMagic,version,kind,0,cookie};
        std::vector<BYTE> packet(sizeof(up)+size);
        memcpy(packet.data(),&up,sizeof(up));
        memcpy(packet.data()+sizeof(up),body,size);
        if (current==State::Online) send(packet.data(),packet.size());
    }
    // Receives the packets of other kinds from the relay.
    std::function<void(BYTE,const BYTE*,size_t)> onOther;

    // Seals data of any size for the room: nonce, tag, data. The same data always
    // gives the same result, so a nonce is never used for two different ones.
    bool seal(const std::vector<BYTE>& data,std::vector<BYTE>& out) const
    {
        BYTE nonce[12], tag[16], sum[32];
        if (data.empty() || !lan::invite::sha256(data.data(),data.size(),sum)) return false;
        memcpy(nonce,sum,12);
        out.resize(28+data.size());
        if (!cipher.crypt(nonce,tag,data.data(),out.data()+28,ULONG(data.size()),true)) return false;
        memcpy(out.data(),nonce,12);
        memcpy(out.data()+12,tag,16);
        return true;
    }
    bool unseal(const std::vector<BYTE>& data,std::vector<BYTE>& out) const
    {
        BYTE nonce[12], tag[16];
        if (data.size()<=28) return false;
        memcpy(nonce,data.data(),12);
        memcpy(tag,data.data()+12,16);
        out.resize(data.size()-28);
        return cipher.crypt(nonce,tag,data.data()+28,out.data(),ULONG(out.size()),false);
    }
    // Decrypts an update given to poll()'s receiver.
    template<class T> bool open(const std::vector<BYTE>& update,T& value) const
    {
        static_assert(std::is_trivially_copyable_v<T>);
        Update<sizeof(T)> sealed;
        if (update.size()!=sizeof(sealed)) return false;
        memcpy(&sealed,update.data(),sizeof(sealed));
        return cipher.crypt(sealed,value,false);
    }

    // Waits briefly, then hands every update to receive(header, packet).
    template<class Now,class F> void poll(Now clock,int milliseconds,F receive)
    {
        int64_t now=clock();
        if (!usable) { current=State::Unreachable; Sleep(milliseconds); return; }
        if (!opened) reopen(now);
        const bool failed=!link.wait(milliseconds) && link.tcp();
        now=clock();
        std::vector<BYTE> packet;
        int got=0;
        for (int count=0;!failed && count<256 && (got=link.next(packet))>0;++count) accept(packet,now,receive);
        // A relay that answered before gets longer: it may only be a hiccup.
        const int64_t patience=heard>=opened ? silence : tryFor;
        if (failed || got<0 || now-(std::max)(opened,heard)>=patience)
        {
            if (failed || got<0) { if (now-opened<repeat) return; }     // do not hammer a closed port
            if (transport==lan::RelayConfig::automatic && heard<opened) useTcp=!useTcp;
            if (current!=State::Full && now-(std::max)(first,heard)>=2*tryFor) current=State::Unreachable;
            else if (current==State::Online) current=State::Connecting;
            reopen(now);
        }
        if (now>=nextSubscribe) sendSubscription(now);
    }
    void leave()
    {
        const Up up{upMagic,version,leaveKind,0,cookie};
        if (current==State::Online) send(&up,sizeof(up));
        link.finish();
    }

private:
    Code code;
    Transport transport;
    lan::Cipher cipher;
    Link link;
    std::vector<uint64_t> topics;
    uint64_t id{}, cookie{};
    int64_t first{}, opened{}, heard{}, nextSubscribe{};
    struct Clock { int64_t trip,ahead; };
    std::vector<Clock> clocks;      // the latest few; the quickest round trip is the most exact
    int64_t asked{};
    int unanswered{}, unsure{};
    DWORD sequence{};
    State current=State::Connecting;
    bool started{}, usable{}, useTcp{};

    void send(const void* data,size_t size) { link.send(data,size); }
    void reopen(int64_t now)
    {
        opened=now;
        unanswered=0;
        unsure=0;
        if (!first) first=now;
        nextSubscribe=0;
        SOCKADDR_INET address{};
        if (!resolve(code,address)) { link.close(); return; }
        link.open(address,useTcp);
    }
    void sendSubscription(int64_t now)
    {
        nextSubscribe=now+repeat;
        asked=now;
        if (unanswered++) unsure=2;     // the next replies may answer either request
        const Subscribe head{{upMagic,version,subscribeKind,0,cookie},keys.room,keys.token,id};
        std::vector<BYTE> packet(sizeof(head)+topics.size()*8);
        memcpy(packet.data(),&head,sizeof(head));
        if (!topics.empty()) memcpy(packet.data()+sizeof(head),topics.data(),topics.size()*8);
        send(packet.data(),packet.size());
    }
    template<class F> void accept(std::vector<BYTE>& packet,int64_t now,F& receive)
    {
        Down down;
        if (packet.size()<sizeof(down)) return;
        memcpy(&down,packet.data(),sizeof(down));
        if (down.magic!=downMagic || down.version!=version) return;
        heard=now;
        if (down.kind==challengeKind && packet.size()==sizeof(down)+8)
        {
            uint64_t next;
            memcpy(&next,packet.data()+sizeof(down),8);
            unanswered=0;
            if (next!=cookie) { cookie=next; nextSubscribe=0; }
        }
        else if (down.kind==welcomeKind)
        {
            current=State::Online;
            if (unsure) --unsure;
            else if (unanswered && packet.size()==sizeof(down)+8)
            {
                int64_t theirs;
                memcpy(&theirs,packet.data()+sizeof(down),8);
                const int64_t trip=now-asked;
                clocks.push_back({trip,theirs+trip/2-now});
                if (clocks.size()>8) clocks.erase(clocks.begin());
            }
            unanswered=0;
        }
        else if (down.kind==fullKind) current=State::Full;
        else if (down.kind==updateKind && packet.size()>sizeof(down)+sizeof(UpdateHeader))
        {
            packet.erase(packet.begin(),packet.begin()+sizeof(down));
            UpdateHeader header;
            memcpy(&header,packet.data(),sizeof(header));
            receive(header,packet);
        }
        else if (onOther) onOther(down.kind,packet.data()+sizeof(down),packet.size()-sizeof(down));
    }
};
}
