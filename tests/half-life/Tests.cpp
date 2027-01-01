#undef NDEBUG
#include "Engine.h"
#include "Session.h"
#include <cassert>
#include <cstdio>
using namespace ghost::hl;
using ghost::Position;

static void testNames()
{
    char map[32];
    assert(mapName("maps/c1a0.bsp",map) && !strcmp(map,"c1a0"));
    assert(mapName("maps/C2A5w.bsp",map) && !strcmp(map,"c2a5w"));
    assert(!mapName(nullptr,map) && !mapName("",map) && !mapName("maps/.bsp",map) && !mapName("maps/c1a0",map));
    assert(!mapName("maps/a_name_that_is_far_too_long_to_keep.bsp",map) && !map[0]);
}

static void testLoads()
{
    LoadTracker t;
    float clock=10;
    double wall=1000;
    Position at{0,0,0};
    auto step=[&](float seconds,Position to,const char* map="c1a0") {
        clock+=seconds;
        wall+=seconds;
        at=to;
        return t.update(map,clock,wall,at);
    };
    assert(step(0,at)==Break::Start && t.epoch==1);
    // A fast gauss boost at 100 fps is ordinary movement.
    for (int i=1;i<=50;++i) assert(step(.01f,{30.f*i,0,0})==Break::None);
    assert(step(.01f,{1530,900,0})==Break::Jump);               // teleport
    // Pausing holds both the clock and the position.
    wall+=60;
    assert(t.update("c1a0",clock,wall,at)==Break::None);
    // A hitch advances the wall clock more than the game clock.
    wall+=2;
    clock+=.1f;
    assert(t.update("c1a0",clock,wall,at)==Break::None);
    clock-=5;                                                   // older save
    assert(t.update("c1a0",clock,wall+=.5,at)==Break::Load);
    clock+=30;                                                  // newer save
    assert(t.update("c1a0",clock,wall+=.5,at)==Break::Load);
    // A save from moments ago, but somewhere else.
    assert(t.update("c1a0",clock,wall+=.5,{0,0,0})==Break::Jump);
    const auto before=t.epoch;
    assert(step(.01f,{0,0,0},"c1a0d")==Break::Map && t.epoch==before+1 && !strcmp(t.map,"c1a0d"));
    assert(step(.01f,{0,0,0},"c1a0d")==Break::None);
}

static void testRun()
{
    assert(bodyAnimation(33,12)==12 && bodyAnimation(33,1)==33 && bodyAnimation(8,12)==8 && bodyAnimation(35,6)==6);
    Run run;
    std::vector<Run::Record> out;
    run.add(0,"c1a0",{{0,0,0},170,12},false,out);
    run.add(10,"c1a0",{{5,0,0},170,12},false,out);              // too soon
    run.add(100,"c1a0",{{100,0,0},-170,12},false,out);
    run.add(110,"c1a0",{{900,0,0},0,12},true,out);              // loaded a save
    run.add(150,"c1a0d",{{-50,0,0},0,1},true,out);
    run.add(140,"c1a0d",{{0,0,0},0,1},true,out);                // time cannot go back
    run.add(200,"c1a0",{{7,0,0},0,1},true,out);
    assert(run.samples.size()==5 && run.maps.size()==2 && out.size()==7 && run.arrivals.size()==2);

    std::string map;
    Pose p;
    assert(run.at(50,map,p) && map=="c1a0" && p.place.x==50 && std::abs(std::abs(p.yaw)-180)<.01f);
    assert(run.at(109,map,p) && p.place.x==100);                // held until the load
    assert(run.at(110,map,p) && p.place.x==900);
    assert(run.at(149,map,p) && map=="c1a0" && p.place.x==900);
    assert(run.at(150,map,p) && map=="c1a0d" && p.place.x==-50);
    assert(run.at(200,map,p) && map=="c1a0" && !run.at(201,map,p));
    DWORD time{};
    assert(run.arrival("c1a0d",time) && time==150 && run.arrival("c1a0",time) && !time && !run.arrival("c2a1",time));

    std::vector<BYTE> file(4+out.size()*32+5);                  // with a torn last record
    memcpy(file.data(),&Run::magic,4);
    memcpy(file.data()+4,out.data(),out.size()*32);
    Run copy;
    assert(copy.decode(file.data(),file.size()) && copy.samples.size()==5 && copy.at(150,map,p) && map=="c1a0d");
    out[3].map=9;                                               // damaged: keep what came before
    memcpy(file.data()+4,out.data(),out.size()*32);
    assert(copy.decode(file.data(),file.size()) && copy.samples.size()==2);
    assert(!copy.decode(file.data(),20) && !copy.decode(file.data(),0));
}

// Plays a scripted run at 100 fps.
struct Player
{
    Session& session;
    float clock=1;
    double wall=500;
    float x{};
    const char* map="c1a0";
    float last{};
    Position side{};
    bool won{}, demo{};
    Foul foul=Foul::None;
    void frame(float seconds=.01f)
    {
        clock+=seconds;
        wall+=seconds;
        Frame f;
        f.map=map;
        f.clock=clock;
        f.wall=wall;
        f.pose.place=side+Position{x,0,0};
        f.won=won;
        f.demo=demo;
        f.foul=foul;
        session.update(f);
        last=x;
    }
    void walk(float seconds,float speed) { for (int i=0;i<int(seconds*100+.5f);++i) { x+=speed*.01f; frame(); } }
    // A level change keeps the place relative to the landmark. Elsewhere x is given.
    void go(const char* to,float at,float loading)
    {
        x=at;
        for (const Exit& e:exits) if (!strcmp(e.from,map) && !strcmp(e.to,to)) { side=side+e.shift+Position{last-at,0,0}; break; }
        map=to;
        clock=1.03f;
        wall+=loading;
        frame();
    }
    void newGame() { map="c1a0"; clock=1; x=0; side={}; wall+=2; frame(); }
};

static size_t files(const std::wstring& folder,const wchar_t* pattern)
{
    WIN32_FIND_DATAW found{};
    const HANDLE search=FindFirstFileW((folder+L"\\"+pattern).c_str(),&found);
    size_t count=0;
    if (search!=INVALID_HANDLE_VALUE)
    {
        do ++count; while (FindNextFileW(search,&found));
        FindClose(search);
    }
    return count;
}

// Walks along a run, then tries ways of leaving it.
struct Walker
{
    Trail trail;
    std::string map="c1a0";
    float clock=1;
    Position at{};
    Walker() { trail.begin(); trail.update(Break::Start,map,clock,at); }
    void walk(float seconds) { for (int i=0;i<int(seconds*100);++i) { clock+=.01f; at.x+=3; trail.update(Break::None,map,clock,at); } }
    void load(const char* to,float time,Position place)
    {
        const bool same=map==to;
        map=to; clock=time; at=place;
        trail.update(same ? Break::Load : Break::Map,map,clock,at);
    }
    void change(const char* to)
    {
        Position shift{};
        for (const Exit& e:exits) if (map==e.from && !strcmp(e.to,to)) shift=e.shift;
        load(to,1.03f,at+shift);
    }
};
static Position exitShift(const char* from,const char* to)
{
    for (const Exit& e:exits) if (!strcmp(e.from,from) && !strcmp(e.to,to)) return e.shift;
    assert(false);
    return {};
}
static void testFair()
{
    const auto setting=[](const char* changed,const char* to) {
        return brokenRule([=](const char* name) -> const char* {
            static char text[16];
            for (const Rule& r:rules) if (!strcmp(r.name,name)) sprintf_s(text,"%g",r.value);
            return strcmp(name,changed) ? text : to;
        });
    };
    assert(!setting("","") && setting("sv_cheats","1")==rules && !setting("sv_cheats","0.0") && !setting("sv_gravity",nullptr));
    assert(!strcmp(setting("sv_gravity","400")->name,"sv_gravity"));
    assert(walked("c2a5","c2a5w",{},exitShift("c2a5","c2a5w")) && !walked("c1a0","c4a3",{},{}) && atSpawn("c1a0d",{-1744,304,-188}) && !atSpawn("crossfire",{}));

    Walker w;
    w.walk(5);
    const float savedClock=w.clock;
    const Position savedPlace=w.at;
    w.walk(5);
    w.load("c1a0",savedClock+.04f,savedPlace);          // quickload
    assert(w.trail.sure());
    w.walk(2);
    w.change("c1a0d");                                  // a real level change
    assert(w.trail.sure());
    w.walk(5);
    w.load("c1a0",savedClock+.04f,savedPlace);          // a save from an earlier map
    w.walk(1);
    assert(w.trail.sure());
    const auto refused=[&](const char* map,float clock,Position place) {
        Walker x=w;
        x.load(map,clock,place);
        x.walk(1);
        if (!x.trail.away()) return false;
        x.at.y+=2000;
        x.change("c1a0d");                              // going on from there does not help
        x.walk(1);
        if (!x.trail.away()) return false;
        x.load("c1a0",savedClock+.04f,savedPlace);      // an own save does
        x.walk(1);
        return x.trail.sure();
    };
    assert(refused("c1a1",1.01f,{984,654,-81}));                    // map or changelevel
    assert(refused("c1a0d",1.01f,{-1744,304,-188})); // also where the runner has been
    assert(refused("c4a1",300,{}));                      // a practice save
    assert(refused("c1a0",savedClock,savedPlace+Position{3000,0,0})); // the right time, another place
    assert(refused("c1a0",savedClock+500,savedPlace));
    // Unknown tricks are fine: a skip to any map, two level changes at once, a mod.
    for (const char* to:{"c1a0c","c2a5","crossfire"})
    {
        Walker x=w;
        x.load(to,1.03f,{7000,7000,0});
        x.walk(.2f);
        const float clock=x.clock;
        const Position place=x.at;                      // a quicksave before the check has ended
        x.walk(1);
        assert(x.trail.sure());
        x.load(to,clock,place);
        x.walk(1);
        assert(x.trail.sure());
    }
    Walker twice=w;
    twice.change("c1a0d");
    twice.change("c1a0a");
    twice.walk(1);
    assert(twice.trail.sure());
    Walker late=w;                                      // the map can be drawn before the player has moved
    late.load("c1a0",savedClock+.04f,{90000,0,0});
    assert(!late.trail.sure() && !late.trail.away());
    late.at=savedPlace;
    late.walk(.1f);
    assert(late.trail.sure());
    w.trail.refuse();
    w.walk(1);
    assert(w.trail.away());
}

static void testSession()
{
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const std::wstring folder=std::wstring(temp)+L"GhostRunHlTest"+std::to_wstring(GetCurrentProcessId())+L"\\runs";
    Pose p;
    {
        Session session(folder);
        Player player{session};
        player.newGame();
        assert(session.active() && !session.pose("c1a0",p));
        player.walk(5,100);
        const float savedClock=player.clock;
        player.walk(5,100);
        const DWORD before=session.time();
        player.clock=savedClock;                                // quickload after a 3 second stall
        player.wall+=3;
        player.x=500;
        player.frame();
        assert(session.time()-before<=1 && session.active());
        player.go("c1a0d",-900,2);                              // the clock continues: not a new run
        player.walk(5,100);
        assert(session.active() && session.time()>14900 && session.time()<15100);
        player.newGame();                                       // reset the run
        assert(session.time()==0 && files(folder,L"c1a0 last.ghl")==1);

        // The abandoned run is now the ghost, and this one is slower.
        player.walk(2,50);
        assert(session.pose("c1a0",p) && std::abs(p.place.x-200)<5 && std::abs(player.x-100)<1);
        player.walk(9,50);
        assert(!session.pose("c1a0",p) && session.pose("c1a0d",p));     // it already left this map
        player.go("c1a0d",-900,1);
        assert(session.status().find("+1.0")!=std::string::npos);
        player.walk(1,10);
        player.won=true;
        player.frame();
        player.won=false;
        assert(!session.active() && files(folder,L"c1a0 full *.ghl")==1 && session.news().find("run saved")==0);
        player.frame();
        assert(!session.active());

        // A full run beats the last attempt, even a shorter one.
        player.newGame();
        assert(session.news().find("c1a0 full")!=std::string::npos);
        player.walk(3,100);
        session.select(Library::Choice::Off);
        assert(!session.pose("c1a0",p));
        session.select(Library::Choice::Last);
        assert(session.pose("c1a0",p) && std::abs(p.place.x-300)<5);
        player.newGame();                                       // under 10 seconds: not kept
        session.select(Library::Choice::Last);
        player.walk(8,1);
        assert(session.pose("c1a0",p) && std::abs(p.place.x-800)<5);

        // Any map can be recorded by hand.
        player.go("c2a5",0,1);
        session.start();
        player.walk(2,10);
        session.stop();
        player.frame();
        assert(files(folder,L"c2a5 part *.ghl")==1 && !session.active());

        session.startAfterLoad();                               // a race may start anywhere
        player.walk(1,10);
        assert(!session.active());
        player.go("c2a1",0,1);
        assert(session.active() && session.time()==0);
        player.go("c2a1b",0,1);
        player.walk(1,10);
        assert(session.time()>900);
        session.stop();
        player.frame();

        // A segment has its own recordings and ends on arrival at its map.
        session.startAfterLoad({"R e20 to c2a1","c2a1"});
        player.go("c1a4",0,1);
        player.walk(3,100);
        player.go("c1a4k",0,1);
        player.go("c1a4b",0,1);
        player.walk(1,100);
        player.go("c1a4i",0,1);
        player.go("c1a4g",0,1);
        player.go("c1a4j",0,1);
        assert(session.active());
        player.go("c2a1",0,1);
        DWORD best{};
        assert(!session.active() && session.finished() && files(folder,L"R e20 to c2a1 full *.ghl")==1);
        assert(session.best("R e20 to c2a1",best) && best>3900 && best<4100 && !session.best("other",best));
        assert(session.takeSegmentDone() && !session.takeSegmentDone());
        session.startAfterLoad({"New game to chapter 4","chapter 4"});
        player.go("c1a0",0,1);
        for (const char* map:{"c1a0d","c1a0a","c1a0b","c1a0c","c1a1","c1a1a","c1a1f","c1a1b","c1a1c"}) player.go(map,0,1);
        assert(session.active());
        player.go("c1a2",0,1);                                 // any map of the chapter
        assert(!session.active() && session.finished());
        player.go("c2a1b",0,1);                                 // no longer a run
        assert(!session.active());

        // Coming back to the first map is not a new game, typing "map c1a0" is.
        player.newGame();
        player.walk(2,10);
        player.go("c1a0d",0,1);
        player.walk(1,10);
        player.go("c1a0",0,1);
        player.walk(1,10);
        assert(session.time()>3900 && session.foul()==Foul::None);
        player.go("c1a0d",0,1);
        player.walk(5,100);
        player.newGame();
        assert(session.time()==0);
        player.walk(1,10);

        // Cheats spoil the run for good, even when they are turned off again.
        const size_t kept=files(folder,L"R2 to c1a0d full *.ghl");
        session.startAfterLoad({"R2 to c1a0d","c1a0d","c1a0",true,true});
        player.newGame();
        assert(session.racing() && session.foul()==Foul::None);
        player.walk(3,100);
        player.foul=Foul::Cheats;
        player.frame();
        player.foul=Foul::None;
        player.walk(3,100);
        assert(session.foul()==Foul::Cheats && session.status().find("DOES NOT COUNT: CHEATS")!=std::string::npos);
        player.go("c1a0d",0,1);
        assert(!session.active() && !session.finished() && !session.takeSegmentDone() && files(folder,L"R2 to c1a0d full *.ghl")==kept);
        assert(session.news().find("does not count")!=std::string::npos);

        // In a race a new game is a way to go on, but not a new clock.
        session.startAfterLoad({"R2 to c1a0d","c1a0d","c1a0",true,true});
        player.newGame();
        assert(session.foul()==Foul::None);
        player.walk(5,100);
        player.newGame();
        player.walk(1,100);
        assert(session.active() && session.time()>5900 && session.foul()==Foul::None);
        const float own=player.clock;
        const Position place=player.side+Position{player.x,0,0};
        player.map="c1a0d"; player.clock=1; player.side={-1744,304,-188}; player.x=0; player.wall+=1;     // "map c1a0d" is not a finish
        player.walk(1,0);
        assert(session.active() && !session.finished() && session.foul()==Foul::Place);
        player.map="c1a0"; player.clock=own; player.side=place; player.x=0; player.wall+=1;
        player.walk(1,100);
        assert(session.foul()==Foul::None && session.time()>7900);
        player.go("c1a0d",0,1);
        assert(session.finished() && files(folder,L"R2 to c1a0d full *.ghl")==kept+1);
        session.startAfterLoad({"R2 to c1a0d","c1a0d","c1a0",true,true});
        player.go("c4a3",0,1);                                  // a changed start command
        assert(session.foul()==Foul::Place);
        session.stop();
        player.frame();

        // Held at the start: the clock begins at the signal, less what a late one missed.
        Course held{"R2 to c1a0d","c1a0d","c1a0",true,true,true};
        session.startAfterLoad(held);
        player.newGame();
        player.walk(3,0);
        assert(session.active() && !session.time());
        session.release(250);
        player.walk(1,100);
        assert(session.time()>1200 && session.time()<1300);
        session.release(9000);                                  // only once
        assert(session.time()<1300);
        // The first frame of a save can still show a new map.
        session.startAfterLoad({"R2 to c1a0a","c1a0a","c1a0d"});
        player.map="c1a0d"; player.clock=1; player.side={}; player.x=0; player.wall+=1;
        player.frame();
        player.clock=6.7f; player.side={-2563,1142,-252}; player.wall+=.02;
        player.walk(1,0);
        assert(session.active() && session.foul()==Foul::None);
        // The place follows the map a few frames later. The finish is when the map came.
        const DWORD arriving=session.time();
        player.map="c1a0a"; player.clock=1; player.side={}; player.wall+=1;
        player.frame();
        player.walk(.2f,0);
        assert(session.active());
        player.side={-19,4006,764};
        player.frame();
        assert(session.finished() && session.time()-arriving<50);
        session.startAfterLoad(held);
        player.newGame();
        session.drop();                                         // called off
        player.walk(1,0);
        assert(!session.active() && !session.finished());

        player.demo=true;                                       // a demo of a run is not a run
        player.newGame();
        player.walk(1,10);
        assert(!session.active());
        player.demo=false;
        player.newGame();
        player.walk(12,20);
    }
    // The game closed during that run. Next time it is the last attempt.
    assert(files(folder,L"recording.tmp")==1);
    {
        Session session(folder);
        assert(files(folder,L"recording.tmp")==0);
        Player player{session};
        session.select(Library::Choice::Last);
        player.newGame();
        player.walk(10,1);
        assert(session.pose("c1a0",p) && std::abs(p.place.x-200)<3);
    }
    for (const wchar_t* name:{L"*.ghl",L"recording.tmp"})
    {
        WIN32_FIND_DATAW found{};
        HANDLE search;
        while ((search=FindFirstFileW((folder+L"\\"+name).c_str(),&found))!=INVALID_HANDLE_VALUE)
        {
            FindClose(search);
            assert(DeleteFileW((folder+L"\\"+found.cFileName).c_str()));
        }
    }
    RemoveDirectoryW(folder.c_str());
    RemoveDirectoryW(folder.substr(0,folder.size()-5).c_str());
}

static int calls;
static void first() { calls+=1; }
static void second() { calls+=100; }
static FrameHook::Function chained;
static void ours() { chained(); calls+=10; }

static void testHook()
{
    // The same shape as HUD_CreateEntities: call, then a tail jump.
    auto code=static_cast<BYTE*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
    assert(code);
    auto link=[&](int at,BYTE op,FrameHook::Function to) {
        code[at]=op;
        const LONG distance=LONG(reinterpret_cast<uintptr_t>(to)-reinterpret_cast<uintptr_t>(code+at+5));
        memcpy(code+at+1,&distance,4);
    };
    link(0,0xE8,first);
    link(5,0xE9,second);
    const auto run=reinterpret_cast<FrameHook::Function>(code);
    run();
    assert(calls==101);
    assert(FrameHook::install(code,ours,chained) && chained==first && !FrameHook::install(code,ours,chained));
    calls=0;
    run();
    assert(calls==111);
    assert(chained==first && !FrameHook::install(nullptr,ours,chained));
    VirtualFree(code,0,MEM_RELEASE);
}

// With the path of the real client.dll, check the build and the hooked code.
static void testClient(const char* path)
{
    const HMODULE client=LoadLibraryExA(path,nullptr,DONT_RESOLVE_DLL_REFERENCES);
    assert(client && FrameHook::supported(client));
    assert(!FrameHook::engine(client).table);                   // empty until the engine fills it
    FrameHook::Function before{};
    for (const auto& site:{FrameHook::entities,FrameHook::hud,FrameHook::keys})
        assert(FrameHook::install(FrameHook::find(client,site),ours,before) && before);
    FreeLibrary(client);
}

int main(int count,char** values)
{
    testNames();
    testLoads();
    testRun();
    testFair();
    testSession();
    testHook();
    if (count>1) testClient(values[1]);
    printf("Half-Life tests passed%s\n",count>1 ? " with client.dll" : "");
}
