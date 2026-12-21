#pragma once
#include "core/network/Invite.h"
#include "Radar.h"
#include <cassert>
#include <cstdio>

inline void testNames()
{
    using namespace ghost;
    RunnerName n{};
    assert(cleanName("Jeff",4,n) && !strcmp(n.data(),"Jeff"));
    assert(!cleanName("",0,n) && !cleanName(" Jeff",5,n) && !cleanName("Jeff ",5,n));
    assert(!cleanName("Jeff(2)",7,n) && !cleanName("ThirteenChars",13,n) && !cleanName("Tab\there",8,n));
    assert(cleanName(L"Kacper",6,n) && !strcmp(n.data(),"Kacper"));
    RunnerNames names{};
    for (auto [slot,text]:{std::pair{0,"Jeff"},{1,"jeff"},{3,"Sam"},{4,"JEFF"},{5,"Sam"},{6,"WWWWWWWWWWWW"},{7,"wwwwwwwwwwww"}})
        cleanName(text,strlen(text),names[slot]);
    uniqueNames(names);
    assert(!strcmp(names[0].data(),"Jeff") && !strcmp(names[1].data(),"jeff(2)"));
    assert(!names[2][0] && !strcmp(names[3].data(),"Sam") && !strcmp(names[4].data(),"JEFF(3)"));
    assert(!strcmp(names[5].data(),"Sam(2)") && !strcmp(names[7].data(),"wwwwwwwwwwww(2)"));
    char label[16]{};
    runnerLabel(names,7,label);
    assert(!strcmp(label,"wwwwwwwwwwww(2)"));
    runnerLabel(names,2,label);
    assert(!strcmp(label,"P3"));

    lan::State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    assert(lan::valid(s));
    strcpy_s(s.name.data(),s.name.size(),"Jeff");
    assert(lan::valid(s));
    s.name[6]='x';                       // text after the terminator
    assert(!lan::valid(s));
    s.name={};
    memcpy(s.name.data(),"ThirteenChars",13);
    assert(!lan::valid(s));
    s.name={};
    memcpy(s.name.data(),"Bad\x01",4);
    assert(!lan::valid(s));
    s.name.fill('A');                    // no terminator at all
    assert(!lan::valid(s));
    puts("Player names, duplicates and wire validation passed");
}

inline void testInviteCodes()
{
    using namespace ghost::lan;
    invite::Invite v{};
    v.relay=true;
    v.port=29571;
    v.address="relay.example.com";
    assert(invite::random(v.secret.data(),32) && invite::random(v.room.data(),16) && invite::random(v.token.data(),16));
    const auto code=invite::pack(v);
    assert(code.rfind("GR2-",0)==0 && code.size()<170);
    invite::Invite back{};
    assert(invite::unpack(code,back) && back.relay && back.port==29571 &&
        back.address==v.address && back.secret==v.secret && back.room==v.room && back.token==v.token);
    // Labels and surrounding whitespace from a chat message are fine.
    assert(invite::unpack("Room code: "+code+"\r\n",back));
    // Any changed character fails the check value or the decoding.
    for (size_t i=4;i<code.size();i+=7)
    {
        auto bad=code;
        bad[i]=bad[i]=='A' ? 'B' : 'A';
        assert(!invite::unpack(bad,back));
    }
    assert(!invite::unpack(code.substr(0,code.size()-1),back));
    assert(!invite::unpack(code+"\r\n"+code,back));
    assert(!invite::unpack("https://x/"+code,back));
    assert(!invite::unpack("",back) && !invite::unpack("GR2-",back) && !invite::unpack("GR1-AAAA",back));
    const auto ini=invite::guestConfig(v);
    assert(ini.find("Relay=relay.example.com:29571\r\n")!=std::string::npos &&
        ini.find("Join=1\r\n")!=std::string::npos && ini.find("RoomKey=")!=std::string::npos &&
        ini.find("Slot=")==std::string::npos);
    v.address="[2001:db8::1]";
    assert(invite::unpack(invite::pack(v),back) && back.address=="[2001:db8::1]");
    assert(invite::guestConfig(back).find("Relay=[2001:db8::1]:29571")!=std::string::npos);
    v.relay=false;
    v.address="192.168.1.25";
    v.port=29570;
    assert(invite::unpack(invite::pack(v),back) && !back.relay && back.room==RelayId{});
    assert(invite::guestConfig(back).find("Host=192.168.1.25\r\nPort=29570")!=std::string::npos);
    std::string host;
    int port{};
    assert(invite::splitRelay("relay.example.com:29571",host,port) && host=="relay.example.com");
    assert(invite::splitRelay("[2001:db8::1]:29571",host,port) && host=="[2001:db8::1]");
    for (const char* bad:{"relay.example.com","relay.example.com:80","bad_name:29571","[nothex]:29571",
                          "2001:db8::1:29571","-x.com:29571"})
        assert(!invite::splitRelay(bad,host,port));
    puts("Room codes, tampering and relay addresses passed");
}

// Exchange states until every listed session has a seat and sees the host.
template<size_t N>
inline void pump(ghost::lan::Session (&peers)[N],DWORD from,DWORD to,const char* const (&names)[N])
{
    using namespace ghost::lan;
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    for (DWORD now=from;now<=to;now+=50)
    {
        for (size_t i=0;i<N;++i)
        {
            if (!peers[i].online()) continue;
            peers[i].poll(now);
            s.name={};
            strcpy_s(s.name.data(),s.name.size(),names[i]);
            peers[i].sendState(now,s);
        }
        Sleep(5);
    }
}

// Shift+F8 as host, then three players import the same room code and join.
inline void testInviteRoom()
{
    using namespace ghost;
    using namespace ghost::lan;
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH,dir);
    wcscat_s(dir,L"GhostRunInvite\\");
    CreateDirectoryW(dir,nullptr);
    auto path=[&](const wchar_t* name) { return std::wstring(dir)+name; };
    invite::Settings settings;
    settings.address=L"127.0.0.1";
    settings.port=int(40000+GetCurrentProcessId()%9000);
    invite::Room room, other;
    const char* error="";
    assert(invite::create(settings,room,error) && invite::create(settings,other,error));
    assert(room.code!=other.code);
    settings.address=L"8.8.8.8";
    invite::Room publicRoom;
    assert(!invite::create(settings,publicRoom,error) && strstr(error,"Address"));
    settings.relay=L"relay.example.com";
    assert(!invite::create(settings,publicRoom,error) && strstr(error,"Relay"));
    assert(room.hostConfig.find("RoomKey=")!=std::string::npos && room.hostConfig.find("Key1=")==std::string::npos);

    Session peers[5];
    Config cfg{};
    assert(invite::writeFile(path(L"host.ini").c_str(),room.hostConfig));
    assert(load(path(L"host.ini").c_str(),cfg) && cfg.slot==0 && !cfg.join && cfg.keys[0]!=Secret{});
    assert(peers[0].open(cfg));
    // Three friends with this room's code, one with another room's code.
    for (int i=1;i<=4;++i)
    {
        invite::Invite v{};
        assert(invite::unpack(i<4 ? room.code : other.code,v));
        const auto file=path(L"guest.ini");
        assert(invite::writeFile(file.c_str(),invite::guestConfig(v)));
        Config g{};
        assert(load(file.c_str(),g) && g.join && g.slot==capacity);
        if (i<4) assert(g.keys[1]==cfg.keys[1] && g.keys[0]==cfg.keys[0]);
        assert(peers[i].open(g) && peers[i].online() && peers[i].joining());
        DeleteFileW(file.c_str());
    }
    assert(!peers[1].due(100));          // nothing is sent before a seat
    const char* const chosen[]={"Jeff","jeff","Sam","Alex","Mallory"};
    pump(peers,100,900,chosen);
    bool taken[capacity]{};
    for (int i=1;i<=3;++i)
    {
        const int seat=peers[i].slot;
        assert(!peers[i].joining() && seat>=1 && seat<capacity && !taken[seat]);
        taken[seat]=true;
        assert(peers[i].tracks[0].active(900));
        assert(peers[0].tracks[seat].active(900));
    }
    assert(peers[4].joining());          // wrong room: never seated
    // Names as everyone sees them: chosen names with numbered duplicates.
    RunnerNames shown{};
    shown[0]=peers[3].tracks[0].current.name;
    shown[peers[3].slot]=RunnerName{};
    cleanName("Sam",3,shown[peers[3].slot]);
    shown[peers[1].slot]=peers[3].tracks[peers[1].slot].current.name;
    uniqueNames(shown);
    assert(!strcmp(shown[0].data(),"Jeff") && !strcmp(shown[peers[1].slot].data(),"jeff(2)"));
    // A player who leaves and joins again gets a seat again.
    const int before=peers[2].slot;
    peers[2].close();
    Config g{};
    invite::Invite v{};
    assert(invite::unpack(room.code,v) && invite::writeFile(path(L"guest.ini").c_str(),invite::guestConfig(v)));
    assert(load(path(L"guest.ini").c_str(),g) && peers[2].open(g));
    DeleteFileW(path(L"guest.ini").c_str());
    pump(peers,7000,7600,chosen);
    assert(!peers[2].joining() && peers[2].slot>=1 && peers[2].tracks[0].active(7600));
    (void)before;
    for (auto& p:peers) p.close();
    DeleteFileW(path(L"host.ini").c_str());
    RemoveDirectoryW(dir);
    puts("Room code: host plus three joiners seated, wrong code refused, rejoin passed");
}

inline void testRadarMarkers()
{
    using namespace ghost;
    radar::Markers m;
    Sample north{}, east{};
    north.position={100,200,10};
    north.forward={0,1,0};
    east.forward={1,0,0};
    m.add(north,0);
    m.add(east,3);
    assert(m.count==2 && m.items[0].x==100 && m.items[0].y==200);
    assert(std::fabs(m.items[0].heading)<1e-6f);                       // facing +Y
    assert(std::fabs(m.items[1].heading+1.5707963f)<1e-5f);            // facing +X turns right
    assert(m.items[0].color==radar::colors[0] && m.items[1].color==radar::colors[3]);
    m.add(north,8);                                                      // no slot 8
    assert(m.count==2);
    for (int i=0;i<10;++i) m.add(north,1);
    assert(m.count==radar::capacity);
    for (int i=0;i<radar::capacity;++i)
        for (int k=i+1;k<radar::capacity;++k) assert(radar::colors[i]!=radar::colors[k]);
    // Stale markers are never drawn (no game calls happen in this case).
    radar::Markers none;
    radar::draw(none,1000);
    m.updated=0;
    radar::draw(m,1000);
    puts("Radar markers: headings, slot colours and limits passed");
}
