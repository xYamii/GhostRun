#undef NDEBUG
#include "Live.h"
#include "Library.h"
#include "Menu.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>

// LiveTests.exe                          checks that need no relay
// LiveTests.exe routes <folder>         lists the practice saves found there
// LiveTests.exe pack <folder>           makes a pack of each route folder in it
// LiveTests.exe <port> [udp|tcp|fallback] eight simulated runners against relay.py
// LiveTests.exe bot <code> <run.ghl> <name> <seconds>
//                                        joins a room, replays a recorded run on repeat and is always ready
using namespace ghost;
using namespace ghost::hl;
using State=topics::Client::State;

// A save as the game writes it, with one level in it.
static Bytes makeSave(const std::string& inside,size_t size)
{
    Bytes b;
    const auto put=[&](const void* data,size_t n) { b.insert(b.end(),static_cast<const BYTE*>(data),static_cast<const BYTE*>(data)+n); };
    const auto number=[&](int v,size_t n) { put(&v,n); };
    const char names[]="GameHeader\0mapCount\0mapName\0comment";
    const char map[32]="c1a4", comment[80]="#C1A4TITLE   00:02";
    put("JSAV",4);
    number(0x71,4); number(8+4*3+4+32+80+500,4); number(4,4); number(sizeof(names),4);
    put(names,sizeof(names));
    number(4,2); number(0,2); number(3,4);
    number(4,2); number(1,2); number(1,4);
    number(32,2); number(2,2); put(map,32);
    number(80,2); number(3,2); put(comment,80);
    b.insert(b.end(),500,BYTE(7));                              // global entities
    char file[260]{};
    strcpy_s(file,inside.c_str());
    put(file,260);
    number(int(size),4);
    DWORD noise=12345;
    for (size_t i=0;i<size;++i) { noise=noise*1664525+1013904223; b.push_back(BYTE(noise>>24)); }
    return b;
}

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

static void testRace()
{
    using Others=std::vector<RaceStart::Other>;
    using Signal=RaceStart::Signal;
    const auto loaded=[](uint64_t who,int64_t race) { return RaceStart::Other{who,false,race,Racing::Loaded}; };
    RaceStart a,b;                                              // IDs 1 and 2
    GoWire w{};
    assert(a.tick(0,1,{{2,true}})==Signal::None && !a.busy());
    a.setReady(true,0);
    a.tick(0,1,Others{});                                       // alone
    a.tick(0,1,{{2,true},{3,false}});
    assert(!a.busy());
    b.setReady(true,0);
    b.tick(0,2,{{1,true}});
    assert(!b.busy());                                          // the lowest ID announces
    a.tick(100,1,{{2,true}});
    assert(a.race()==2100 && !a.startsAt() && a.announce(100,1,w));
    b.hear(w,150,2);
    assert(b.race()==2100 && !b.waiting() && !b.announce(200,2,w));
    // Everyone loads at the same moment, then waits for the slowest.
    assert(b.tick(2099,2,Others{})==Signal::None && b.tick(2100,2,Others{})==Signal::Load && a.tick(2100,1,Others{})==Signal::Load);
    assert(a.waiting() && !a.ready() && !a.setSegment(5) && !a.announce(2200,1,w));
    a.tick(3000,1,{{2,false,2100,Racing::Loading}},Racing::Loaded);
    b.tick(3000,2,{loaded(1,2100)},Racing::Loading);
    a.tick(3000,1,{loaded(2,99)},Racing::Loaded);               // loaded, but in an older race
    assert(a.waiting() && b.waiting());
    b.tick(4000,2,{loaded(1,2100)},Racing::Loaded);
    assert(b.waiting());                                        // the lowest ID announces this too
    a.tick(4000,1,{loaded(2,2100),{9,false}},Racing::Loaded);   // 9 is not in the race
    assert(a.startsAt()==9000 && a.announce(4000,1,w) && w.race==2100);
    b.hear(w,4050,2);
    assert(b.startsAt()==9000 && b.tick(8999,2,Others{})==Signal::None && b.tick(9000,2,Others{})==Signal::Go && !b.busy());
    assert(a.tick(9000,1,Others{})==Signal::Go && !a.busy() && a.tick(9001,1,Others{})==Signal::None);
    b.hear(w,8000,2);
    assert(!b.busy());                                          // over is over

    // Who leaves, gives up or never loads does not stop the rest.
    const auto wait=[&](RaceStart& r,uint64_t self,std::vector<uint64_t> racers,int64_t race) {
        r=RaceStart{};
        r.setReady(true,0);
        GoWire g{1,race,race,0,0,uint8_t(racers.size()),{},{}};
        std::copy(racers.begin(),racers.end(),g.racers);
        r.hear(g,race-1000,self);
        assert(r.tick(race,self,Others{})==Signal::Load);
    };
    wait(b,2,{1,2,3},5000);
    b.tick(5100,2,{{3,false,5000,Racing::Out}},Racing::Loaded);
    assert(b.startsAt()==10100);
    wait(b,2,{1,2,3},5000);
    b.tick(5000+RaceStart::patience-1,2,{{1,false,5000,Racing::Loading},loaded(3,5000)},Racing::Loaded);
    assert(b.waiting());
    b.tick(5000+RaceStart::patience,2,{{1,false,5000,Racing::Loading},loaded(3,5000)},Racing::Loaded);
    assert(b.startsAt());
    wait(b,2,{1,2,3},5000);
    b.force();
    b.tick(5100,2,{{1,false,5000,Racing::Loading}},Racing::Loaded);
    assert(b.startsAt());

    // Backing out stops everyone at any time but the last second. A delayed
    // announcement does not revive it.
    a=b=RaceStart{};
    a.setReady(true,0);
    b.setReady(true,0);
    a.tick(100,1,{{2,true}});
    a.announce(200,1,w);
    b.hear(w,200,2);
    GoWire cancel{};
    b.setReady(false,300);
    assert(!b.busy() && b.announce(300,2,cancel) && cancel.cancelled && a.hear(cancel,310,1) && !a.busy() && a.ready());
    b.setReady(true,400);
    b.hear(w,400,2);
    assert(!b.busy() && !b.news().empty());
    a.tick(1000,1,{{2,true}});
    a.announce(1000,1,w);
    b.hear(w,1000,2);
    a.tick(3000,1,Others{});
    b.tick(3000,2,Others{});
    assert(a.waiting() && b.waiting());
    b.setReady(false,3500);                                     // while loading
    assert(!b.busy() && b.announce(3500,2,cancel) && a.hear(cancel,3600,1) && !a.busy());
    assert(!b.announce(9000,2,cancel));

    b.setReady(true,4000);
    a.setReady(true,4000);
    a.force();                                                  // does not wait for the third
    a.tick(4000,1,{{2,true},{3,false}});
    a.announce(4000,1,w);
    b.hear(w,4000,2);
    assert(a.race()==6000 && b.race()==6000);
    RaceStart c;
    c.hear(w,4000,3);
    c.setReady(true,4000);
    c.hear(w,4000,3);
    assert(!c.busy());                                          // not one of the racers
    GoWire other=w;                                             // two announcements: the lower ID wins
    other.client=2;
    other.race=other.start=6400;
    a.hear(other,4100,1);
    assert(a.race()==6000);
    other.start=99999;
    b.hear(other,4100,2);
    assert(b.race()==6000);
    a.tick(6000,1,Others{});
    a.tick(6500,1,{loaded(2,6000)},Racing::Loaded);
    assert(a.startsAt()==11500);
    a.setReady(false,11000);
    assert(a.startsAt());                                       // too late
}

static void testGate()
{
    using Do=Gate::Do;
    Gate g;
    const auto update=[&](bool started,bool broke,float clock,int64_t now,bool open) { return g.update(started,broke,true,clock,now,open); };
    assert(update(true,true,1,0,false)==Do::Nothing && !g.on());
    g.load();
    assert(update(false,false,50,0,false)==Do::Nothing && !g.held());       // still the old map
    assert(g.update(true,true,false,1,10,false)==Do::Nothing && g.update(true,false,false,1.5f,10,false)==Do::Nothing);       // not in yet
    assert(update(true,true,.9f,10,false)==Do::Nothing && !g.held() && update(true,false,1.01f,10,false)==Do::Pause && g.held());
    assert(update(true,false,1.02f,20,false)==Do::Pause && update(true,false,1.02f,30,false)==Do::Nothing);
    // Someone who unpauses is paused again, and soon has to start over.
    Do last=Do::Nothing;
    float clock=1.02f;
    for (int i=0;i<40 && last!=Do::Reload;++i) last=update(true,false,clock+=.02f,40+i*20,false);
    assert(last==Do::Reload && clock<1.6f && g.on() && !g.held());
    update(true,true,.9f,990,false);
    assert(update(true,false,1.01f,1000,false)==Do::Pause && update(true,true,7,1010,false)==Do::Reload);      // loaded another save
    update(true,true,.9f,1090,false);
    update(true,false,1,1100,false);
    // The countdown ends: ask until the game moves.
    assert(update(true,false,1,1200,true)==Do::Unpause && !g.on() && update(true,false,1,1210,true)==Do::Nothing);
    assert(update(true,false,1,1310,true)==Do::Unpause && update(true,false,1.01f,1320,true)==Do::Nothing);
    assert(update(true,false,1.01f,1500,true)==Do::Nothing);
    g.load();                                                   // the map came after the countdown
    assert(update(true,true,1,0,true)==Do::Nothing && !g.on());
    g.load();
    update(true,true,.9f,0,false);
    update(true,false,1,0,false);
    g.cancel();                                                 // called off
    assert(!g.on() && update(true,false,1,10,false)==Do::Unpause && update(true,false,1.1f,20,false)==Do::Nothing);
}

static void testResults()
{
    Results r;
    r.hear(1,"Ann",5,Racing::Finished,100,Foul::None);
    assert(r.entries.empty() && !r.over());                     // no race yet
    r.begin(5,"Blast Pit");
    r.hear(Results::self,"Me",5,Racing::Running,0,Foul::None);
    for (uint64_t i=1;i<=4;++i) r.hear(i,std::string("R")+char('0'+i),5,Racing::Running,61000,Foul::None);
    r.hear(9,"Old",4,Racing::Finished,1,Foul::None);            // another race
    assert(r.entries.size()==5 && r.take().empty());
    r.hear(Results::self,"Me",5,Racing::Finished,62500,Foul::None);
    assert(r.standing()=="1st of 5 so far" && r.take().empty());
    r.hear(1,"R1",5,Racing::Finished,61250,Foul::None);         // later, but with less run time
    assert(r.take()==std::vector<std::string>{"R1 finished 1st   1:01.250"} && r.standing()=="2nd of 5 so far");
    r.hear(1,"R1",5,Racing::Out,0,Foul::None);                  // final
    r.hear(2,"R2",5,Racing::Out,0,Foul::Cheats);
    r.gone(3);
    r.gone(3);
    assert(r.take().size()==2 && !r.over());
    r.hear(3,"R3",5,Racing::Running,70000,Foul::None);          // only a bad connection
    r.hear(4,"R4",5,Racing::Finished,3661000,Foul::None);
    r.hear(3,"R3",5,Racing::Finished,62500,Foul::None);
    assert(r.over() && r.standing()=="2nd of 5");
    const auto l=r.lines();
    assert(l[0].name=="R1" && l[0].place=="1st" && l[0].result=="1:01.250" && l[1].mine && l[1].place=="2nd" && l[1].result=="1:02.500   +1.250");
    assert(l[2].name=="R3" && l[2].place=="2nd" && l[3].place=="4th" && l[3].result.find("1:01:01.000")==0 && l[4].name=="R2" && l[4].result=="CHEATS");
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
    int loads{}, loadTime=200;      // how long this one takes to load
    int64_t ready{}, started{};
    // What the plugin does for a race.
    void raceFrame(int64_t now)
    {
        if (room.takeLoad()) { ++loads; local.race=room.race(); local.state=Racing::Loading; ready=now+loadTime; started=0; }
        if (local.state==Racing::Loading && now>=ready) local.state=Racing::Loaded;
        if (local.race && !room.race()) { local.race=0; local.state=Racing::None; }
        if (local.state==Racing::Loaded && room.sinceGo()>=0)
        {
            started=now-room.sinceGo();
            local.state=Racing::Running; local.racing=true;
            local.time=DWORD(now-started);
        }
    }
    void finish(DWORD time) { local.state=Racing::Finished; local.raceTime=time; }
    static RunnerName named(const char* text) { RunnerName n; assert(cleanName(text,strlen(text),n)); return n; }
    void go(const char* map,float x) { local.map=map; local.pose.place.x=x; ++local.epoch; local.arrived=local.time; }
    void frame()
    {
        const int64_t now=Room::clock(), passed=last ? now-last : 0;
        last=now;
        if (frozen) return;
        local.pose.place.x+=speed*float(passed)/1000;
        local.time+=DWORD(passed);
        raceFrame(now);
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
    assert(runner(0,7).map=="c2a5" && runner(0,7).doing==Doing::Running && runner(0,7).ownRun);
    w.sims[7]->local.racing=true;
    w.sims[7]->local.foul=Foul::Cheats;
    assert(w.until(2,[&] { return runner(0,7).foul==Foul::Cheats && !runner(0,7).ownRun; }));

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

    // Ready: every game loads, the quick ones wait, and all start at the same moment.
    const auto all=[&](const std::function<bool(Sim&)>& test) {
        return std::all_of(w.sims.begin(),w.sims.end(),[&](const auto& s) { return test(*s); }); };
    w.sims[7]->local.foul=Foul::None;
    for (int i=0;i<7;++i) assert(w.sims[i]->room.ready(true));
    w.run(.5);
    assert(runner(7,0).ready && !w.sims[0]->room.starting());
    assert(w.sims[7]->room.ready(true));
    assert(w.until(1,[&] { return all([](Sim& s) { return s.room.starting(); }); }));
    w.sims[3]->room.ready(false);                               // stops it for everyone
    assert(w.until(1,[&] { return all([](Sim& s) { return !s.room.starting(); }); }));
    w.run(2.5);
    assert(all([](Sim& s) { return !s.loads; }));
    w.sims[6]->loadTime=2500;
    w.sims[5]->room.startNow();                                 // without Dan
    assert(w.until(5,[&] { return runner(0,6).awaited && runner(0,5).loaded; }));
    assert(w.sims[0]->room.countdown()<0 && !runner(0,3).awaited && !w.sims[0]->room.choose({"R","e1","c1a4","c2a1",5}));
    assert(w.until(5,[&] { return w.sims[0]->room.countdown()>=0; }) && w.sims[6]->local.state==Racing::Loaded);
    w.run(2);
    w.sims[6]->frozen=true;                                     // starts late, but loses that time
    w.run(4);
    w.sims[6]->frozen=false;
    w.run(.1);
    int64_t early=INT64_MAX, late=0;
    for (int i=0;i<8;++i)
    {
        const Sim& s=*w.sims[i];
        assert((s.started!=0)==(i!=3) && s.loads==(i!=3) && !s.room.ready());
        if (i!=3) { early=(std::min)(early,s.started); late=(std::max)(late,s.started); }
    }
    assert(late-early<80);

    // Everyone hears who finished, and gets the same table at the end.
    for (int i:{0,1,2,4}) w.sims[i]->finish(60000+DWORD(i)*500);
    w.sims[5]->local.state=Racing::Out;
    w.sims[5]->local.raceFoul=Foul::Cheats;
    std::vector<std::string> heard;
    assert(w.until(2,[&] { for (auto& n:w.sims[7]->room.raceNews()) heard.push_back(n); return heard.size()==5; }));
    assert(std::count(heard.begin(),heard.end(),"Ann finished 1st   1:00.000")==1);
    ++w.sims[0]->local.run;                                     // starting something else keeps the result
    w.sims[0]->local.racing=false;
    w.run(.3);
    assert(!w.sims[7]->room.results().over());
    w.sims[7]->finish(59000);
    // The ninth is told the room is full, and gets the place of one who leaves.
    w.sims.push_back(std::make_unique<Sim>(code,"Ivy",transport,"c1a0"));
    assert(w.until(8,[&] { return w.sims[8]->room.state()==State::Full; }));
    w.sims[6].reset();                                          // the last one still running leaves
    assert(w.until(3,[&] { return w.sims[7]->room.results().over(); }));
    const auto table=w.sims[7]->room.results().lines();
    assert(table.size()==7 && table[0].mine && table[0].place=="1st" && table[1].name=="Ann" && table[4].name=="Eve" &&
        table[4].result=="1:02.000   +3.000" && table[5].result!=table[6].result);
    assert(w.sims[3]->room.results().entries.empty());          // Dan was not in it
    assert(w.until(8,[&] { std::vector<Runner> all; return w.sims[0]->find("Ivy",all) && !w.sims[0]->find("Gus",all); }));

    // A public lobby with a password, found through the relay.
    auto lobbyCode=newCode(relay);
    Segment blast{"Beg No GEM","e20","c1a4","c2a1",1234};
    std::vector<topics::Listing> lobbies;
    // The relay limits how often one address may ask, so ask like a person would.
    int answers=0;
    const auto ask=[&] {
        w.run(.2);
        const bool answered=topics::browse(lobbyCode,transport,listedGame,lobbies);
        answers+=answered;
        return answered;
    };
    {
        Room host(lobbyCode,Sim::named("Jon"),transport,&blast,{"Friday race","secret"});
        const auto browse=[&] { return ask() && lobbies.size()==1; };
        assert(w.until(12,browse));
        auto lobby=lobbies[0];
        assert(!strcmp(lobby.header.name,"Friday race") && lobby.header.locked && lobby.players==1 &&
            !strcmp(lobby.segment,"c1a4 e20 to c2a1"));
        topics::Code joined=lobbyCode;
        joined.secret={};
        auto tampered=lobby;
        tampered.header.name[0]='X';
        assert(!topics::protect(lobby,joined.secret,"wrong",false) && !topics::protect(lobby,joined.secret,"",false) &&
            !topics::protect(tampered,joined.secret,"secret",false));
        joined.secret={};
        assert(topics::protect(lobby,joined.secret,"secret",false) && joined.secret==lobbyCode.secret);
        // The guest learns the segment and cannot change it while its owner is there.
        Room guest(joined,Sim::named("Kim"),transport);
        Local here;
        here.map="c1a0";
        const auto both=[&] { host.update(here); guest.update(here); return guest.segment().save=="e20" && !guest.mayChoose(); };
        assert(w.until(12,both) && guest.segment().id()==blast.id() && !guest.choose({}) && host.mayChoose());
        guest.ready(true);
        assert(guest.ready());
        Segment xen{"Beg No GEM","e79","c4a1","c4a2",99};
        assert(host.choose(xen) && w.until(2,[&] { both(); return guest.segment().save=="e79"; }) && !guest.ready());
        assert(w.until(3,[&] { both(); return browse() && !strcmp(lobbies[0].segment,"c4a1 e79 to c4a2"); }));
    }
    answers=0;
    const bool gone=w.until(3,[&] { return ask() && lobbies.empty(); });
    if (!gone) printf("the lobby is still listed: %d answers, %zu lobbies\n",answers,lobbies.size());
    assert(gone);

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
    printf("Eight runners over %s passed: ghost within %.0f units at 300 units/s, level change shown after %lld ms, all starts within %lld ms\n",
        !overTcp ? "UDP" : transport==lan::RelayConfig::tcpOnly ? "TCP" : "TCP after UDP failed",worst,took,late-early);
}

static void testSegments()
{
    Route r{"Test",{}};
    int n=0;
    for (const char* map:{"c1a2b","c1a4","c1a4","c1a4b","c1a4","c2a1","c2a1b"}) { SavePoint s; s.number=++n; s.name="e"+std::to_string(n); s.map=map; r.saves.push_back(s); }
    SavePoint extra;
    extra.name="x";
    extra.map="c1a4b";
    r.saves.push_back(extra);
    using List=std::vector<std::string>;
    // Chapters: a new game, then the first save of each chapter. Skipped ones are not offered.
    auto from=starts(Kind::Chapters,&r);
    assert(from.size()==4 && from[0].newGame() && from[1].map=="c1a2b" && from[2].map=="c1a4" && from[3].map=="c2a1");
    assert((finishes(Kind::Chapters,&r,from[0])==List{"chapter 4","chapter 6","chapter 7","chapter 18",""}));
    assert((finishes(Kind::Chapter,&r,from[2])==List{"chapter 7"} && finishes(Kind::Chapter,&r,from[3])==List{"chapter 18"}));
    from=starts(Kind::Maps,&r);
    assert(from.size()==9 && (finishes(Kind::Maps,&r,from[2])==List{"c1a4b","c2a1","c2a1b","c4a3",""}));
    assert((finishes(Kind::Maps,&r,from[4])==List{"c1a4","c2a1","c2a1b","c4a3",""}));
    assert((finishes(Kind::Maps,&r,from[8])==finishes(Kind::Maps,&r,from[4])));       // the extra save
    // Without any saves there is still a new game.
    assert(starts(Kind::Maps,nullptr).size()==1 && finishes(Kind::Chapters,nullptr,from[0]).front()=="chapter 3");
    // Any map of the chapter or of a later one counts, an earlier one does not.
    assert(reached("chapter 4","c1a2") && reached("chapter 4","c1a2b") && reached("chapter 7","c2a2") && !reached("chapter 4","c1a1f"));
    assert(reached("chapter 16","c4a2a") && !reached("chapter 16","c4a1") && reached("chapter 17","c4a1a") && !reached("chapter 2","crossfire"));
    assert(reached("c1a4b","c1a4b") && !reached("c1a4b","c1a4") && !reached("","c1a4"));
    Segment a{"R","e1","c1a4","c2a1",5}, b=a;
    b.finish="chapter 8";
    assert(a.id()!=b.id() && a.id()!=Segment{}.id() && Segment{}.title()=="Full run" && a.key()=="R e1 to c2a1" && a.title()=="c1a4 e1 to c2a1");
    assert(b.title()=="Blast Pit to On a Rail");
    b.map="c1a1"; b.finish="chapter 11";
    assert(b.shortTitle(31)=="Chapter 3 to chapter 11");
    Segment c;
    c.finish="chapter 4";
    assert(!c.fullGame() && c.newGame() && c.title()=="Anomalous Materials to Office Complex" && c.key()=="New game to chapter 4" && c.id()!=Segment{}.id());
    assert(!plainName("..\\x",20) && !plainName("a/b",20) && !plainName("..",20) && plainName("Int-Adv (x)",20));
}

static void testMenu()
{
    MenuView v;
    Route r{"Beg No GEM",{}};
    for (int i=1;i<=30;++i) { SavePoint s; s.number=i; s.name="e"+std::to_string(i); s.map=i<20 ? "c1a4" : "c2a1"; r.saves.push_back(s); }
    v.routes=std::make_shared<Routes::List>(Routes::List{r});
    v.name="Ann";
    Menu m;
    const auto press=[&](std::initializer_list<int> keys) {
        for (int k:keys) { assert(m.key(k,true,v,[] { return std::string("relay.example.com:29571\r\n"); })); m.key(k,false,v,nullptr); } };
    assert(!m.key('x',true,v,nullptr));
    m.open(v);
    assert(m.isOpen() && !m.key('w',false,v,nullptr) && !m.key('`',true,v,nullptr));     // releases and the console pass
    // Without a relay, creating a lobby leads to its address. Pasting works.
    press({Menu::Enter});
    m.key(Menu::Ctrl,true,v,nullptr);
    m.key('v',true,v,[] { return std::string("relay.example.com:29571\r\n"); });
    m.key(Menu::Ctrl,false,v,nullptr);
    press({Menu::Enter});
    auto asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::SetRelay && asks[0].text=="relay.example.com:29571");
    v.relay=asks[0].text;
    press({Menu::Escape,Menu::Enter,Menu::Enter});              // create, edit the name
    m.key(Menu::Shift,true,v,nullptr);
    m.key('r',true,v,nullptr);
    m.key(Menu::Shift,false,v,nullptr);
    press({'u','n',Menu::Enter,Menu::Down,Menu::Down,Menu::Enter,'p','w'});
    assert(m.screen(v).rows[2].value=="**_");
    press({Menu::Enter,Menu::Down,Menu::Enter});                             // the run
    assert(m.screen(v).rows.size()==2);                                      // a full run needs nothing else
    press({Menu::Right});
    assert(m.screen(v).rows.size()==4 && m.screen(v).rows[2].value=="< Anomalous Materials >");
    press({Menu::Down,Menu::Down,Menu::Right});
    assert(m.screen(v).rows[2].value=="< Blast Pit >" && m.screen(v).hint=="Ends on reaching Power Up.");
    press({Menu::Home,Menu::Right,Menu::Down,Menu::Down,Menu::Down});        // chapter to chapter keeps the start
    assert(m.screen(v).rows[2].value=="< Blast Pit >" && m.screen(v).rows[3].value=="< Power Up >");
    press({Menu::Right});
    assert(m.screen(v).rows[3].value=="< Nihilanth >");
    press({Menu::Home,Menu::Right,Menu::Down,Menu::Down,Menu::Enter});       // map to map, list of starts
    assert(m.screen(v).rows.size()==12 && m.screen(v).title=="Start" && m.screen(v).below==19);
    press({Menu::Down,Menu::Enter});
    assert(m.screen(v).rows[2].value.find("e2 ")!=std::string::npos && m.screen(v).rows[3].value=="< c2a1   Power Up >");
    press({Menu::End,Menu::Enter,Menu::Down,Menu::Enter});
    asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::Create && asks[0].text=="Run" && asks[0].password=="pw" && asks[0].listed &&
        asks[0].segment.save=="e2" && asks[0].segment.finish=="c2a1" && asks[0].segment.route=="Beg No GEM");
    // In a room.
    v.inRoom=true;
    m.roomChanged(v);
    press({Menu::Enter,Menu::Down,Menu::Enter});                // ready; only the owner opens the picker
    asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::Ready && m.screen(v).title=="Lobby   ");
    v.haveSegment=false;
    press({Menu::Home,Menu::Enter});
    assert(m.take().empty() && m.screen(v).rows[0].dim && !m.screen(v).notice.empty());
    press({Menu::Down,Menu::Down,Menu::Down,Menu::Enter});      // no results yet
    assert(m.screen(v).title=="Lobby   ");
    v.results={{"1st   Ann","1:00.000"},{"-   Bob","gave up",true}};
    press({Menu::Enter});
    assert(m.screen(v).title=="Results" && m.screen(v).rows.size()==2);
    press({Menu::Enter,Menu::Escape,Menu::Escape});
    assert(!m.isOpen());
    // Joining asks for the password of a locked lobby.
    v.inRoom=false;
    v.lobbies={{"Open","Full game",3,false},{"Locked","Xen",1,true},{"Full","",8,false}};
    m.open(v);
    press({Menu::Down,Menu::Enter,Menu::Enter,Menu::Down,Menu::Enter,'a',Menu::Enter});
    asks=m.take();
    assert(asks.size()==3 && asks[1].kind==Ask::Join && asks[1].index==0 && asks[2].index==1 && asks[2].password=="a");
    press({Menu::Escape,Menu::Down,Menu::Enter});
    assert(m.take().empty() && m.screen(v).notice=="This lobby is full.");
    assert(!m.key(Menu::F1,true,v,nullptr));
    press({Menu::F8});
    assert(!m.isOpen());
}

static void testLocalhost()
{
    topics::Code code;
    SOCKADDR_INET address{};
    assert(topics::parseRelay("localhost:29571",code) && topics::resolve(code,address));
    assert(address.si_family==AF_INET && address.Ipv4.sin_addr.s_addr==htonl(INADDR_LOOPBACK) && address.Ipv4.sin_port==htons(29571));
}

static void testPacks()
{
    const Bytes good=makeSave("c1a4.HL1",5000);
    SaveHead head;
    assert(readHead(good,head) && head.map=="c1a4" && head.time=="00:02" && head.count==1 && safeSave(good));
    for (const char* name:{"..\\..\\x.HL1","x.dll","a/b.HL1","c:x.HL1",".HL1","c1a4.HL4","c1a4.HL1 ","c1a4.HL1.exe"})
        assert(!safeSave(makeSave(name,10)));
    for (size_t cut:{size_t(1),size_t(4000),size_t(5100),size_t(5300),size_t(5700),good.size()-3}) { Bytes b=good; b.resize(good.size()-cut); assert(!safeSave(b)); }
    Bytes more=good;
    more.push_back(0);
    assert(!safeSave(more));
    // Damage must never crash the reader.
    for (size_t i=0;i<400;++i) for (BYTE v:{BYTE(0),BYTE(0x7f),BYTE(0xff)}) { Bytes b=good; b[i]=v; safeSave(b); }

    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const std::wstring base=std::wstring(temp)+L"ghostrun-packs-"+std::to_wstring(GetCurrentProcessId());
    const std::wstring list=base+L"\\GhostRunSegments", folder=list+L"\\My route", pack=list+L"\\My route.grpack";
    for (const auto& d:{base,list,folder}) CreateDirectoryW(d.c_str(),nullptr);
    const Bytes second=makeSave("c1a4b.HL1",90000);
    assert(writeFile(folder+L"\\e2.sav",second) && writeFile(folder+L"\\e1.sav",good) && writeFile(folder+L"\\extra.sav",good));
    assert(Routes::makePacks(list).front()=="My route.grpack made, 3 saves");
    auto found=Routes::scan(list);
    assert(found.size()==1 && !found[0].pack);                  // the folder wins
    for (const wchar_t* f:{L"\\e1.sav",L"\\e2.sav",L"\\extra.sav"}) DeleteFileW((folder+f).c_str());
    RemoveDirectoryW(folder.c_str());
    found=Routes::scan(list);
    assert(found.size()==1 && found[0].pack && found[0].name=="My route" && found[0].saves.size()==3);
    const auto& s=found[0].saves;
    Bytes back;
    Digest sum{};
    assert(s[1].name=="e2" && s[1].number==2 && s[2].name=="extra" && s[1].map=="c1a4" && loadSave(s[1],back) && back==second);
    assert(digest(second.data(),second.size(),sum) && hashSave(s[1])==shortHash(sum));
    // A damaged list is refused, and so is a damaged save.
    Bytes file;
    assert(readFile(pack,0,0,file));
    for (size_t at:{size_t(20),size_t(100)}) { Bytes b=file; b[at]^=1; assert(writeFile(pack,b) && Routes::scan(list).empty()); }
    Bytes b=file;
    b[size_t(s[1].offset)+s[1].packed/2]^=1;
    assert(writeFile(pack,b) && Routes::scan(list).size()==1 && !loadSave(s[1],back) && loadSave(s[0],back));
    DeleteFileW(pack.c_str());
    RemoveDirectoryW(list.c_str());
    RemoveDirectoryW(base.c_str());
}

static int routes(const wchar_t* folder)
{
    for (const auto& r:Routes::scan(folder))
    {
        size_t usable=0;
        for (const auto& s:r.saves) { Bytes data; usable+=loadSave(s,data) && safeSave(data); }
        printf("== %s, %zu saves, %zu usable%s\n",r.name.c_str(),r.saves.size(),usable,r.pack ? ", pack" : "");
        for (size_t i=0;i<r.saves.size();++i)
            printf("%-9s %-24s %-6s %s\n",r.saves[i].name.c_str(),chapter(r.saves[i].map),r.saves[i].map.c_str(),r.saves[i].time.c_str());
        for (const Segment& start:starts(Kind::Chapters,&r))
        {
            Segment s=start;
            s.finish=finishes(Kind::Chapter,&r,s).front();
            printf("   %-5s %s\n",s.newGame() ? "new" : s.save.c_str(),s.title().c_str());
        }
    }
    return 0;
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
        room.ready(true);                       // always up for a race
        if (room.takeLoad()) { local.race=room.race(); local.state=Racing::Loaded; printf("loaded\n"); }
        if (local.state==Racing::Loaded && !room.race()) local.state=Racing::None;
        if (local.state==Racing::Loaded && room.sinceGo()>=0)
        { began=Room::clock()-room.sinceGo(); ++local.run; ++local.epoch; local.racing=true; local.state=Racing::Running; printf("GO\n"); }
        DWORD now=DWORD(Room::clock()-began);
        std::string map;
        Pose pose;
        if (!run.at(now,map,pose) && local.state==Racing::Running) { local.state=Racing::Finished; local.raceTime=run.duration(); local.racing=false; }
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
    if (count>2 && !strcmp(values[1],"routes")) return routes(std::wstring(values[2],values[2]+strlen(values[2])).c_str());
    if (count>2 && !strcmp(values[1],"pack"))
    {
        for (const auto& line:Routes::makePacks(std::wstring(values[2],values[2]+strlen(values[2])))) puts(line.c_str());
        return 0;
    }
    testLocalhost();
    testPacks();
    testSegments();
    testMenu();
    testCode();
    testTrack();
    testRace();
    testGate();
    testResults();
    if (count<2) { printf("Live runner tests passed\n"); return 0; }
    const std::string mode=count>2 ? values[2] : "udp";
    testRoom(std::string("127.0.0.1:")+values[1],
        mode=="tcp" ? lan::RelayConfig::tcpOnly : lan::RelayConfig::automatic,mode!="udp",mode=="udp");
}
