// End-to-end check of relay mode against a running relay.py.
// Run through relay_e2e.py, which starts the relay and passes its port.
#include "core/network/Invite.h"
#include "LanTests.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ghost;
using namespace ghost::lan;

static RelayId hash16(const char* label,const RelayId& token)
{
    BYTE input[64]{}, out[32]{};
    const size_t n=strlen(label);
    memcpy(input,label,n);
    memcpy(input+n,token.data(),token.size());
    BCRYPT_ALG_HANDLE alg{};
    ULONG done{};
    const bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptHash(alg,nullptr,0,input,ULONG(n+token.size()),out,sizeof(out))>=0;
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    assert(ok);
    (void)done;
    RelayId id{};
    memcpy(id.data(),out,id.size());
    return id;
}

static RelayId randomId()
{
    RelayId id{};
    assert(BCryptGenRandom(nullptr,id.data(),ULONG(id.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0);
    return id;
}

static std::wstring hex(const BYTE* p,size_t n)
{
    static const wchar_t digits[]=L"0123456789abcdef";
    std::wstring s;
    for (size_t i=0;i<n;++i) { s+=digits[p[i]>>4]; s+=digits[p[i]&15]; }
    return s;
}

// Race a host and two guests loaded from room.py INIs through the relay.
static void roomFiles(char** paths)
{
    Session peers[3];
    for (int i=0;i<3;++i)
    {
        wchar_t path[MAX_PATH]{};
        MultiByteToWideChar(CP_UTF8,0,paths[i],-1,path,MAX_PATH);
        Config cfg{};
        assert(load(path,cfg) && cfg.relay.enabled && cfg.slot==i);
        assert(cfg.relay.address.si_family==(i==2 ? AF_INET : AF_INET6));
        assert(peers[i].open(cfg));
        SecureZeroMemory(&cfg,sizeof(cfg));
    }
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    for (DWORD now=100;now<=1500;now+=50)
    {
        for (int i=0;i<3;++i) peers[i].poll(now);
        for (int i=1;i<3;++i) peers[i].sendState(now,s);
        Sleep(10);
        peers[0].poll(now);
        peers[0].sendState(now,s);
        Sleep(10);
    }
    for (int i=1;i<3;++i) peers[i].poll(1500);
    assert(peers[0].tracks[1].active(1500) && peers[0].tracks[2].active(1500));
    assert(peers[1].tracks[0].active(1500) && peers[2].tracks[1].active(1500));
    assert(peers[0].latency(1,1500)>0 && peers[0].latency(2,1500)>0);
    assert(peers[1].latency(1,1500)>0 && peers[2].latency(1,1500)>0);
    assert(!peers[0].latency(0,1500) && !peers[0].latency(1,7000));
    for (auto& p:peers) p.close();
    assert(!peers[1].latency(1,1500));
    puts("room.py relay INIs: IPv6 host and guest plus an IPv4 guest connected");
}

// A fresh room-code pair through the relay, seated, then the shared-save
// download exactly as the in-game menu drives it on LAN.
static void sharedSave(int port,bool tcp)
{
    invite::Settings settings;
    settings.relay=L"localhost:"+std::to_wstring(port);
    invite::Room room;
    const char* error="";
    assert(invite::create(settings,room,error));
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH,dir);
    const std::wstring file=std::wstring(dir)+L"GhostRunSaveRoom.ini";
    Session host, guest;
    Config h{}, g{};
    assert(invite::writeFile(file.c_str(),room.hostConfig) && load(file.c_str(),h));
    invite::Invite v{};
    assert(invite::unpack(room.code,v) && invite::writeFile(file.c_str(),invite::guestConfig(v)) && load(file.c_str(),g));
    DeleteFileW(file.c_str());
    if (tcp) h.relay.transport=g.relay.transport=RelayConfig::tcpOnly;
    assert(host.open(h) && guest.open(g));
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    for (DWORD t=100;t<=3000 && !(guest.slot==1 && guest.tracks[0].active(t) && host.tracks[1].active(t));t+=50)
    {
        host.poll(t); host.sendState(t,s);
        guest.poll(t); guest.sendState(t,s);
        Sleep(10);
    }
    assert(guest.slot==1 && host.overTcp()==tcp && guest.overTcp()==tcp);
    testSnapshot(host,guest);
    host.close();
    guest.close();
    printf("Shared save download through the relay over %s passed\n",tcp ? "TCP" : "UDP");
}

// Against a relay that serves TCP only: room code players start on UDP,
// hear nothing, and switch to TCP after three seconds. One player forces
// TCP from the start with RelayTransport=tcp.
static void tcpFallback(int port)
{
    invite::Settings settings;
    settings.relay=L"localhost:"+std::to_wstring(port);
    invite::Room room;
    const char* error="";
    assert(invite::create(settings,room,error));
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH,dir);
    const std::wstring hostIni=std::wstring(dir)+L"GhostRunTcpHost.ini",
        guestIni=std::wstring(dir)+L"GhostRunTcpGuest.ini";
    assert(invite::writeFile(hostIni.c_str(),room.hostConfig));
    Config h{};
    assert(load(hostIni.c_str(),h) && h.relay.transport==RelayConfig::automatic);
    Session peers[3];
    assert(peers[0].open(h));
    invite::Invite v{};
    assert(invite::unpack(room.code,v));
    for (int i=1;i<=2;++i)
    {
        assert(invite::writeFile(guestIni.c_str(),invite::guestConfig(v)+(i==2 ? "RelayTransport=tcp\r\n" : "")));
        Config g{};
        assert(load(guestIni.c_str(),g));
        assert(g.relay.transport==(i==2 ? RelayConfig::tcpOnly : RelayConfig::automatic));
        assert(peers[i].open(g));
    }
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    const char* chosen[]={"Host","Udp","Tcp"};
    bool tcpEarly=false;
    for (DWORD t=100;t<=8000;t+=50)
    {
        for (int i=0;i<3;++i)
        {
            peers[i].poll(t);
            s.name={};
            strcpy_s(s.name.data(),s.name.size(),chosen[i]);
            peers[i].sendState(t,s);
        }
        if (t==2500) tcpEarly=peers[0].overTcp() || peers[1].overTcp();
        Sleep(5);
    }
    assert(!tcpEarly);                 // auto waits for UDP first
    for (int i=0;i<3;++i) assert(peers[i].overTcp() && !peers[i].relayQuiet(8000));
    for (int i=1;i<=2;++i)
    {
        const int seat=peers[i].slot;
        assert(!peers[i].joining() && peers[i].tracks[0].active(8000) && peers[0].tracks[seat].active(8000));
        assert(!strcmp(peers[0].tracks[seat].current.name.data(),chosen[i]));
    }
    // A guest also sees the other guest through the host, over TCP.
    assert(peers[1].tracks[peers[2].slot].active(8000));
    for (auto& p:peers) p.close();
    DeleteFileW(hostIni.c_str());
    DeleteFileW(guestIni.c_str());
    puts("TCP fallback: auto switch after UDP silence, forced TCP, seats and relaying passed");
    sharedSave(port,true);
}

static void browseLobby(int port,bool tcp)
{
    invite::Settings settings;
    settings.relay=L"localhost:"+std::to_wstring(port);
    settings.transport=tcp ? RelayConfig::tcpOnly : RelayConfig::automatic;
    const std::string password=tcp ? "" : "a test password";
    directory::Entry entry{};
    strcpy_s(entry.listing.header.name,"ALL MISSIONS RUN");
    Config h{},g{};
    assert(!directory::configure(h,settings,protocol,entry,password,true));
    Session host,guest;
    assert(host.open(h) && host.advertise(entry.listing));
    for (DWORD t=100;t<600;t+=50) { host.poll(t); Sleep(10); }
    auto browse=[&]() {
        Session search;
        std::vector<directory::Entry> results;
        assert(search.browse(h.relay,results));
        return results;
    };
    auto list=browse();
    assert(list.size()==1 && list[0].listing.players==1 && list[0].listing.header.locked==!password.empty());
    assert(!strcmp(list[0].listing.header.name,"ALL MISSIONS RUN"));
    if (!password.empty())
    {
        assert(directory::configure(g,settings,protocol,list[0],"wrong",false));
        assert(g.keys[0]==Secret{});
        assert(directory::configure(g,settings,protocol,list[0],"",false));
        auto altered=list[0];
        altered.listing.header.name[0]='X';
        assert(directory::configure(g,settings,protocol,altered,password,false));
    }
    assert(!directory::configure(g,settings,protocol,list[0],password,false));
    assert(g.keys[0]==h.keys[0] && guest.open(g));
    State state{};
    state.actor.right.x=state.actor.forward.y=state.actor.up.z=1;
    for (DWORD t=600;t<=2400;t+=50)
    {
        host.poll(t); host.sendState(t,state);
        guest.poll(t); guest.sendState(t,state);
        Sleep(10);
    }
    assert(guest.slot==1 && host.tracks[1].active(2400));
    list=browse();
    assert(list.size()==1 && list[0].listing.players==2);
    guest.close();
    host.close();
    Sleep(50);
    assert(browse().empty());
    printf("Lobby browser over %s: name, access, seats, count and withdrawal passed\n",tcp ? "TCP" : "UDP");
}

int main(int argc,char** argv)
{
    if (argc==5) { (void)atoi(argv[1]); roomFiles(argv+2); return 0; }
    if (argc==3 && !strcmp(argv[2],"tcp")) { tcpFallback(atoi(argv[1])); return 0; }
    if (argc<2) { puts("usage: RelayTests <relay port> [host.ini guest1.ini guest2.ini]"); return 2; }
    const int port=atoi(argv[1]);
    Config base{};
    base.host.s_addr=htonl(INADDR_LOOPBACK);
    base.port=port;
    base.relay.enabled=true;
    const RelayId hostToken=randomId();
    base.relay.room=hash16("ghostrun room",hostToken);
    RelayId guestTokens[capacity]{};
    for (int i=1;i<=3;++i)
    {
        guestTokens[i]=randomId();
        assert(BCryptGenRandom(nullptr,base.keys[i].data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0);
    }

    // INI parsing for relay mode, host and guest.
    {
        wchar_t ini[MAX_PATH]{};
        GetTempPathW(MAX_PATH,ini);
        wcscat_s(ini,L"GhostRunRelay.ini");
        std::wstring text=L"[LAN]\nSlot=0\nRelay=127.0.0.1:"+std::to_wstring(port)+
            L"\nRelayRoom="+hex(base.relay.room.data(),16)+L"\nRelayToken="+hex(hostToken.data(),16)+
            L"\nRelayGuest2="+hex(hash16("ghostrun slot",guestTokens[2]).data(),16)+
            L"\nKey2="+hex(base.keys[2].data(),32)+L"\n";
        FILE* f{};
        assert(!_wfopen_s(&f,ini,L"w,ccs=UTF-16LE"));
        fputws(text.c_str(),f);
        fclose(f);
        Config parsed{};
        assert(load(ini,parsed) && parsed.relay.enabled && parsed.slot==0 && parsed.port==port);
        assert(parsed.relay.room==base.relay.room && parsed.relay.token==hostToken);
        assert(parsed.relay.guests[2]==hash16("ghostrun slot",guestTokens[2]) && parsed.relay.guests[1]==RelayId{});
        // A public relay address is fine; a bad room is not.
        WritePrivateProfileStringW(L"LAN",L"Relay",L"203.0.113.5:29571",ini);
        assert(load(ini,parsed) && parsed.relay.enabled);
        WritePrivateProfileStringW(L"LAN",L"Relay",L"[2001:db8::7]:29571",ini);
        assert(load(ini,parsed) && parsed.relay.address.si_family==AF_INET6 &&
            ntohs(parsed.relay.address.Ipv6.sin6_port)==29571 &&
            parsed.relay.address.Ipv6.sin6_addr.u.Byte[15]==7);
        for (const wchar_t* bad:{L"2001:db8::7:29571",L"[2001:db8::7]",L"[2001:db8::7]:80",
                                 L"[nothex]:29571",L"203.0.113.5:29x71",L"[]:29571"})
        {
            WritePrivateProfileStringW(L"LAN",L"Relay",bad,ini);
            assert(!load(ini,parsed));
        }
        WritePrivateProfileStringW(L"LAN",L"Relay",L"203.0.113.5:29571",ini);
        WritePrivateProfileStringW(L"LAN",L"RelayRoom",L"xyz",ini);
        assert(!load(ini,parsed));
        DeleteFileW(ini);
    }

    Config hostCfg=base;
    hostCfg.slot=0;
    hostCfg.relay.token=hostToken;
    for (int i=1;i<=2;++i) hostCfg.relay.guests[i]=hash16("ghostrun slot",guestTokens[i]);
    Session host, guests[3], intruder;
    assert(host.open(hostCfg));
    for (int i=1;i<=2;++i)
    {
        Config g=base;
        g.slot=i;
        g.relay.token=guestTokens[i];
        for (int k=1;k<capacity;++k) if (k!=i) g.keys[k]={};
        assert(guests[i].open(g));
    }
    // Slot 3 has a valid game key but was never invited to the relay room.
    Config uninvited=base;
    uninvited.slot=3;
    uninvited.relay.token=guestTokens[3];
    assert(intruder.open(uninvited));

    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    for (DWORD now=100;now<=1500;now+=50)
    {
        host.poll(now);
        for (int i=1;i<=2;++i)
        {
            s.actor.position.x=float(i);
            guests[i].sendState(now,s);
        }
        intruder.sendState(now,s);
        Sleep(10);
        host.poll(now);
        s.actor.position.x=0;
        host.sendState(now,s);
        Sleep(10);
        for (int i=1;i<=2;++i) guests[i].poll(now);
    }
    const DWORD now=1500;
    assert(host.tracks[1].active(now) && host.tracks[2].active(now));
    assert(host.tracks[1].current.actor.position.x==1 && host.tracks[2].current.actor.position.x==2);
    assert(!host.tracks[3].active(now));
    // Guests hear the host and each other through the host's relay of states.
    assert(guests[1].tracks[0].active(now) && guests[1].tracks[2].active(now));
    assert(guests[2].tracks[0].active(now) && guests[2].tracks[1].active(now));
    assert(guests[1].tracks[2].current.actor.position.x==2);
    host.close();
    for (auto& g:guests) g.close();
    intruder.close();
    puts("Relay room: host, two guests and an uninvited slot passed");

    // Shift+F8 flow against the relay by DNS name, as with a real domain:
    // one room code, three players seated by the relay, a stranger refused.
    invite::Settings settings;
    settings.relay=L"localhost:"+std::to_wstring(port);
    invite::Room room, other;
    const char* error="";
    assert(invite::create(settings,room,error) && invite::create(settings,other,error));
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH,dir);
    const std::wstring hostIni=std::wstring(dir)+L"GhostRunRelayHost.ini",
        guestIni=std::wstring(dir)+L"GhostRunRelayGuest.ini";
    assert(invite::writeFile(hostIni.c_str(),room.hostConfig));
    Config h{};
    assert(load(hostIni.c_str(),h) && h.relay.enabled && h.slot==0);
    Session coded[5];
    assert(coded[0].open(h));
    for (int i=1;i<=4;++i)
    {
        invite::Invite v{};
        assert(invite::unpack(i<4 ? room.code : other.code,v) && v.relay && v.address=="localhost");
        assert(invite::writeFile(guestIni.c_str(),invite::guestConfig(v)));
        Config g{};
        assert(load(guestIni.c_str(),g) && g.join);
        assert(coded[i].open(g) && coded[i].joining());
    }
    const char* chosen[]={"Jeff","Jeff","Kacper","Sam","Eve"};
    for (DWORD t=100;t<=4500;t+=50)
    {
        for (int i=0;i<5;++i)
        {
            coded[i].poll(t);
            s.name={};
            strcpy_s(s.name.data(),s.name.size(),chosen[i]);
            coded[i].sendState(t,s);
        }
        Sleep(10);
    }
    bool taken[capacity]{};
    for (int i=1;i<=3;++i)
    {
        const int seat=coded[i].slot;
        assert(!coded[i].joining() && seat>=1 && seat<capacity && !taken[seat]);
        taken[seat]=true;
        assert(coded[0].tracks[seat].active(4500) && coded[i].tracks[0].active(4500));
        assert(!strcmp(coded[0].tracks[seat].current.name.data(),chosen[i]));
    }
    assert(coded[4].joining());
    // Acknowledged UDP never falls back to TCP.
    for (int i=0;i<=3;++i) assert(!coded[i].overTcp() && !coded[i].relayQuiet(4500));
    // Seen by Kacper: both Jeffs, the second numbered.
    RunnerNames shown{};
    for (int i=0;i<capacity;++i)
        if (coded[2].tracks[i].active(4500)) shown[i]=coded[2].tracks[i].current.name;
    cleanName("Kacper",6,shown[coded[2].slot]);
    uniqueNames(shown);
    assert(!strcmp(shown[0].data(),"Jeff") && !strcmp(shown[coded[1].slot].data(),"Jeff(2)"));
    for (auto& c:coded) c.close();
    sharedSave(port,false);
    browseLobby(port,false);
    browseLobby(port,true);
    DeleteFileW(hostIni.c_str());
    DeleteFileW(guestIni.c_str());
    puts("Room code through the relay by DNS name: 3 seated, stranger refused, Jeff(2) passed");
    return 0;
}
