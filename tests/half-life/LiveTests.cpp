#undef NDEBUG
#include "Live.h"
#include "Library.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>

// LiveTests.exe                          checks that need no relay
// LiveTests.exe <port> [udp|tcp|fallback] eight simulated runners against relay.py
// LiveTests.exe bot <code> <run.ghl> <name> <seconds>
//                                        joins a room and replays a recorded run, on repeat
using namespace ghost;
using namespace ghost::hl;
using State=topics::Client::State;

static topics::Code newCode(const std::string& relay)
{
    topics::Code code;
    assert(topics::parseRelay(relay,code) && lan::invite::random(code.secret.data(),32));
    return code;
}

static void testCode()
{
    for (const char* relay:{"relay.example.com:29571","203.0.113.5:29571","[2001:db8::1]:4000"})
    {
        const auto code=newCode(relay);
        const auto text=topics::pack(code);
        topics::Code copy;
        assert(topics::unpack("join me: "+text+"\r\n",copy) && copy.address==code.address && copy.port==code.port &&
            copy.secret==code.secret);
        std::string bad=text;
        bad[20]=bad[20]=='A' ? 'B' : 'A';
        assert(!topics::unpack(bad,copy) && !topics::unpack(text.substr(0,text.size()-3),copy) &&
            !topics::unpack(text+" "+text,copy) && !topics::unpack("GRT1-",copy) && !topics::unpack("",copy));
        const topics::Keys a(code.secret), b(newCode(relay).secret);
        assert(a.topic("x")!=a.topic("y") && a.topic("x")!=b.topic("x") && a.room!=b.room && a.token!=b.token);
    }
}

static void testTrack()
{
    Track track;
    Pose p;
    uint32_t epoch{};
    assert(!track.at(0,p,epoch));
    for (int i=0;i<=10;++i) track.add(5000+i*50+(i%3)*15,i*50,1,{{float(i*50),0,0},0,3});    // uneven arrival
    assert(track.at(5325,p,epoch) && std::abs(p.place.x-225)<3 && epoch==1);
    track.add(5600,540,2,{{9000,0,0},0,3});                     // loaded a save
    assert(track.at(5630,p,epoch) && p.place.x==500 && epoch==1);           // no glide across it
    assert(track.at(5700,p,epoch) && p.place.x==9000 && epoch==2);
    track.add(5700,530,2,{{1,0,0},0,3});                        // late
    track.add(5700,700,1,{{1,0,0},0,3});                        // from before the load
    assert(track.at(9000,p,epoch) && p.place.x==9000);
    track.add(9600,4540,2,{{9500,0,0},0,3});                    // silent for 4 seconds
    assert(track.at(8000,p,epoch) && p.place.x==9000);
}

// A player whose game draws 100 frames a second on its own thread.
struct Sim
{
    RunnerName name{};
    Room room;
    Local local;
    float speed{};
    bool frozen{};
    int64_t last{};
    Sim(const topics::Code& code,const char* called,topics::Transport transport,const char* map)
        : name(named(called)), room(code,name,transport)
    {
        local.map=map;
        local.epoch=1;
        local.run=1;
        local.doing=Doing::Running;
    }
    static RunnerName named(const char* text) { RunnerName n; assert(cleanName(text,strlen(text),n)); return n; }
    void go(const char* map,float x) { local.map=map; local.pose.place.x=x; ++local.epoch; local.arrived=local.time; }
    void frame()
    {
        const int64_t now=Room::clock(), passed=last ? now-last : 0;
        last=now;
        if (frozen) return;
        local.pose.place.x+=speed*float(passed)/1000;
        local.time+=DWORD(passed);
        room.update(local);
    }
    const Runner* find(const char* who,std::vector<Runner>& all) const
    {
        all=room.runners();
        for (const auto& r:all) if (r.name==who) return &r;
        return nullptr;
    }
};
struct World
{
    std::vector<std::unique_ptr<Sim>> sims;
    void run(double seconds)
    {
        const auto end=Room::clock()+int64_t(seconds*1000);
        while (Room::clock()<end) { for (auto& s:sims) if (s) s->frame(); Sleep(10); }
    }
    bool until(double seconds,const std::function<bool()>& done)
    {
        const auto end=Room::clock()+int64_t(seconds*1000);
        while (!done()) { if (Room::clock()>=end) return false; run(.02); }
        return true;
    }
};

static void testRoom(const std::string& relay,topics::Transport transport,bool overTcp,bool restart)
{
    const auto code=newCode(relay);
    World w;
    const char* names[]={"Ann","Bob","Cat","Dan","Eve","Fay","Gus","Hal"};
    for (int i=0;i<8;++i)
    {
        w.sims.push_back(std::make_unique<Sim>(code,names[i],transport,i<6 ? "c1a0" : "c2a5"));
        w.sims[i]->local.pose.place={float(i*100),float(i),0};
    }
    auto sees=[&](int a,int b) {
        std::vector<Runner> all;
        const Runner* r=w.sims[a]->find(names[b],all);
        return r && r->visible;
    };
    auto runner=[&](int a,int b) {
        std::vector<Runner> all;
        const Runner* r=w.sims[a]->find(names[b],all);
        return r ? *r : Runner{};
    };
    // Everyone lists everyone, but ghosts appear only on their own map.
    assert(w.until(12,[&] {
        for (int a=0;a<8;++a) for (int b=0;b<8;++b)
            if (a!=b && (runner(a,b).name.empty() || sees(a,b)!=((a<6)==(b<6)))) return false;
        return true;
    }));
    for (auto& s:w.sims) assert(s->room.state()==State::Online && s->room.tcp()==overTcp);
    assert(runner(0,7).map=="c2a5" && runner(0,7).doing==Doing::Running);

    // The ghost follows a runner closely, about 100 ms behind.
    w.sims[1]->speed=300;
    w.run(1);
    float worst=0;
    for (int i=0;i<40;++i)
    {
        w.run(.025);
        worst=(std::max)(worst,std::abs(w.sims[1]->local.pose.place.x-runner(0,1).pose.place.x));
    }
    assert(sees(0,1) && worst>5 && worst<90);
    assert(std::abs(int(runner(0,1).time)-int(w.sims[1]->local.time))<150);
    w.sims[1]->speed=0;

    // A quickload jumps, and never shows a position in between.
    w.sims[1]->go("c1a0",9000);
    bool jumped=false;
    for (int i=0;i<60 && !jumped;++i)
    {
        w.run(.01);
        const auto r=runner(0,1);
        assert(!r.visible || r.pose.place.x<2000 || r.pose.place.x==9000);
        jumped=r.visible && r.pose.place.x==9000;
    }
    assert(jumped);

    // Level change: gone from here, present there, with an arrival time.
    w.sims[1]->go("c2a5",-50);
    const auto changed=Room::clock();
    assert(w.until(2,[&] { return !sees(0,1) && sees(7,1); }));
    const auto took=Room::clock()-changed;
    assert(runner(7,1).pose.place.x==-50 && runner(0,1).arrivals.size()==2 &&
        runner(0,1).arrivals.at("c2a5")==w.sims[1]->local.arrived);

    // A frozen game is shown as loading, stays in place, and disturbs nobody.
    w.sims[0]->frozen=true;
    w.sims[2]->speed=100;
    w.run(6);
    assert(runner(3,0).doing==Doing::Loading && sees(3,0) && !runner(3,0).lost && sees(3,2) &&
        std::abs(runner(3,2).pose.place.x-w.sims[2]->local.pose.place.x)<30);
    // Someone arriving on that map sees the frozen runner at once.
    w.sims[7]->go("c1a0",0);
    assert(w.until(.6,[&] { return sees(7,0); }));
    w.sims[0]->frozen=false;
    assert(w.until(1,[&] { return runner(3,0).doing==Doing::Running; }));

    // A new run forgets the old arrivals.
    ++w.sims[2]->local.run;
    w.sims[2]->go("c1a0",0);
    w.sims[2]->local.time=w.sims[2]->local.arrived=0;
    assert(w.until(1,[&] { const auto r=runner(3,2); return r.arrivals.size()==1 && !r.arrivals.at("c1a0"); }));

    // The ninth is told the room is full, and gets the place of one who leaves.
    w.sims.push_back(std::make_unique<Sim>(code,"Ivy",transport,"c1a0"));
    assert(w.until(8,[&] { return w.sims[8]->room.state()==State::Full; }));
    w.sims[6].reset();
    assert(w.until(8,[&] { std::vector<Runner> all; return w.sims[0]->find("Ivy",all) && !w.sims[0]->find("Gus",all); }));

    // Another code is another room.
    Sim other(newCode(relay),"Zed",transport,"c1a0");
    for (int i=0;i<100;++i) { other.frame(); w.run(.01); }
    assert(other.room.runners().empty() && runner(0,7).name=="Hal");

    if (restart)
    {
        std::cout << "RESTART" << std::endl;                    // the script restarts the relay now
        std::string line;
        std::getline(std::cin,line);
        w.sims[7]->go("c1a0",777);
        assert(w.until(20,[&] { return sees(0,7) && runner(0,7).pose.place.x==777 && sees(7,0); }));
    }
    printf("Eight runners over %s passed: ghost within %.0f units at 300 units/s, level change shown after %lld ms\n",
        !overTcp ? "UDP" : transport==lan::RelayConfig::tcpOnly ? "TCP" : "TCP after UDP failed",worst,took);
}

static int bot(int count,char** values)
{
    topics::Code code;
    RunnerName name{};
    if (count<6 || !topics::unpack(values[2],code) || !cleanName(values[4],strlen(values[4]),name))
    { printf("bot <code> <run.ghl> <name> <seconds>\n"); return 1; }
    std::ifstream file(values[3],std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(file)),{});
    Run run;
    if (!run.decode(reinterpret_cast<const BYTE*>(data.data()),data.size())) { printf("cannot read the run\n"); return 1; }
    Room room(code,name,lan::RelayConfig::automatic);
    const auto end=Room::clock()+int64_t(atoi(values[5]))*1000;
    Local local;
    auto began=Room::clock();
    local.run=local.epoch=1;
    for (;Room::clock()<end;Sleep(10))
    {
        DWORD now=DWORD(Room::clock()-began);
        std::string map;
        Pose pose;
        if (!run.at(now,map,pose)) { began=Room::clock(); ++local.run; ++local.epoch; now=0; run.at(0,map,pose); }
        if (map!=local.map) ++local.epoch;
        local.map=map;
        local.pose=pose;
        local.time=now;
        local.doing=Doing::Running;
        run.arrival(map,local.arrived);
        room.update(local);
        static int64_t told;
        if (Room::clock()-told<2000) continue;
        told=Room::clock();
        printf("%s at %s, state %d, sees:",name.data(),map.c_str(),int(room.state()));
        for (const auto& r:room.runners())
            printf(" [%s %s doing %d run %lu%s at %.0f %.0f %.0f]",r.name.c_str(),r.map.c_str(),int(r.doing),r.time,
                r.visible ? "" : " hidden",r.pose.place.x,r.pose.place.y,r.pose.place.z);
        printf("\n");
        fflush(stdout);
    }
    return 0;
}

int main(int count,char** values)
{
    if (count>1 && !strcmp(values[1],"bot")) return bot(count,values);
    testCode();
    testTrack();
    if (count<2) { printf("Live runner tests passed\n"); return 0; }
    const std::string mode=count>2 ? values[2] : "udp";
    testRoom(std::string("127.0.0.1:")+values[1],
        mode=="tcp" ? lan::RelayConfig::tcpOnly : lan::RelayConfig::automatic,mode!="udp",mode=="udp");
}
