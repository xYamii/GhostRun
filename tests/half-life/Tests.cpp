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
    bool won{}, demo{};
    void frame(float seconds=.01f)
    {
        clock+=seconds;
        wall+=seconds;
        Frame f;
        f.map=map;
        f.clock=clock;
        f.wall=wall;
        f.pose.place={x,0,0};
        f.won=won;
        f.demo=demo;
        session.update(f);
    }
    void walk(float seconds,float speed) { for (int i=0;i<int(seconds*100+.5f);++i) { x+=speed*.01f; frame(); } }
    void go(const char* to,float at,float loading) { map=to; x=at; wall+=loading; frame(); }
    void newGame() { map="c1a0"; clock=1; x=0; wall+=2; frame(); }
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
    for (const auto& site:{FrameHook::entities,FrameHook::hud})
        assert(FrameHook::install(FrameHook::find(client,site),ours,before) && before);
    FreeLibrary(client);
}

int main(int count,char** values)
{
    testNames();
    testLoads();
    testRun();
    testSession();
    testHook();
    if (count>1) testClient(values[1]);
    printf("Half-Life tests passed%s\n",count>1 ? " with client.dll" : "");
}
