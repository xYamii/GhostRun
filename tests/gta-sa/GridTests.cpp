#include "Live.h"
#include "PauseMenu.h"
#include <cassert>
#include <filesystem>
#include <process.h>
using namespace ghost;
// Standalone x86 test only. Place the game's data addresses in our own
// zero-filled storage. Never call GTA functions or attach to a running game.
BYTE storage[12*1024*1024];
static lan::Live game;
static Overlay overlay;
static Replay replay;

struct TestWeapons
{
    inline static int requests{},grants{};
    static bool available() { return true; }
    static BYTE& status(int model) { return *reinterpret_cast<BYTE*>(0x8E4CD0+20*model); }
    static void request(int model) { ++requests; status(model)=2; }
    static WeaponSlot& slot(uintptr_t ped,int id)
    {
        return *reinterpret_cast<WeaponSlot*>(ped+0x5A0+id*0x1C);
    }
    static int give(uintptr_t ped,int type,unsigned ammo)
    {
        ++grants;
        if (type==detonator.type)
        {
            assert(status(detonator.model)==1);
            slot(ped,12)={40,0,1,ammo};
            return 12;
        }
        for (auto& w:weapons)
            if (w.type==type)
            {
                assert(status(w.model)==1);
                auto& s=slot(ped,w.slot);
                s.type=w.type;
                s.total+=ammo;
                s.clip=s.total;
                return w.slot;
            }
        return -1;
    }
    static void setAmmo(uintptr_t ped,int type,unsigned ammo)
    {
        for (auto& w:weapons)
            if (w.type==type)
            {
                auto& s=slot(ped,w.slot);
                s.total=ammo;
                s.clip=(std::min)(s.clip,s.total);
            }
    }
};

static void testGestureGuards()
{
    Sample player{};
    auto& mission=*reinterpret_cast<int*>(0xA49960+4*409);
    auto& fade=*reinterpret_cast<float*>(0xB6FC24);
    auto& controls=*reinterpret_cast<WORD*>(0xB73566);
    assert(!freeToGesture(player));
    player.health=100;
    assert(freeToGesture(player));
    player.riding=true;
    assert(!freeToGesture(player));
    player.riding=false;
    mission=1;
    assert(!freeToGesture(player));
    mission=0;
    fade=1;
    assert(!freeToGesture(player));
    fade=0;
    controls=1;
    assert(!freeToGesture(player));
    controls=0;
    assert(freeToGesture(player));
    // The test process has no GTA animation manager.
    assert(!GestureCalls::available() && !GestureCalls::playPed(0,gestures[0].id));
}

struct TestGestures
{
    inline static bool known=true,exists=true;
    inline static int requests{},model{},ped{},blends{},owner{};
    static bool available() { return known; }
    static void request(int id) { ++requests; model=id; }
    static uintptr_t playPed(uintptr_t,int id) { ped=id; return 1; }
    static uintptr_t find(const char* clip,uintptr_t block)
    {
        static int hierarchy[4];
        assert(!strcmp(clip,"Laugh_01") && block==0xB5D4A0+32*7);
        hierarchy[3]=owner;
        return exists ? uintptr_t(hierarchy) : 0;
    }
    static uintptr_t blend(uintptr_t,uintptr_t) { ++blends; return 2; }
    inline static int loops{},stops{};
    inline static bool alive=true;
    static uintptr_t hierarchy(uintptr_t association) { return association*16; }
    static uintptr_t playing(uintptr_t,uintptr_t clip) { return alive ? clip/16 : 0; }
    static void loop(uintptr_t) { ++loops; }
    static void stop(uintptr_t) { ++stops; }
};

static void testGestureStreaming()
{
    using T=TestGestures;
    using P=GesturePlayer;
    constexpr int laugh=18;
    auto& blocks=*reinterpret_cast<int*>(0xB4EA30);
    auto* block=reinterpret_cast<char*>(0xB5D4A0+32*7);
    auto& state=*reinterpret_cast<BYTE*>(0x8E4CD0+20*(P::firstBlock+7));
    blocks=10;
    strcpy_s(block,16,"rapping");
    T::owner=7;
    P player;
    auto step=[&](DWORD now,bool allowed=true,uintptr_t ped=1) { return player.update<T>(ped,allowed,now); };
    assert(!strcmp(gestures[laugh].block,"RAPPING") && step(0)==P::Idle);
    // PED clips play at once and never touch streaming.
    player.select(0,1,0);
    assert(step(0)==P::Played && T::ped==gestures[0].id && !T::requests && !player.waiting());
    // Request once, then wait for both the streamer and the block itself.
    player.select(laugh,1,100);
    assert(step(100)==P::Waiting && step(150)==P::Waiting && T::requests==1 && T::model==25582);
    state=2;
    assert(step(200)==P::Waiting);
    state=1;
    assert(step(250)==P::Waiting && !T::blends);
    block[16]=1;
    assert(step(300)==P::Played && T::blends==1 && step(301)==P::Idle);
    // Loaded already: no request.
    player.select(laugh,1,400);
    assert(step(400)==P::Played && T::requests==1 && T::blends==2);
    // A clip that is missing or belongs to another block is refused.
    T::exists=false;
    player.select(laugh,1,500);
    assert(step(500)==P::Failed);
    T::exists=true;
    T::owner=6;
    player.select(laugh,1,500);
    assert(step(500)==P::Failed && T::blends==2);
    T::owner=7;
    // Timeout, a newer choice, lost control, another player.
    state=0;
    player.select(laugh,1,1000);
    assert(step(3999)==P::Waiting && step(4000)==P::Failed && !player.waiting());
    player.select(laugh,1,5000);
    assert(step(5000)==P::Waiting);
    player.select(1,1,5010);
    assert(step(5010)==P::Played && T::ped==gestures[1].id && T::blends==2);
    player.select(laugh,1,6000);
    assert(step(6000,false)==P::Idle && !player.waiting());
    player.select(laugh,1,6000);
    assert(step(6000,true,2)==P::Idle && !player.waiting());
    // Unknown executable, absent block or a corrupt count.
    T::known=false;
    player.select(laugh,1,7000);
    assert(step(7000)==P::Failed);
    T::known=true;
    block[0]='x';
    player.select(laugh,1,7000);
    assert(step(7000)==P::Failed);
    blocks=5000;
    player.select(laugh,1,7000);
    assert(step(7000)==P::Failed);
    player.select(GestureWheel::total,1,7000);
    assert(!player.waiting());
    // Loops: repeat until stopped once, by F7 or by losing control.
    {
        const int dance=int(std::find_if(std::begin(gestures),std::end(gestures),
            [](const Gesture& g) { return g.flags&Loop; })-std::begin(gestures));
        assert(dance<GestureWheel::total && !T::loops && !T::stops);
        P loop;
        loop.ped=1;
        loop.active=dance;
        loop.clip=32;
        loop.track<T>(1,true,false);
        assert(loop.looping() && !T::stops);
        loop.track<T>(1,true,true);
        loop.track<T>(1,true,true);
        assert(!loop.looping() && loop.active==dance && T::stops==1);
        T::alive=false;
        loop.track<T>(1,true,false);
        assert(loop.active<0);
        T::alive=true;
        loop.active=dance;
        loop.stopping=false;
        loop.track<T>(1,false,false);
        assert(T::stops==2);
        loop.track<T>(2,true,false);
        assert(loop.active<0);
        // A one-shot gesture is never cut short.
        loop.select(0,1,0);
        assert(loop.update<T>(1,true,0)==P::Played && loop.active==0 && !loop.looping() && !T::loops);
        loop.track<T>(1,true,true);
        assert(T::stops==2 && loop.active==0);
        // The game's structures: walk the list, loop, then fade out.
        alignas(4) BYTE associations[2][0x40]{};
        GestureCalls::loop(uintptr_t(associations[0]));
        auto& flags=*reinterpret_cast<WORD*>(associations[0]+0x2E);
        assert(flags==2);
        flags=0x18;
        GestureCalls::loop(uintptr_t(associations[0]));
        assert(flags==0x12);
        GestureCalls::stop(uintptr_t(associations[0]));
        assert(flags==0x16 && *reinterpret_cast<float*>(associations[0]+0x1C)==-4.f);
    }
    blocks=0;
    memset(block,0,32);
    puts("Streamed gestures: load, reuse, timeout, replacement and cancel passed");
}

static void testChallenges()
{
    auto* script=reinterpret_cast<BYTE*>(0xA8B430);
    auto* globals=reinterpret_cast<int*>(0xA49960);
    auto* locals=reinterpret_cast<int*>(0xA48960);
    auto thread=[&](const char* name) {
        memset(script,0,0xE0);
        strcpy_s(reinterpret_cast<char*>(script+8),8,name);
        if (*name) script[0xC4]=script[0xDC]=1;
    };
    for (BYTE goal:{challenge::BMX,challenge::NRG})
    {
        const Segment plan{42,goal,0,Challenges};
        const Route route(plan);
        const int total=goal==challenge::BMX ? 19 : 18;
        auto& passed=globals[goal==challenge::BMX ? 2795 : 2796];
        assert(plan.valid() && route.count==unsigned(total) && route.autoFinish && !route.allowsManual());
        MissionTracker tracker;
        auto tick=[&](DWORD ms,DWORD id=1) { return tracker.tick(ms,id,plan,route,ms,true,false,true); };
        assert(!tick(0).completed);
        thread("stunt");
        globals[726]=2-goal;
        locals[58]=1;
        locals[187]=total;
        locals[59]=3;
        assert(!tick(50).active); // Other bike.
        globals[726]=goal-1;
        locals[187]=37-total;
        assert(!tick(100).active); // Wrong layout.
        locals[187]=total;
        locals[58]=0;
        assert(!tick(150).active); // Intro.
        locals[58]=1;
        auto partial=tick(200);
        assert(partial.active && partial.completed==3 && partial.split==200);
        thread("");
        auto failed=tick(250);
        assert(failed.valid() && !failed.completed && !failed.active && failed.failures==1 && !failed.manual);
        SplitLog splits;
        DWORD best{};
        splits.record(1,0,partial,partial.failures);
        splits.record(1,1,{230,3});
        assert(splits.best(1,3,best) && best==200);
        splits.record(1,0,failed,failed.failures);
        assert(splits.best(1,3,best) && best==230);
        thread("STUNT");
        locals[59]=total-1;
        assert(tick(300).completed==total-1);
        thread("");
        passed=1;
        locals[59]=0; // Even if cleanup clears the locals, the first win survives.
        assert(tick(350).completed==total && tick(400).split==350);
        locals[59]=total;
        assert(!tick(450,2).completed); // Old finish and stale locals.
        thread("STUNT");
        locals[59]=4;
        assert(tick(500,2).completed==4);
        tracker.retry(525);
        assert(!tracker.current().completed && tracker.current().failures==1);
        thread("");
        locals[59]=total;
        assert(!tick(550,2).completed);
        thread("STUNT");
        locals[59]=total-1;
        assert(tick(600,2).active);
        locals[59]=total;
        thread("");
        auto repeat=tick(650,2);
        assert(repeat.completed==total && !repeat.manual && repeat.split==650);
        passed=globals[726]=locals[58]=locals[59]=locals[187]=0;
    }
    for (BYTE goal:{challenge::Chiliad,challenge::ChiliadSeries})
    {
        Segment plan{42,goal,0,Challenges};
        const Route route(plan);
        MissionTracker tracker;
        DWORD now=0;
        auto tick=[&](int next,bool active) {
            thread(active ? "MTBIKER" : "");
            globals[1799]=next;
            now+=50;
            return tracker.tick(now,1,plan,route,now,true,false);
        };
        assert(!tick(2,false).completed && !tick(3,false).completed);
        assert(!tick(3,true).active && !tick(1,false).completed);
        locals[92]=6; locals[700]=19; locals[756]=7; locals[757]=4;
        locals[745]=9; locals[749]=0;
        assert(tick(1,true).active && tracker.currentSub().total==19 && !tracker.currentSub().done);
        locals[756]=8; locals[749]=5;
        assert(!tick(1,true).completed && tracker.currentSub().done==5);
        locals[757]=6;
        assert(tick(1,true).active && !tracker.currentSub().total);
        locals[757]=4;
        assert(tick(1,false).failures==1 && !tracker.currentSub().total);
        locals[92]=locals[700]=locals[756]=locals[757]=locals[745]=locals[749]=0;
        assert(tick(1,true).active && tick(2,true).completed==1);
        if (goal==challenge::ChiliadSeries)
        {
            assert(!tick(2,true).active && tick(2,false).failures==1);
            tracker.retry(now);
            assert(!tick(1,true).active && tick(2,false).completed==1);
            assert(tick(2,true).active && tick(3,false).completed==2);
            assert(tick(3,true).active && tick(1,false).completed==3);
        }
        assert(tracker.current().completed==route.count && tracker.current().split==now);
    }
    for (BYTE goal : {challenge::Chiliad,challenge::Birdseye,challenge::Cobra})
    {
        Segment single{42,goal,0,Challenges};
        const Route route(single);
        const int expected=goal-challenge::Chiliad+1;
        assert(route.count==1 && route.steps[0]==challenge::course(expected));
        MissionTracker tracker;
        tracker.begin(1,single,route);
        tracker.ingest(route,{"",true,{},expected},50);
        tracker.ingest(route,{"",false,{},expected%3+1},100);
        assert(tracker.current().completed==1 && tracker.current().split==100);
    }
    // Stock MTBIKER only reads the course after its first two WAIT sites.
    constexpr BYTE branch[]={0x38,0,2,0x1C,0x1C,4,1};
    auto* test=reinterpret_cast<BYTE*>(0xA7A6A0+564);
    auto& ip=*reinterpret_cast<DWORD*>(script+0x14);
    int& course=globals[1799];
    course=1;
    thread("MTBIKER");
    ip=0xA7A6A0+103;
    selectChiliadCourse(3);
    assert(course==1); // Unknown mission layout.
    memcpy(test,branch,sizeof(branch));
    ip=0xA7A6A0+6312;
    selectChiliadCourse(3);
    assert(course==1); // Never replace a race in progress.
    thread("STUNT");
    ip=0xA7A6A0+103;
    selectChiliadCourse(3);
    assert(course==1);
    thread("MTBIKER");
    ip=0xA7A6A0+154;
    selectChiliadCourse(3);
    assert(course==3);
    Segment custom{42,challenge::ChiliadCustom,0,Challenges};
    custom.order=Segment::playlist({2,1,0});
    Route order(custom);
    assert(order.count==3 && order.steps[0]==challenge::course(3) && order.steps[2]==challenge::course(1));
    MissionTracker customTracker;
    DWORD now=0;
    auto sampleCourse=[&](int next,bool active) {
        thread(active ? "MTBIKER" : "");
        course=next;
        now+=50;
        return customTracker.tick(now,1,custom,order,now,true,false);
    };
    assert(!sampleCourse(2,true).active && !sampleCourse(3,false).completed);
    assert(sampleCourse(3,true).active && sampleCourse(3,false).failures==1);
    assert(sampleCourse(3,true).active && sampleCourse(1,false).completed==1);
    customTracker.retry(now);
    assert(!sampleCourse(1,true).active && sampleCourse(2,true).active);
    assert(sampleCourse(3,false).completed==2);
    assert(sampleCourse(1,true).active && sampleCourse(2,false).completed==3);
    memset(test,0,sizeof(branch));
    course=0;
    puts("BMX and NRG rings, retries, repeat wins and Chiliad course rotation passed");
}

static void testHotdogs()
{
    auto* pool=reinterpret_cast<BYTE*>(0xA8B430);
    auto& player=*reinterpret_cast<BYTE**>(0xB7CD98);
    auto* const before=player;
    alignas(4) BYTE ped[0x800]{};
    *reinterpret_cast<float*>(ped+0x540)=100.f;
    player=ped;
    auto stand=[&](float x,float y) {
        *reinterpret_cast<float*>(ped+4)=x;
        *reinterpret_cast<float*>(ped+8)=y;
    };
    // Streamed scripts: active, never flagged as a mission at +0xDC.
    auto vendor=[&](int slot,const char* name,int state) {
        auto* raw=pool+0xE0*slot;
        memset(raw,0,0xE0);
        strcpy_s(reinterpret_cast<char*>(raw+8),8,name);
        reinterpret_cast<int*>(raw+0x3C)[!strcmp(name,"HOTDOGV") ? 2 : 1]=state;
        raw[0xC4]=1;
    };
    const auto plan=Segment::fresh(AllHotdogs);
    const Route route(plan);
    assert(plan.valid() && route.count==20 && route.autoFinish && !route.allowsManual());
    MissionTracker tracker;
    DWORD now=0,id=1;
    auto tick=[&] { now+=50; return tracker.tick(now,id,plan,route,now,true,false,true); };
    auto idle=[&] { vendor(3,"FODVEND",1); vendor(90,"HOTDOGV",0); };
    idle();
    stand(hotdogVendors[0].x,hotdogVendors[0].y);
    assert(!tick().completed);                  // Beside a stand, nothing bought.
    vendor(90,"HOTDOGV",1);
    assert(!tick().completed);                  // A van purchase is not this stand.
    idle();
    vendor(3,"FODVEND",2);
    stand(-2151.8f,-435.6f);
    assert(!tick().completed);                  // Noodles by Corvin Stadium.
    stand(2125.1f,1442.1f);
    assert(!tick().completed);                  // Ice cream on the Strip.
    for (unsigned n=0;n<20;++n)
    {
        const unsigned i=(n*7)%20;              // Any order.
        const bool van=i>=hotdogStands;
        idle();
        assert(tick().completed==n);
        stand(hotdogVendors[i].x+(van ? 2.f : 1.f),hotdogVendors[i].y-1.f);
        assert(tick().completed==n);
        vendor(van ? 90 : 3,van ? "HOTDOGV" : "FODVEND",van ? 1 : 2);
        auto p=tick();
        const auto at=now;
        assert(p.completed==n+1 && p.split==at && !p.manual && !p.failures);
        assert(tick().completed==n+1 && tracker.current().split==at);
        idle();
        assert(tick().completed==n+1);
        vendor(van ? 90 : 3,van ? "HOTDOGV" : "FODVEND",van ? 1 : 2);
        p=tick();                               // A second helping adds nothing.
        assert(p.completed==n+1 && p.split==at);
        if (n==9)
        {
            tracker.retry(now);
            assert(tick().completed==10);
        }
    }
    idle();
    ++id;
    assert(!tick().completed);
    memset(pool+0xE0*3,0,0xE0);
    memset(pool+0xE0*90,0,0xE0);
    player=before;
    puts("All 20 hotdogs in any order, repeat purchases, noodles and ice cream passed");
}

static void testSchools()
{
    auto* script=reinterpret_cast<BYTE*>(0xA8B430);
    auto* globals=reinterpret_cast<int*>(0xA49960);
    struct Test { BYTE goal; int unlock,selection; std::initializer_list<int> stages; };
    for (const Test& test:{
        Test{28,53,247,{1,2,4,5,7,9,10,11,13,14,15,16}},
        Test{29,2162,247,{1,2,3,4,5,6}},
        Test{30,1962,8189,{1,2,3,4,5}},
        Test{31,1952,1953,{1,2,4,6,7,8,9,10,11,12}}})
    {
        const Segment plan{59,test.goal,0,RaceWin};
        const Route route(plan);
        assert(route.showSplits() && route.count==test.stages.size());
        auto& passed=globals[route.event->flag];
        auto& unlocked=globals[test.unlock];
        auto& selected=globals[test.selection];
        DWORD now=0;
        MissionTracker tracker;
        auto tick=[&](DWORD epoch=1,bool manual=false){
            now+=50;
            return tracker.tick(now,epoch,plan,route,now,true,false,manual);
        };
        passed=selected=unlocked=0;
        memset(script,0,0xE0);
        assert(!tick().completed);
        strcpy_s(reinterpret_cast<char*>(script+8),8,route.event->thread);
        script[0xC4]=script[0xDC]=1;
        BYTE done=0;
        for (int id:test.stages)
        {
            unlocked=selected=id;
            const auto p=tick();
            assert(p.active && p.completed==done && p.split==(done ? now : 0));
            assert(tracker.currentTest()==done+1 && route.canFinish(done));
            if (done && test.stages.begin()[done-1]==id-2)
            {
                selected=id-1;
                assert(tick().split==p.split && tracker.currentTest()==done+1);
            }
            selected=1;
            assert(tick().split==p.split && tracker.currentTest()==1);
            assert(tracker.current().completed==done);
            ++done;
        }
        assert(!tracker.current().manual && tracker.current().completed==route.count-1);
        passed=1;
        const auto finish=tick();
        assert(finish.completed==route.count && finish.split==now && !finish.active && !route.canFinish(done));
        assert(!tick(2).completed && !tick(2).completed); // Already passed in the save.
        passed=0;
        unlocked=selected=2;
        assert(!tick(3).completed && !tick(3).completed); // No splits for existing unlocks.
        unlocked=selected=test.stages.begin()[2];
        assert(tick(3).completed==2);
        tracker.retry(now);
        unlocked=selected=1;
        assert(tick(3).completed==2 && tracker.currentTest()==1);
        assert(tick(3,true).manual && tracker.current().completed==route.count);
        passed=unlocked=selected=0;
        memset(script,0,0xE0);
    }
    puts("School unlocks, direction variants, replay selection and final passes passed");
}

static void testActivityReads()
{
    auto script=reinterpret_cast<BYTE*>(0xA8B430);
    auto stats=reinterpret_cast<int*>(0xB79000);
    auto globals=reinterpret_cast<int*>(0xA49960);
    auto& tags=*reinterpret_cast<int*>(0xA9AD74);
    Observation obs{};
    stats[150-120]=32;
    stats[161-120]=11;
    assert(observeGoal(Taxi,obs) && obs.value==32);
    assert(observeGoal(Trucking,obs) && obs.value==11);
    for (auto id:{Paramedic,Firefighter,Vigilante})
    {
        auto& passed=globals[id==Paramedic ? 1487 : id==Vigilante ? 1488 : 1489];
        auto& level=stats[(id==Paramedic ? 158 : id==Vigilante ? 157 : 159)-120];
        level=3;
        assert(observeGoal(id,obs) && obs.value==3);
        level=12;
        passed=id==Firefighter ? 1 : 0;
        assert(observeGoal(id,obs) && obs.value==11);
        ++passed;
        assert(observeGoal(id,obs) && obs.value==12);
        passed=level=0;
    }
    strcpy_s(reinterpret_cast<char*>(script+8),8,"BCOUR");
    script[0xC4]=script[0xDC]=1;
    globals[1993]=globals[1994]=1;
    auto locals=reinterpret_cast<int*>(0xA48960);
    obs.active=true;
    locals[37]=locals[88]=globals[8227]=5;
    locals[46]=locals[89]=2;
    locals[51]=4;
    globals[8223]=12;
    for (auto id:{Paramedic,Firefighter,Vigilante})
        assert(observeGoal(id,obs) && obs.sub.done==2 && obs.sub.total==5);
    locals[37]=locals[88]=globals[8227]=locals[46]=locals[89]=locals[51]=globals[8223]=0;
    locals[746]=9; locals[756]=6; locals[757]=2;
    locals[760]=locals[761]=locals[762]=3;
    for (int other:{2,3})
    {
        locals[872]=other;
        assert(observe(activities[Courier],obs) && obs.active && observeGoal(Courier,obs) && !obs.value && !obs.sub.total);
    }
    for (const BYTE city : {CourierSF,CourierLV})
    {
        const bool sf=city==CourierSF;
        int& flag=globals[sf ? 1994 : 1993];
        flag=0;
        locals[760]=1;
        locals[762]=2;
        locals[872]=sf ? 3 : 2;
        assert(observeGoal(city,obs) && !obs.value);
        locals[872]=sf ? 2 : 3;
        locals[756]=sf ? 4 : 5;
        assert(observeGoal(city,obs) && obs.value==(sf ? 1 : 2));
        assert(obs.sub.done==2 && obs.sub.total==locals[756]);
        flag=1;
        assert(observeGoal(city,obs) && obs.value==4);
    }
    locals[872]=1;
    Segment courier{2,4,0,Courier};
    courier.last=2;
    MissionTracker deliveries;
    locals[761]=1;
    locals[756]=4;
    assert(deliveries.tick(0,1,courier,Route(courier),0,true,false).completed==1);
    assert(deliveries.currentSub().done==2 && deliveries.currentSub().total==4);
    locals[746]=20; locals[757]=4;
    assert(deliveries.tick(25,1,courier,Route(courier),25,true,false).completed==1 && deliveries.currentSub().done==4);
    locals[746]=locals[756]=locals[757]=0;
    locals[761]=2;
    assert(deliveries.tick(50,1,courier,Route(courier),50,true,false).completed==2);
    locals[761]=4;
    assert(observeGoal(Courier,obs) && obs.value==3);
    obs.active=false;
    assert(observeGoal(Courier,obs) && !obs.value);
    locals[760]=locals[761]=locals[762]=locals[872]=0;
    memset(script,0,0xE0);
    globals[1992]=1;
    assert(observe(activities[Courier],obs) && !obs.active && observeGoal(Courier,obs) && obs.value==4);
    globals[1992]=globals[1993]=globals[1994]=0;
    stats[144-120]=70;
    stats[145-120]=68;
    MissionTracker jumps;
    const auto stunts=Segment::fresh(UniqueStunts);
    const Route stuntRoute(stunts);
    assert(stuntRoute.count==70 && jumps.tick(0,1,stunts,stuntRoute,0,true,false).completed==68);
    assert(jumps.currentSub().done==70 && jumps.currentSub().total==70);
    stats[145-120]=69;
    assert(jumps.tick(50,1,stunts,stuntRoute,50,true,false).completed==stuntRoute.count);
    stats[144-120]=69;
    auto pending=jumps.tick(100,2,stunts,stuntRoute,0,true,false,true);
    assert(pending.completed==69 && !pending.manual);
    auto landings=stunts;
    landings.last=69;
    MissionTracker practiceJumps;
    assert(practiceJumps.tick(100,1,landings,Route(landings),0,true,false).completed==Route(landings).count);
    stats[144-120]=70;
    auto finished=jumps.tick(150,2,stunts,stuntRoute,50,true,false);
    assert(finished.completed==70 && finished.split==50);
    stats[145-120]=70;
    assert(observeGoal(UniqueStunts,obs) && obs.value==70);
    stats[144-120]=69;
    assert(!observeGoal(UniqueStunts,obs));
    stats[144-120]=71;
    assert(!observeGoal(UniqueStunts,obs));
    {
        BYTE entries[70][0x44]{},flags[70]{};
        struct Pool { BYTE* objects; BYTE* flags; int size; } pool{entries[0],flags,70};
        auto& address=*reinterpret_cast<Pool**>(0xA9A888);
        address=&pool;
        for (int i=0;i<70;++i) entries[i][0x40]=entries[i][0x41]=BYTE(i<69);
        stats[144-120]=stats[145-120]=69;
        assert(jumps.tick(300,3,stunts,stuntRoute,0,true,false).completed==69);
        assert(jumps.currentSub().done==69);
        entries[69][0x41]=1;
        flags[10]=0x80;
        assert(jumps.tick(350,3,stunts,stuntRoute,50,true,false).completed==69);
        flags[10]=0;
        assert(jumps.tick(400,3,stunts,stuntRoute,100,true,false).completed==70);
        assert(jumps.current().split==100);
        stats[144-120]=70;
        stats[145-120]=68;
        assert(observeGoal(UniqueStunts,obs) && obs.value==70);
        address=nullptr;
    }
    puts("Unique stunts require 69 successful landings and all 70 discoveries in either order");
    tags=99;
    stats[231-120]=stats[241-120]=stats[243-120]=50;
    const auto plan=Segment::fresh(AllCollectibles);
    const Route route(plan);
    MissionTracker tracker;
    assert(tracker.tick(0,1,plan,route,0,true,false).completed==249);
    stats[231-120]=51;
    assert(!observeGoal(AllCollectibles,obs));
    stats[231-120]=50;
    ++tags;
    auto done=tracker.tick(50,1,plan,route,50,true,false);
    assert(done.valid() && done.completed==250 && done.split==50);
    Board board;
    board.route=route;
    SplitLog log;
    log.record(1,0,done);
    board.add(0,done,false);
    board.compare(log,1);
    board.rank();
    assert(board.count==1 && board.rows[0].gap==0 && board.finish[0]);
    tags=stats[231-120]=stats[241-120]=stats[243-120]=0;
    stats[144-120]=stats[145-120]=stats[150-120]=stats[161-120]=0;
    assert(!tracker.tick(100,2,plan,route,0,true,false).completed);
    puts("New Game counters, 250 collectibles, emergency completions and LS-only courier passed");
}

// The room file loads on a worker thread. Cancelling drops the job.
// Race tournaments (static evidence):
static void testStadiumStarts()
{
    using namespace tournament;
    Segment plan{2,24,0,RaceWin};
    plan.source=packSource;
    packs::Reader reader;
    assert(reader.open(L"RaceStarts.grpack"));
    plan.hash=reader.records[0].hash;
    auto& day=*reinterpret_cast<BYTE*>(0xB7014E);
    auto* stats=reinterpret_cast<int*>(0xB79000);
    int& drive=stats[160-120];
    int& bike=stats[229-120];
    day=6;
    drive=0;
    bike=125;
    auto place=[](Marker m){return m.x!=0;};
    assert(applyPracticeStart(practiceStart(plan),place) && drive==200 && bike==125 && day==6);
    plan.last=25;
    assert(!applyPracticeStart(practiceStart(plan),[](Marker){return false;}));
    assert(day==6 && bike==125);
    assert(applyPracticeStart(practiceStart(plan),place) && day==2 && bike==200);
    bike=650;
    assert(applyPracticeStart(practiceStart(plan),place) && bike==650);
    plan.last=26;
    assert(applyPracticeStart(practiceStart(plan),place) && day==3);
    plan.last=27;
    assert(applyPracticeStart(practiceStart(plan),place) && day==3);
    drive=bike=day=0;
    plan.activity=Trucking;
    plan.last=3;
    plan.settings.truckOffset=5;
    auto& completed=*reinterpret_cast<int*>(0xA49960+4*8159);
    assert(!applyPracticeStart(practiceStart(plan),[](Marker){return false;}) && !completed);
    for (unsigned i=0;i<3;++i)
    {
        assert(applyPracticeStart(practiceStart(plan,i!=0,i),place));
        assert(completed==5+int(i));
    }
    assert(!practiceStart(plan,true,3).available());
    completed=0;
    plan.settings.truckOffset=0;
    plan.activity=Challenges;
    for (BYTE goal:{challenge::BMX,challenge::NRG})
    {
        plan.last=goal;
        plan.hash=reader.records[goal+1].hash;
        assert(practiceStart(plan).resetCamera && practiceStart(plan,true).resetCamera);
        plan.hash[0]^=1;
        assert(!practiceStart(plan).available());
    }
    puts("Stadium practice markers, weekday and minimum skills passed");
}

// CPRACE's L49 finish for the selected course only, once per attempt.
static void testTournamentReads()
{
    auto script=reinterpret_cast<BYTE*>(0xA8B430);
    auto globals=reinterpret_cast<int*>(0xA49960);
    auto locals=reinterpret_cast<int*>(0xA48960);
    const auto plan=Segment::tournamentFrom(Segment{2,1},Segment::playlist({1,22}));
    const Route road(plan,0), air(plan,1);
    assert(routeCourse(road)==1 && routeCourse(air)==22);
    Observation obs{};
    assert(observeTournament(1,obs) && !obs.active && obs.value==-1);
    strcpy_s(reinterpret_cast<char*>(script+8),8,"CPRACE");
    script[0xC4]=script[0xDC]=1;
    globals[121]=1; globals[2209]=0; globals[352]=1; locals[49]=5;
    assert(observeTournament(1,obs) && obs.active && obs.value==5);
    // Another course, venue or a non-tournament caller is not this attempt.
    globals[352]=2;
    assert(observeTournament(1,obs) && !obs.active && obs.value==-1);
    globals[352]=1; globals[2209]=1;
    assert(observeTournament(1,obs) && !obs.active);
    globals[2209]=0; globals[121]=0;
    assert(observeTournament(1,obs) && !obs.active);
    globals[121]=1;

    MissionTracker any;
    const Segment openRace{2,1,0,RaceWin};
    globals[2209]=3;
    globals[352]=24;
    locals[49]=1;
    any.tick(100,2,openRace,Route(openRace),0,true,false);
    assert(any.lastCourse()<0);
    locals[49]=11;
    any.tick(150,2,openRace,Route(openRace),50,true,false);
    any.retry(200);
    assert(any.lastCourse()==24);
    globals[2209]=0;
    globals[352]=1;
    MissionTracker t;
    DWORD now=1000;
    auto tick=[&](int state,LONG elapsed,bool manual=false) {
        locals[49]=state;
        now+=50;
        return t.tick(now,7,plan,road,elapsed,true,false,manual);
    };
    // A results screen left over from before this attempt never counts.
    assert(!tick(14,0).completed);
    assert(!tick(7,10).completed && tick(7,20).active);
    locals[256]=6; locals[442]=3; locals[250]=11; locals[224]=1;
    locals[257]=9; locals[260]=2;
    assert(!tick(11,100).completed && t.currentSub().done==2 && t.currentSub().total==11);
    locals[260]=12;
    assert(tick(12,150).active && !t.currentSub().total);
    locals[250]=8; locals[224]=12; locals[260]=1; locals[276]=2;
    assert(tick(12,175).active && t.currentSub().done==17 && t.currentSub().total==96);
    t.retry(180);
    assert(!t.currentSub().total);
    locals[256]=locals[442]=locals[250]=locals[224]=locals[257]=locals[260]=locals[276]=0;
    // Manual finish is never offered for a race list leg.
    assert(!tick(12,200,true).manual);
    // Repeat wins and lower places reach 13 the same way: no global needed.
    // Without a native start time the shared clock scores the leg.
    globals[2301]=1;
    auto done=tick(13,4321);
    assert(done.completed==1 && done.split==4321 && !done.manual);
    assert(tick(14,5000).split==4321);
    // With L206 the native race time scores it, as in the live air run:
    // game time 10813012 - L206 10615123 = 197889 ms.
    auto& clock=*reinterpret_cast<int*>(0xB7CB84);
    MissionTracker timed;
    locals[206]=10615123;
    clock=10615200; locals[49]=12; timed.tick(now+=50,11,plan,road,100,true,false);
    Observation racing{};
    assert(observeTournament(1,racing) && racing.raceMs==77);
    clock=10813012; locals[49]=13;
    assert(timed.tick(now+=50,11,plan,road,200500,true,false).split==197889);
    locals[206]=clock=0;
    // Missing the one-tick crossing still finishes at results.
    MissionTracker late;
    locals[49]=11; late.tick(now+=50,8,plan,road,100,true,false);
    locals[49]=14;
    assert(late.tick(now+=50,8,plan,road,180,true,false).completed==1);
    // A wreck or abort ends CPRACE without 13: a failure, never a finish.
    MissionTracker wreck;
    locals[49]=11; wreck.tick(now+=50,9,plan,road,100,true,false);
    script[0xC4]=0;
    auto failed=wreck.tick(now+=50,9,plan,road,150,true,false);
    assert(!failed.completed && failed.failures==1);
    // A local retry forgets the racing state seen before the reload.
    script[0xC4]=1;
    locals[49]=11; wreck.tick(now+=50,9,plan,road,200,true,false);
    wreck.retry(220);
    locals[49]=13;
    assert(!wreck.tick(now+=50,9,plan,road,240,true,false).completed);
    for (BYTE goal : {BYTE(2),BYTE(24),BYTE(25)})
    {
        const Segment named{2,goal,0,RaceWin};
        Route route(named);
        MissionTracker tracker;
        globals[121]=goal==2;
        globals[352]=route.event->flag-2300;
        auto observeState=[&](int state) {
            locals[49]=state;
            now+=50;
            return tracker.tick(now,10,named,route,now,true,false);
        };
        assert(!observeState(14).completed);
        locals[256]=12; locals[442]=11; locals[268]=3; locals[284]=0;
        locals[250]=goal==2 ? 11 : goal==24 ? 8 : 14;
        locals[224]=goal==2 ? 1 : goal==24 ? 12 : 6;
        assert(observeState(11).active && tracker.currentSub().done==3);
        assert(tracker.currentSub().total==(goal==2 ? 11 : goal==24 ? 96 : 84));
        locals[256]=locals[442]=locals[268]=locals[250]=locals[224]=0;
        script[0xC4]=0;
        assert(observeState(12).failures==1);
        script[0xC4]=1;
        assert(!observeState(13).completed);
        assert(observeState(12).active && observeState(14).completed==1);
    }
    for (BYTE goal : {BYTE(26),BYTE(27)})
    {
        const Segment named{2,goal,0,RaceWin};
        Route route(named);
        MissionTracker tracker;
        strcpy_s(reinterpret_cast<char*>(script+8),8,route.event->thread);
        const bool points=goal==26;
        auto& record=globals[points ? 1804 : 8248];
        auto& score=globals[points ? 8262 : 8247];
        record=points ? 25 : 60000;
        score=points ? 17 : 35750;
        assert(tracker.tick(now+=50,10,named,route,100,true,false).active);
        assert(tracker.currentSub().done==(points ? 17 : 35) && tracker.currentSub().total==(points ? 26 : 60));
        score=points ? 28 : 62000;
        assert(!tracker.tick(now+=50,10,named,route,200,true,false).completed);
        assert(tracker.currentSub().done==tracker.currentSub().total);
        score=record=0;
    }
    strcpy_s(reinterpret_cast<char*>(script+8),8,"CPRACE");
    globals[121]=1;
    // Air course: the same state machine on its own course and venue.
    MissionTracker plane;
    globals[2209]=3; globals[352]=22;
    locals[49]=12; plane.tick(now+=50,10,plan,air,100,true,false);
    locals[49]=13;
    assert(plane.tick(now+=50,10,plan,air,900,true,false).completed==1);
    memset(script,0,0xE0);
    globals[121]=globals[2209]=globals[352]=globals[2301]=locals[49]=0;
    puts("Tournament CPRACE finish reads passed");
}

static void testConfigJob()
{
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH,dir);
    const std::wstring file=std::wstring(dir)+L"GhostRunJobTest-"+std::to_wstring(GetCurrentProcessId())+L".ini";
    const char text[]="[LAN]\r\nHost=127.0.0.1\r\nPort=29570\r\nSlot=1\r\n"
        "Key1=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\r\n";
    HANDLE h=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
    DWORD written{};
    assert(h!=INVALID_HANDLE_VALUE && WriteFile(h,text,DWORD(sizeof(text)-1),&written,nullptr));
    CloseHandle(h);
    auto job=lan::ConfigJob::start(file.c_str());
    for (int i=0;i<500 && !job->finished();++i) Sleep(10);
    assert(job->finished() && job->ok && job->cfg.slot==1 && job->cfg.keys[1][1]==0x11);
    job.reset();
    // A cancelled job: the worker still finishes and frees it.
    auto dropped=lan::ConfigJob::start(file.c_str());
    std::weak_ptr<lan::ConfigJob> watch=dropped;
    dropped.reset();
    for (int i=0;i<500 && !watch.expired();++i) Sleep(10);
    assert(watch.expired());
    auto missing=lan::ConfigJob::start((file+L".none").c_str());
    for (int i=0;i<500 && !missing->finished();++i) Sleep(10);
    assert(missing->finished() && !missing->ok);
    DeleteFileW(file.c_str());
    puts("Room file loads on a worker thread, cancel and failure passed");
}

// The real in-game path through the room commands: Create makes a LAN
// room and hosts it; a second Live joins with the copied code. Both run frame().
static lan::Live hostGame, guestGame;
struct TestClipboard
{
    inline static std::string contents;
    inline static bool busy{};
    static bool read(std::string& text) { text=contents; return !text.empty(); }
    static bool write(const std::string& text) { if (busy) return false; contents=text; return true; }
};
struct TestLobbyStorage
{
    inline static std::wstring slot;
    static bool currentReplay(share::Bytes& bytes)
    {
        return share::readNative((slot+L".host.rep").c_str(),bytes);
    }
    static saves::Result prepare(Segment& plan,saves::Transfer& snapshot)
    {
        assert(plan.source==1);
        snapshot.block=std::make_unique<saves::Block>();
        auto& bytes=*snapshot.block;
        memcpy(bytes.data(),"BLOCK",5);
        DWORD sum='B'+'L'+'O'+'C'+'K';
        memcpy(bytes.data()+saves::size-4,&sum,4);
        assert(saves::digest(bytes,plan.hash));
        return saves::Result::Loaded;
    }
    static saves::Result install(share::Publication& files,const Segment& plan)
    {
        return files.install(slot.c_str(),plan,(slot+L".guest.rep").c_str());
    }
};
struct TestPackHost: TestLobbyStorage
{
    static bool currentReplay(share::Bytes&) { assert(false); return false; }
    static saves::Result install(share::Publication& files,const Segment& plan)
    {
        return files.install(slot.c_str(),plan,(slot+L".host.rep").c_str());
    }
};
static void testRoomCodeInGame(const Sample& viewer,uintptr_t ped)
{
    wchar_t dir[MAX_PATH]{};
    GetModuleFileNameW(nullptr,dir,MAX_PATH);
    *(wcsrchr(dir,L'\\')+1)=0;
    const std::wstring lan=std::wstring(dir)+L"GhostRunLAN.ini", settings=std::wstring(dir)+L"GhostRunSA.ini",
        codeFile=std::wstring(dir)+L"GhostRunRoomCode.txt";
    for (const auto& file:{lan,settings,codeFile})
        assert(GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND);
    auto write=[](const std::wstring& path,const std::string& text) { assert(lan::invite::writeFile(path.c_str(),text)); };
    const int port=40000+int(GetCurrentProcessId()%9000);
    write(settings,"[Player]\r\nName=Jeff\r\n[Host]\r\nAddress=127.0.0.1\r\nPort="+std::to_string(port)+"\r\n");
    const unsigned f8=CmdConnect, join=CmdJoin, create=CmdCreate;
    // A stale room code on the host's clipboard must not matter any more.
    {
        lan::invite::Settings old;
        old.address=L"127.0.0.1";
        lan::invite::Room previous;
        const char* error="";
        assert(lan::invite::create(old,previous,error) && TestClipboard::write(previous.code));
    }
    auto step=[&](lan::Live& g,DWORD t,unsigned keys) {
        g.frame<TestWeapons,TestClipboard>(nullptr,t,keys,viewer,ped,overlay,replay,true);
    };
    auto hosting=[&](DWORD& t) {
        for (const DWORD end=t+5000;t<end && !strstr(hostGame.label(),"HOST");t+=50) { step(hostGame,t,0); Sleep(5); }
        assert(strstr(hostGame.label(),"HOST"));
    };
    step(hostGame,20000,create);
    assert(GetFileAttributesW(lan.c_str())!=INVALID_FILE_ATTRIBUTES);
    assert(strstr(hostGame.raceLabel(),"Room code copied"));
    DWORD t=20050;
    hosting(t);
    TestClipboard::busy=true;
    step(hostGame,t,CmdCopyCode);
    assert(!strcmp(hostGame.context(replay,true,false).copyStatus,"Copy failed"));
    TestClipboard::busy=false;
    step(hostGame,t,CmdCopyCode);
    assert(!strcmp(hostGame.context(replay,true,false).copyStatus,"Copied"));
    // Join on the host with its own fresh code copied: refused.
    step(hostGame,t,join);
    assert(strstr(hostGame.raceLabel(),"Leave the room first"));
    step(hostGame,t+50,f8);
    step(hostGame,t+100,join);
    assert(strstr(hostGame.raceLabel(),"your own room") && !strstr(hostGame.label(),"HOST"));
    step(hostGame,t+150,f8);
    t+=200;
    hosting(t);
    // The guest copies the code (the file holds "Room code: GR2-...").
    char text[512]{};
    HANDLE h=CreateFileW(codeFile.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    DWORD got{};
    assert(h!=INVALID_HANDLE_VALUE && ReadFile(h,text,sizeof(text)-1,&got,nullptr));
    CloseHandle(h);
    assert(TestClipboard::write(text));
    // The guest's PC has its own folder: no host code file, its own name.
    DeleteFileW(codeFile.c_str());
    write(settings,"[Player]\r\nName=Kacper\r\n");
    step(guestGame,t,join);
    for (t+=100;t<35000 && !strstr(guestGame.label(),"JOINED");t+=50)
    {
        step(hostGame,t,0);
        step(guestGame,t,0);
        Sleep(5);
    }
    assert(strstr(guestGame.label(),"JOINED") && strstr(hostGame.label(),"2 ONLINE"));
    assert(strstr(guestGame.label(),"Kacper") && strstr(hostGame.label(),"Jeff"));
    hostGame.frame<TestWeapons,TestClipboard>(nullptr,t,0,viewer,ped,overlay,replay,false);
    const auto& markers=hostGame.radarMarkers();
    assert(markers.updated==t && markers.count==1 && markers.items[0].color==radar::colors[1]);
    overlay.remoteOpacity.percent=0;
    // A chosen colour reaches the radar arrow without disturbing the name.
    guestGame.ghostColor=0xFF12AB34;
    guestGame.nsfwGesture=true;
    for (int i=0;i<15;++i)
    {
        t+=50;
        step(guestGame,t,0);
        hostGame.frame<TestWeapons,TestClipboard>(nullptr,t,0,{},0,overlay,replay,false,lan::Live::Screen::Paused);
    }
    assert(markers.count==1 && markers.items[0].color==0xFF12AB34 && !strcmp(overlay.names[1].data(),"Kacper"));
    guestGame.ghostColor=0;
    guestGame.nsfwGesture=false;
    for (int i=0;i<15;++i)
    {
        t+=50;
        step(guestGame,t,0);
        hostGame.frame<TestWeapons,TestClipboard>(nullptr,t,0,{},0,overlay,replay,false,lan::Live::Screen::Paused);
    }
    assert(markers.updated==t && markers.count==1 && markers.items[0].color==Overlay::runnerColor(-2));
    for (int i=0;i<8;++i)
        assert(Overlay::runnerColor(i+1)==radar::colors[i] && Overlay::runnerColor(-i-1)==radar::colors[i]);
    overlay.remoteOpacity.percent=100;
    hostGame.frame<TestWeapons,TestClipboard>(nullptr,t,0,viewer,0,overlay,replay,false);
    assert(!markers.count); // GTA's own replay has no live player.
    step(hostGame,t,f8);
    step(guestGame,t,f8);
    // Both clients connect before either has a player. Use the pasted
    // snapshot even if another application changes the clipboard.
    TitleMenu host,guest;
    host.show(TitleMenu::Home);
    guest.show(TitleMenu::Join);
    write(settings,"[Player]\r\nName=Jeff\r\n[Host]\r\nAddress=127.0.0.1\r\nPort="+std::to_string(port)+"\r\n");
    auto menuStep=[&](lan::Live& g,TitleMenu& m,TitleMenu::Action action=TitleMenu::None) {
        g.titleFrame<TestClipboard,TestLobbyStorage>(nullptr,t,m,action);
    };
    // Listed rooms use in-memory credentials. Exercise the title browser
    // and real LAN discovery on loopback without touching the old invite.
    {
        const auto previousCode=TestClipboard::contents;
        auto fill=[](TitleMenu& form,int field,const std::string& value) {
            form.activate(field);
            assert(form.browser.editing());
            for (char c:value) form.browser.type(c);
            form.browser.finishEdit(true);
        };
        host.activate(0);
        menuStep(hostGame,host);
        fill(host,0,"ALL MISSIONS RUN");
        fill(host,1,"friends only");
        host.activate(3);
        for (int n=0;n<1000 && !host.host;++n) { Sleep(5); t+=10; menuStep(hostGame,host); }
        assert(host.host && strstr(host.roomSummary,"ALL MISSIONS RUN") && !strstr(host.label(0),"code"));
        guest.show(TitleMenu::Home);
        guest.activate(1);
        auto pump=[&] {
            Sleep(5); t+=10;
            menuStep(hostGame,host);
            menuStep(guestGame,guest);
        };
        for (int n=0;n<1000 && guest.browser.busy();++n) pump();
        assert(strstr(guest.label(1),"1/8") && strstr(guest.label(1),"LOCK") &&
            strstr(guest.label(1),"ALL MISSIONS RUN"));
        guest.activate(1);
        fill(guest,1,"wrong");
        guest.activate(2);
        for (int n=0;n<1000 && guest.browser.busy();++n) pump();
        assert(strstr(guest.prompt(),"Wrong password") && !guest.connected && host.players==1);
        fill(guest,1,"friends only");
        guest.activate(2);
        for (int n=0;n<1000 && (host.players!=2 || guest.players!=2);++n) pump();
        assert(host.players==2 && guest.players==2 && guest.connected && !guest.host);
        // Run only the message-pump timer on one PC for longer than the
        // normal two-second presence timeout, then swap foreground PCs.
        for (int n=0;n<32;++n)
        {
            t+=100;
            guestGame.backgroundFrame(t);
            menuStep(hostGame,host);
            assert(host.players==2);
        }
        for (int n=0;n<32;++n)
        {
            t+=100;
            hostGame.backgroundFrame(t);
            menuStep(guestGame,guest);
            assert(guest.players==2);
        }
        assert(previousCode==TestClipboard::contents && GetFileAttributesW(codeFile.c_str())==INVALID_FILE_ATTRIBUTES);
        // Keep the listed room alive while editing. Restore the shared test
        // directory's host defaults before the next room-code scenario.
        guest.activate(guest.roomItems()-2);
        pump();
        assert(guest.page==TitleMenu::Profile && guest.profile.initialized());
        auto edit=[&](int i,const std::string& text) {
            guest.row=i;
            guest.activate(i);
            assert(guest.profile.editing());
            for (char c:text) guest.profile.type(c);
            guest.profile.finishEdit(true);
            assert(!guest.profile.editing());
            pump();
        };
        edit(0,"Nova");
        edit(1,"relay.example.org:29571");
        for (int n=0;n<100 && !strstr(host.roster[1],"Nova");++n) pump();
        assert(host.players==2 && guest.connected && strstr(host.roster[1],"Nova"));
        assert(lan::invite::loadSettings(settings.c_str()).relay==L"relay.example.org:29571");
        auto defaultNetwork=[&](const char* expected) {
            LobbyBrowser browser;
            browser.start(true);
            assert(!browser.pump<lan::Session>(settings.c_str(),lan::protocol));
            assert(strstr(browser.label(2),expected));
        };
        defaultNetwork("Relay");
        edit(1,"\b");
        defaultNetwork("LAN");
        edit(0,"Jeff");
        guest.back();
        assert(guest.page==TitleMenu::Room && guest.roomItem(guest.row)==TitleMenu::ProfileAction);
        puts("Live rename and next-room relay change without disconnect passed");
        menuStep(guestGame,guest,TitleMenu::Leave);
        menuStep(hostGame,host,TitleMenu::Leave);
        host.show(TitleMenu::Home);
        guest.show(TitleMenu::Join);
        puts("Named LAN lobby from the title menu, wrong password, join and leave passed");
    }
    t+=100;
    menuStep(hostGame,host,TitleMenu::Create);
    for (int n=0;n<100 && !host.host;++n) { Sleep(5); t+=50; menuStep(hostGame,host); }
    assert(host.host && host.players==1);
    TestClipboard::contents.clear();
    menuStep(hostGame,host,TitleMenu::Copy);
    assert(DeleteFileW(codeFile.c_str()));
    write(settings,"[Player]\r\nName=Kacper\r\n");
    menuStep(guestGame,guest,TitleMenu::Paste);
    assert(!guest.code.empty());
    const auto inviteAgain=guest.code;
    TestClipboard::contents.clear();
    menuStep(guestGame,guest,TitleMenu::Connect);
    assert(guest.code.empty());
    for (int n=0;n<150 && (host.players!=2 || guest.players!=2);++n)
    {
        Sleep(5); t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest);
    }
    assert(host.players==2 && guest.players==2 && !guest.host);
    assert(strstr(host.roster[1],"Kacper") && strstr(guest.roster[0],"Jeff"));
    assert(host.canReady && guest.canReady);
    t+=50;
    menuStep(hostGame,host,TitleMenu::ToggleReady);
    menuStep(guestGame,guest,TitleMenu::ToggleReady);
    for (int n=0;n<10;++n)
    {
        t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest);
    }
    assert(host.ready && guest.ready && !strcmp(host.readiness,"2 of 2 ready"));
    assert(strstr(guest.roster[0]," +") && strstr(host.roster[1]," +"));
    t+=50;
    menuStep(guestGame,guest,TitleMenu::ToggleReady);
    assert(!guest.ready);
    t+=50;
    menuStep(hostGame,host);
    assert(host.ready);
    hostGame.restarting(t+1);
    assert(!hostGame.context(replay,true,false).ready);
    Sleep(5);
    t+=20;
    menuStep(guestGame,guest);
    assert(guest.players==2 && !strstr(guest.roster[0]," +"));
    assert(!guest.canReady && !strcmp(guest.readiness,"Host is loading"));
    host.show(TitleMenu::Closed);
    for (int n=0;n<30;++n)
    {
        t+=50;
        step(hostGame,t,0);
        if (n<15) assert(!hostGame.context(replay,true,false).canStart);
        if (n<15) menuStep(guestGame,guest);
        else step(guestGame,t,0);
    }
    assert(strstr(guestGame.label(),"JOINED") && strstr(hostGame.label(),"2 ONLINE"));
    // Publish before the guest returns. All writes use isolated fixture paths.
    menuStep(guestGame,guest,TitleMenu::Leave);
    auto take=std::make_unique<Replay>();
    Sample pose{};
    pose.right.x=pose.forward.y=pose.up.z=1;
    take->record(1000,pose);
    pose.position.y=1;
    take->capture(1050,pose);
    take->mode=Replay::Idle;
    const std::wstring name=L"GhostRun-20000101-000001.grr",file=std::wstring(dir)+name;
    assert(share::save(file.c_str(),*take) && !share::save(file.c_str(),*take));
    host.open();
    menuStep(hostGame,host,TitleMenu::Edit);
    assert(host.page==TitleMenu::Setup);
    auto selected=std::find(host.references.begin(),host.references.end(),name);
    assert(selected!=host.references.end());
    host.reference=1+int(selected-host.references.begin());
    host.adjust(0,1,false);
    t+=50;
    menuStep(hostGame,host);
    assert(!host.canReady);
    auto& testSlot=TestLobbyStorage::slot;
    namespace fs=std::filesystem;
    auto scratch=fs::temp_directory_path()/("GhostRunReplay-"+std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(scratch));
    testSlot=(scratch/L"GhostRunFixture8.b").wstring();
    const auto hostPath=testSlot+L".host.rep",guestPath=testSlot+L".guest.rep";
    share::Bytes native(100008),check;
    assert(TestLobbyStorage::currentReplay(check) && check.empty());
    assert(share::writeNew(hostPath.c_str(),native.data(),DWORD(native.size())));
    assert(!TestLobbyStorage::currentReplay(check));
    assert(DeleteFileW(hostPath.c_str()));
    memcpy(native.data(),"GtaSA29",8);
    native[8]=5;
    assert(share::writeNew(hostPath.c_str(),native.data(),DWORD(native.size())));
    assert(GetFileAttributesW(testSlot.c_str())==INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW((testSlot+L".grstamp").c_str())==INVALID_FILE_ATTRIBUTES);
    menuStep(hostGame,host,TitleMenu::Publish);
    assert(hostGame.menu.confirmed && host.canReady);
    auto replacement=native;
    replacement[9]=42;
    assert(DeleteFileW(hostPath.c_str()));
    assert(share::writeNew(hostPath.c_str(),replacement.data(),DWORD(replacement.size())));
    assert(DeleteFileW(file.c_str())); // The published bytes must be independent of the source.
    TestClipboard::write(inviteAgain);
    guest.show(TitleMenu::Join);
    menuStep(guestGame,guest,TitleMenu::Paste);
    menuStep(guestGame,guest,TitleMenu::Connect);
    for (int n=0;n<200 && !guestGame.menu.confirmed;++n)
    {
        Sleep(5); t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest);
    }
    assert(guestGame.menu.confirmed && guest.canReady && hostGame.menu.selected==guestGame.menu.selected);
    assert(guest.hasReference && strstr(guest.readiness,"Save + replay"));
    assert(share::readNative(guestPath.c_str(),check) && check==native);
    assert(GetFileAttributesW(testSlot.c_str())!=INVALID_FILE_ATTRIBUTES);
    t+=50;
    menuStep(guestGame,guest,TitleMenu::ToggleReady);
    assert(guest.ready);
    menuStep(hostGame,host,TitleMenu::ToggleRole);
    assert(host.hostOnly && !host.canReady);
    menuStep(hostGame,host,TitleMenu::Edit);
    assert(!host.reference);
    host.editor.draft.activity=RaceWin;
    host.editor.draft.last=1;
    menuStep(hostGame,host,TitleMenu::Publish);
    for (int n=0;n<150 && (guest.hasReference || !guestGame.menu.confirmed);++n)
    {
        Sleep(3); t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest);
    }
    assert(!guest.ready && !guest.hasReference && guestGame.menu.confirmed);
    assert(share::readNative(guestPath.c_str(),check) && check==replacement);
    // The host never loads the shared save. Only the guest takes a start
    // position, acknowledges the countdown and gets a row on the board.
    hostGame.loadHook=hostGame.hooksReady=guestGame.loadHook=guestGame.hooksReady=true;
    t+=50;
    menuStep(hostGame,host);
    menuStep(guestGame,guest,TitleMenu::ToggleRole);
    assert(host.hostOnly && !guest.hostOnly && !host.canReady && !hostGame.expectsLoad());
    assert(strstr(host.roster[0],"host only") && !host.canStart);
    t+=50;
    menuStep(guestGame,guest,TitleMenu::ToggleReady);
    for (int n=0;n<12 && !host.canStart;++n)
    {
        t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest);
    }
    assert(host.canStart && guest.ready);
    t+=50;
    menuStep(hostGame,host,TitleMenu::Start);
    assert(guest.ready && !host.racing && host.preparing && !hostGame.loadRequested());
    t+=50;
    menuStep(guestGame,guest);
    assert(guestGame.takeLoadRequest() && !guestGame.takeLoadRequest());
    assert(saves::matchesSlot(testSlot.c_str(),guestGame.menu.selected));
    guestGame.restarting(t+1);
    guestGame.loaded(t+10,true);
    for (int n=0;n<72;++n)
    {
        t+=50;
        menuStep(hostGame,host);
        step(guestGame,t,0);
        assert(host.hostOnly && !hostGame.frozen(t));
    }
    assert(host.running && guestGame.gate.applied() && !guestGame.frozen(t));
    // The reconnect may get a different seat while the previous one expires.
    const int runner=guestGame.standings.local;
    assert(runner>0 && guestGame.standings.count==1 && guestGame.standings.rows[0].slot==runner);
    for (int n=0;n<5;++n)
    {
        t+=50;
        step(guestGame,t,n==0 ? CmdFinish : 0);
        menuStep(hostGame,host);
    }
    assert(hostGame.feed.results && hostGame.feed.lineCount==1 && hostGame.feed.lines[0].slot==runner);
    assert(strstr(host.roster[1],"00:00.") && strstr(host.readiness,"Race over"));
    assert(!host.racing && !host.running && host.activate(1)==TitleMenu::Edit);
    assert(!guestGame.context(replay,true,false).racing && !guestGame.frozen(t));
    t+=50;
    menuStep(hostGame,host,TitleMenu::Edit);
    assert(host.page==TitleMenu::Setup && hostGame.feed.results);
    host.back();
    puts("Natural finish unlocked the next segment without erasing results");
    auto paused=[&](lan::Live& g,unsigned command=0) {
        g.frame<TestWeapons,TestClipboard>(nullptr,t,command,{},0,overlay,replay,true,lan::Live::Screen::GhostRun);
    };
    guestGame.restarting(t+1);
    guestGame.loaded(t+10,true);
    for (int n=0;n<12;++n)
    {
        t+=50;
        step(guestGame,t,n==4 ? CmdReady : 0);
        paused(hostGame);
    }
    assert(hostGame.context(replay,true,false).canStart);
    hostGame.pausePlayers(t,host,overlay.names);
    assert(host.players==2 && strstr(host.roster[0],"host only") && strstr(host.roster[1]," +"));
    for (int n=0;n<70;++n)
    {
        t+=50;
        paused(guestGame);
        paused(hostGame,n==10 ? CmdStart : 0);
        assert(guestGame.frozen(t));
    }
    assert(!guestGame.context(replay,true,false).ready && !hostGame.context(replay,true,false).canStart);
    hostGame.pausePlayers(t,host,overlay.names);
    assert(!strstr(host.roster[1]," +"));
    for (int n=0;n<75;++n)
    {
        t+=50;
        step(guestGame,t,n==1 ? CmdReady : 0);
        paused(hostGame,n==8 ? CmdStart : 0);
    }
    assert(hostGame.context(replay,true,false).running && guestGame.gate.applied());
    const std::string clock=hostGame.raceLabel();
    for (int n=0;n<50;++n)
    {
        t+=50;
        paused(guestGame);
        paused(hostGame);
    }
    assert(hostGame.standings.count==1 && !hostGame.standings.rows[0].offline && clock!=hostGame.raceLabel());
    t+=50;
    const auto originalPlan=guestGame.menu.selected;
    paused(hostGame,CmdReset);
    step(guestGame,t,0);
    assert(!guestGame.context(replay,true,false).racing && !guestGame.frozen(t));
    assert(!hostGame.loadRequested() && guestGame.takeLoadRequest());
    guestGame.restarting(t+1);
    guestGame.loaded(t+10,true);
    for (int n=0;n<12;++n)
    {
        t+=50;
        step(guestGame,t,0);
        paused(hostGame);
    }
    assert(guestGame.menu.selected==originalPlan && guestGame.frozen(t) && guestGame.context(replay,true,false).racing);
    t+=50;
    paused(hostGame,CmdStop);
    // Miss the first Stop packet. A later snapshot still releases the grid.
    t+=100;
    paused(hostGame);
    step(guestGame,t,0);
    assert(!guestGame.frozen(t) && !guestGame.blockingMovement() &&
        !guestGame.context(replay,true,false).racing && guestGame.menu.selected==originalPlan);
    assert(!hostGame.frozen(t) && !hostGame.context(replay,true,false).racing);
    puts("Paused host start, paused runner withdrawal, grid hold and race clock passed");
    t+=50;
    step(hostGame,t,CmdRole);
    assert(!hostGame.context(replay,true,false).hostOnly && hostGame.expectsLoad());
    puts("Host-only start from title lobby, runner-only standings and reset passed");
    // Host and runner + guest, both still at the title screen. A slow
    // load exceeds the normal peer timeout and must not become a solo GO.
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    for (int n=0;n<12;++n)
    {
        t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest,n==3 ? TitleMenu::ToggleReady : TitleMenu::None);
    }
    assert(host.canStart && guest.ready && host.activate(0)==TitleMenu::Start);
    t+=50;
    menuStep(hostGame,host,TitleMenu::Start);
    menuStep(guestGame,guest);
    assert(hostGame.takeLoadRequest() && guestGame.takeLoadRequest());
    hostGame.restarting(t+1);
    guestGame.restarting(t+2);
    hostGame.loaded(t+20,true);
    for (int n=0;n<55;++n)
    {
        t+=50;
        step(hostGame,t,0);
        assert(!hostGame.context(replay,true,false).racing);
    }
    assert(hostGame.frozen(t));
    guestGame.loaded(t+20,true);
    for (int n=0;n<84;++n)
    {
        t+=50;
        step(guestGame,t,0);
        step(hostGame,t,0);
    }
    assert(hostGame.gate.applied() && guestGame.gate.applied());
    assert(hostGame.standings.count==2 && !hostGame.frozen(t) && !guestGame.frozen(t));
    const auto retrySlot=guestGame.standings.local;
    t+=50;
    // A regular snapshot and the one-shot reload notice can arrive in the
    // same host frame, just before the guest blocks in GenericLoad.
    step(guestGame,t,0);
    guestGame.restarting(t+1);
    assert(guestGame.expectsLoad());
    for (int n=0;n<55;++n)
    {
        t+=50;
        step(hostGame,t,0);
    }
    assert(hostGame.standings.count==2 && !hostGame.standings.rows[1].offline);
    guestGame.loaded(t,true);
    for (int n=0;n<5;++n)
    {
        t+=50;
        step(guestGame,t,0);
        step(hostGame,t,0);
    }
    assert(guestGame.standings.local==retrySlot && guestGame.gate.applied() &&
        guestGame.context(replay,true,false).ready && guestGame.countdown(t)==-1 && !guestGame.frozen(t));
    guestGame.restarting(t+1);
    guestGame.loaded(t+10,false);
    t+=50;
    step(guestGame,t,0);
    assert(!guestGame.context(replay,true,false).ready && !guestGame.gate.applied());
    t+=50;
    step(hostGame,t,CmdStop);
    step(guestGame,t,0);
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    puts("Racing host, slow guest load, same-save retry and wrong-save withdrawal passed");
    const auto previousPlan=hostGame.menu.selected;
    auto startSegment=[&](BYTE goal,StoryOrder order,const char* label,BYTE activity=Challenges) {
        menuStep(hostGame,host,TitleMenu::Edit);
        host.editor.draft.activity=activity;
        host.editor.draft.first=activity==Story ? goal : previousPlan.first;
        host.editor.draft.last=goal;
        host.editor.draft.order=order;
        menuStep(hostGame,host,TitleMenu::Publish);
        for (int n=0;n<100 && !host.canStart;++n)
        {
            t+=50;
            menuStep(hostGame,host);
            menuStep(guestGame,guest,guestGame.menu.selected==hostGame.menu.selected && guest.canReady && !guest.ready ?
                TitleMenu::ToggleReady : TitleMenu::None);
        }
        assert(host.canStart && guest.ready && guestGame.menu.selected==hostGame.menu.selected);
        if (activity==Story) assert(strstr(guest.routeName,checkpointName(hostGame.menu.selected,goal)));
        else assert(strstr(guest.routeName,label));
        assert(strstr(host.segmentSummary,label));
        t+=50;
        menuStep(hostGame,host,TitleMenu::Start);
        menuStep(guestGame,guest);
        assert(hostGame.takeLoadRequest() && guestGame.takeLoadRequest());
        hostGame.restarting(t+1);
        guestGame.restarting(t+2);
        hostGame.loaded(t+10,true);
        guestGame.loaded(t+20,true);
        for (int n=0;n<80;++n)
        {
            t+=50;
            step(hostGame,t,0);
            step(guestGame,t,0);
        }
        assert(hostGame.gate.applied() && guestGame.gate.applied());
    };
    // Checkpoint 34 ends on BCESAR4. The second player can be in a black
    // camera transition (no HUD), or briefly stop sending altogether.
    for (bool hostFirst:{true,false})
    {
        startSegment(34,{},"034",Story);
        auto* script=reinterpret_cast<BYTE*>(0xA8B430);
        auto* pass=reinterpret_cast<char*>(0xB78A00);
        auto& camera=*reinterpret_cast<float*>(0xB6FC24);
        auto& first=hostFirst ? hostGame : guestGame;
        auto& last=hostFirst ? guestGame : hostGame;
        strcpy_s(reinterpret_cast<char*>(script+8),8,"BCESAR4");
        script[0xC4]=script[0xDC]=1;
        strcpy_s(pass,8,"CAT_4");
        t+=50;
        step(first,t,0);
        step(last,t,0);
        for (int n=0;n<55;++n)
        {
            t+=50;
            strcpy_s(pass,8,"BCESAR4");
            step(first,t,0);
            if (!hostFirst)
            {
                camera=255.f;
                strcpy_s(pass,8,"CAT_4");
                assert(last.needsFadeStep());
                last.fadeStep<TestWeapons,TestClipboard>(nullptr,t,{},0,overlay,replay);
                camera=0.f;
            }
            assert(!first.feed.results && first.context(replay,true,false).running);
        }
        memset(script,0,0xE0);
        strcpy_s(pass,8,"BCESAR4");
        camera=255.f;
        t+=50;
        assert(last.needsFadeStep());
        last.fadeStep<TestWeapons,TestClipboard>(nullptr,t,{},0,overlay,replay);
        camera=0.f;
        // Let two host updates arrive before the first runner polls.
        for (int n=0;n<10;++n)
        {
            t+=50;
            step(last,t,0);
            if (n) step(first,t,0);
        }
        for (auto* client:{&first,&last})
        {
            const auto& feed=client->feed;
            assert(feed.results && feed.lineCount==2 && !feed.lines[0].dnf && !feed.lines[1].dnf);
            assert(feed.lines[0].slot==(hostFirst ? 0 : retrySlot));
            assert(feed.lines[1].time>feed.lines[0].time+lan::timeout);
            assert(feed.lines[0].time==first.feed.lines[0].time && feed.lines[1].time==first.feed.lines[1].time);
        }
        memset(pass,0,8);
        host.show(TitleMenu::Room);
        guest.show(TitleMenu::Room);
    }
    puts("Wu Zi Mu: both finish orders, delayed snapshots and full camera fades passed");
    // Both simulated games share the mock address space. Swap the GTA
    // stat and win flag before each tick to give each runner its own state.
    auto& cheats=*reinterpret_cast<int*>(0xB79000+4*(137-120));
    auto& nrg=*reinterpret_cast<int*>(0xA49960+4*2796);
    for (bool hostCheats:{true,false})
    {
        cheats=7; // Already present in the save.
        startSegment(challenge::NRG,{},"NRG-500");
        auto& offender=hostCheats ? hostGame : guestGame;
        auto& clean=hostCheats ? guestGame : hostGame;
        for (int n=0;n<16;++n)
        {
            t+=50;
            cheats=n<2 ? 8 : 7;
            nrg=1; // Cheat on the same frame as the win.
            step(offender,t,0);
            if (n==1)
            {
                assert(strstr(offender.raceLabel(),"DNF") && !offender.feed.results);
                offender.restarting(t+1);
                cheats=7;
                offender.loaded(t+10,true);
            }
            cheats=n>7 ? 8 : 7; // A code after a finish cannot erase it.
            nrg=n>=7;
            step(clean,t,0);
            if (n==5)
                assert(!clean.feed.results && clean.standings.rows[1].progress.dnf);
        }
        for (auto* client:{&hostGame,&guestGame})
        {
            const auto& feed=client->feed;
            assert(feed.results && feed.lineCount==2 && !feed.lines[0].dnf && feed.lines[0].time);
            assert(feed.lines[1].slot==(hostCheats ? 0 : retrySlot) && feed.lines[1].dnf && !feed.lines[1].time);
        }
        nrg=cheats=0;
        host.show(TitleMenu::Room);
        guest.show(TitleMenu::Room);
    }
    startSegment(challenge::NRG,{},"NRG-500");
    cheats=1;
    for (int n=0;n<10;++n)
    {
        t+=50;
        step(hostGame,t,0);
        step(guestGame,t,0);
    }
    for (auto* client:{&hostGame,&guestGame})
        assert(client->feed.results && client->feed.lines[0].dnf && client->feed.lines[1].dnf);
    cheats=0;
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    puts("Cheat DNF for host, guest and both, saved counts, retries and clean finishes passed");
    // Give each client a different TV selection. Replaying a previous
    // test changes its label on both boards while keeping the earned split.
    startSegment(29,{},"Races and schools",RaceWin);
    auto* bikeScript=reinterpret_cast<BYTE*>(0xA8B430);
    auto* schoolGlobals=reinterpret_cast<int*>(0xA49960);
    strcpy_s(reinterpret_cast<char*>(bikeScript+8),8,"BSKOOL");
    bikeScript[0xC4]=bikeScript[0xDC]=1;
    for (int n=0;n<10;++n)
    {
        t+=50;
        schoolGlobals[2162]=3;
        schoolGlobals[247]=1;
        step(guestGame,t,0);
        schoolGlobals[2162]=schoolGlobals[247]=2;
        step(hostGame,t,0);
    }
    for (auto* client:{&hostGame,&guestGame})
    {
        const auto& board=client->standings;
        assert(board.count==2 && board.route.count==6 && !client->feed.results);
        assert(board.rows[0].progress.completed==2 && !strcmp(board.task(board.rows[0]),"The 360"));
        assert(board.rows[1].progress.completed==1 && !strcmp(board.task(board.rows[1]),"The 180"));
    }
    for (int n=0;n<12;++n)
    {
        t+=50;
        schoolGlobals[2201]=1;
        step(guestGame,t,0);
        schoolGlobals[2201]=n>=4;
        step(hostGame,t,0);
    }
    assert(hostGame.feed.results && hostGame.feed.lineCount==2 && hostGame.feed.lines[0].slot==retrySlot);
    schoolGlobals[2201]=schoolGlobals[2162]=schoolGlobals[247]=0;
    memset(bikeScript,0,0xE0);
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    puts("School splits and live test names on both runner boards passed");
    startSegment(challenge::NRG,{},"NRG-500");
    assert(hostGame.standings.route.count==18 && guestGame.standings.route.count==18);
    for (int n=0;n<12;++n)
    {
        t+=50;
        nrg=1;
        step(guestGame,t,0);
        nrg=n>=4;
        step(hostGame,t,0);
        if (n==3) assert(!hostGame.feed.results && hostGame.standings.rows[0].progress.completed==18);
    }
    nrg=0;
    assert(hostGame.feed.results && hostGame.feed.lineCount==2 && hostGame.feed.lines[0].slot==retrySlot);
    puts("Shared NRG-500 save, countdown, guest finish and two-runner results passed");
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    auto& hill=*reinterpret_cast<int*>(0xA49960+4*1799);
    hill=1;
    startSegment(challenge::ChiliadCustom,Segment::playlist({2,1}),"Cobra / Birdseye");
    auto* slot=reinterpret_cast<BYTE*>(0xA8B430);
    constexpr BYTE branch[]={0x38,0,2,0x1C,0x1C,4,1};
    auto* checkCourse=reinterpret_cast<BYTE*>(0xA7A6A0+564);
    memcpy(checkCourse,branch,sizeof(branch));
    auto downhill=[&](int expected,bool win) {
        strcpy_s(reinterpret_cast<char*>(slot+8),8,"MTBIKER");
        slot[0xC4]=slot[0xDC]=1;
        *reinterpret_cast<DWORD*>(slot+0x14)=0xA7A6A0+103;
        for (auto* runnerGame:{&hostGame,&guestGame})
        {
            hill=1;
            runnerGame->prepareChiliad();
            assert(hill==expected);
        }
        auto* hillVars=reinterpret_cast<int*>(0xA48960);
        hillVars[92]=3; hillVars[700]=expected==3 ? 24 : 32;
        hillVars[756]=8; hillVars[757]=2;
        for (int n=0;n<6;++n)
        {
            t+=50;
            hillVars[747]=2;
            step(hostGame,t,0);
            hillVars[747]=5;
            step(guestGame,t,0);
        }
        for (auto* client:{&hostGame,&guestGame})
        {
            const auto& board=client->standings;
            assert(board.count==2);
            for (unsigned i=0;i<2;++i)
            {
                const auto sub=board.progressFor(board.rows[i]);
                assert(sub.total==hillVars[700] && sub.done==(board.rows[i].slot ? 5 : 2));
            }
        }
        hillVars[92]=hillVars[700]=hillVars[756]=hillVars[757]=hillVars[747]=0;
        memset(slot,0,0xE0);
        if (win) hill=expected%3+1;
        t+=50;
        step(guestGame,t,0);
        step(hostGame,t,0);
    };
    downhill(3,false);
    assert(!hostGame.standings.rows[0].progress.completed);
    downhill(3,true);
    assert(hostGame.standings.rows[0].progress.completed==1 && !hostGame.feed.results);
    downhill(2,true);
    for (int n=0;n<10;++n)
    {
        t+=50;
        step(hostGame,t,0);
        step(guestGame,t,0);
    }
    assert(hostGame.feed.results && hostGame.feed.lineCount==2);
    hill=0;
    memset(checkCourse,0,sizeof(branch));
    puts("Chiliad host and guest selected Cobra, retried and finished Birdseye in order");
    host.show(TitleMenu::Room);
    guest.show(TitleMenu::Room);
    menuStep(hostGame,host,TitleMenu::Edit);
    host.editor.draft=Segment::fresh(AllTags);
    for (int j=0;j<9;++j) host.adjust(2,-1,true);
    const auto tagGoal=host.editor.draft;
    assert(tagGoal.last==10 && host.edited);
    menuStep(hostGame,host,TitleMenu::Publish);
    assert(hostGame.menu.confirmed && !hostGame.expectsLoad());
    for (int n=0;n<16;++n)
    {
        t+=50;
        menuStep(hostGame,host);
        menuStep(guestGame,guest,n==6 ? TitleMenu::ToggleReady : TitleMenu::None);
    }
    assert(host.canStart && guest.ready && guestGame.menu.selected==tagGoal);
    assert(strstr(guest.routeName,"Tags (10)") && strstr(host.segmentSummary,"Tags (10)"));
    assert(!guestGame.context(replay,true,false).canPrepare && !guestGame.expectsLoad());
    t+=50;
    menuStep(hostGame,host,TitleMenu::Start);
    menuStep(guestGame,guest);
    assert(hostGame.takeLoadRequest(true) && guestGame.takeLoadRequest());
    auto& fade=*reinterpret_cast<float*>(0xB6FC24);
    fade=255.f;
    hostGame.newGameFrame(t);
    guestGame.newGameFrame(t);
    assert(hostGame.frozen(t) && !guestGame.frozen(t)); // pause must leave the old world first
    guestGame.restarting(t+1);
    guestGame.newGameFrame(t+10);
    assert(guestGame.frozen(t+10));
    // A black camera skips Render2dStuff. Only the simulation callback
    // should run here, including when one runner is still loading.
    auto intro=[&](lan::Live& g) {
        assert(g.needsFadeStep());
        g.fadeStep<TestWeapons,TestClipboard>(nullptr,t,viewer,ped,overlay,replay);
    };
    for (int n=0;n<78;++n)
    {
        t+=50;
        intro(hostGame);
        intro(guestGame);
        if (n==10) assert(hostGame.frozen(t) && guestGame.frozen(t));
    }
    assert(hostGame.gate.applied() && guestGame.gate.applied());
    assert(!hostGame.frozen(t) && !guestGame.frozen(t));
    *reinterpret_cast<int*>(0xA9AD74)=1;
    t+=50;
    step(hostGame,t,0);
    step(guestGame,t,0);
    assert(hostGame.standings.rows[0].progress.completed==1);
    t+=50;
    step(hostGame,t,CmdReset);
    step(guestGame,t,0);
    assert(hostGame.takeLoadRequest() && guestGame.takeLoadRequest());
    *reinterpret_cast<int*>(0xA9AD74)=0;
    hostGame.restarting(t+1);
    guestGame.restarting(t+1);
    hostGame.newGameFrame(t+10);
    guestGame.newGameFrame(t+10);
    for (int n=0;n<78;++n)
    {
        t+=50;
        step(hostGame,t,0);
        step(guestGame,t,0);
    }
    assert(hostGame.gate.applied() && guestGame.gate.applied());
    assert(hostGame.menu.selected==tagGoal && guestGame.menu.selected==tagGoal && !hostGame.standings.rows[0].progress.completed);
    t+=50;
    step(hostGame,t,CmdReset);
    step(guestGame,t,0);
    assert(hostGame.takeLoadRequest() && guestGame.takeLoadRequest());
    hostGame.restarting(t+1);
    hostGame.loaded(t+2,true); // even a matching slot must never stand in for New Game
    assert(!hostGame.awaitingNewGame() && !hostGame.frozen(t+2));
    *reinterpret_cast<int*>(0xA9AD74)=0;
    fade=0.f;
    t+=50;
    step(hostGame,t,CmdStop);
    step(guestGame,t,0);
    t+=50;
    paused(hostGame,SegmentMenu::Menu);
    hostGame.menu.draft=Segment::fresh(Paramedic);
    hostGame.menu.draft.last=5;
    paused(hostGame,SegmentMenu::Apply);
    assert(hostGame.menu.selected.activity==Paramedic && hostGame.menu.selected.last==5 && hostGame.menu.confirmed);
    paused(hostGame,SegmentMenu::Menu);
    assert(share::readNative(guestPath.c_str(),check) && check==replacement);
    puts("Two-player fresh launch, intro fade, reset and save rejection passed");
    int backups=0;
    for (const auto& entry:fs::directory_iterator(scratch))
        if (entry.path().extension()==".grbak")
        {
            assert(share::readNative(entry.path().c_str(),check) && check==native);
            assert(fs::remove(entry.path()));
            ++backups;
        }
    assert(backups==1);
    assert(DeleteFileW(hostPath.c_str()) && DeleteFileW(guestPath.c_str()));

    // Same save, different attachments. Build a real pack next to this test
    // executable, then publish from both menus over the existing room.
    const auto pack=fs::path(dir)/("000-test-"+std::to_string(GetCurrentProcessId())+".grpack");
    const auto tool=fs::path(dir)/L"Release"/L"GhostRunPack.exe";
    const auto input=scratch/L"Pack input";
    assert(fs::create_directory(input));
    assert(fs::copy_file(testSlot,input/L"01 Pair.b") && fs::copy_file(testSlot,input/L"02 Solo.b"));
    assert(share::writeNew((input/L"01 Pair.rep").c_str(),native.data(),DWORD(native.size())));
    assert(share::save((input/L"01 Pair.grr").c_str(),*take));
    auto quote=[](const fs::path& path) { return L"\""+path.wstring()+L"\""; };
    assert(_wspawnl(_P_WAIT,tool.c_str(),quote(tool).c_str(),L"--build",quote(input).c_str(),
        quote(pack).c_str(),nullptr)==0);
    auto title=[&](TitleMenu::Action action=TitleMenu::None) {
        hostGame.titleFrame<TestClipboard,TestPackHost>(nullptr,t,host,action);
    };
    auto pauseHost=[&](unsigned command=0) {
        hostGame.frame<TestWeapons,TestClipboard,TestPackHost>(nullptr,t,command,{},0,overlay,replay,true,
            lan::Live::Screen::GhostRun);
    };
    host.show(TitleMenu::Room);
    title(TitleMenu::Edit);
    host.editor.draft=previousPlan;
    assert(host.editor.draft.source==1);
    host.adjust(0,-1,false);
    host.adjust(0,-1,false);
    assert(host.editor.packed() && host.editor.packed()->path==pack.wstring());
    title(TitleMenu::Publish);
    assert(hostGame.menu.confirmed && hostGame.menu.selected.source==packSource);
    for (int n=0;n<160 && !(guest.hasReference && guestGame.menu.confirmed);++n)
    {
        Sleep(3); t+=50;
        title();
        menuStep(guestGame,guest);
    }
    assert(guest.hasReference && guestGame.menu.confirmed && guestGame.menu.selected==hostGame.menu.selected);
    assert(share::readNative(guestPath.c_str(),check) && check==native);
    assert(share::readNative(hostPath.c_str(),check) && check==native);
    assert(DeleteFileW(hostPath.c_str()));
    assert(share::writeNew(hostPath.c_str(),replacement.data(),DWORD(replacement.size())));
    pauseHost(SegmentMenu::Menu);
    hostGame.menu.field=SegmentMenu::sourceField;
    pauseHost(SegmentMenu::Left);
    assert(hostGame.menu.packed() && hostGame.menu.packed()->index==1);
    pauseHost(SegmentMenu::Apply|SegmentMenu::Ctrl);
    assert(hostGame.menu.confirmed && hostGame.menu.selectedChoice==1);
    for (int n=0;n<160 && (guest.hasReference || !guestGame.menu.confirmed);++n)
    {
        Sleep(3); t+=50;
        pauseHost();
        menuStep(guestGame,guest);
    }
    assert(!guest.hasReference && guestGame.menu.confirmed && strstr(guest.readiness,"no replay.rep"));
    assert(share::readNative(guestPath.c_str(),check) && check==native);
    assert(share::readNative(hostPath.c_str(),check) && check==replacement);
    assert(DeleteFileW(hostPath.c_str()) && DeleteFileW(guestPath.c_str()));
    if (fs::exists(fs::path(dir)/packs::v1Name))
    {
        const auto previousSlot=testSlot;
        const auto practice=scratch/L"V1";
        assert(fs::create_directory(practice));
        testSlot=(practice/L"GTASAsf8.b").wstring();
        const auto hostRep=testSlot+L".host.rep",guestRep=testSlot+L".guest.rep";
        pauseHost(SegmentMenu::Menu);
        title(TitleMenu::Edit);
        host.editor.draft=Segment{2,5};
        host.editor.choice=-1;
        host.edited=true;
        title(TitleMenu::Publish);
        assert(hostGame.menu.confirmed && !hostGame.menu.selected.source);
        for (int n=0;n<160 && !fs::exists(guestRep);++n)
        {
            Sleep(3); t+=50;
            title();
            menuStep(guestGame,guest);
        }
        assert(guestGame.menu.confirmed && guestGame.menu.selected==hostGame.menu.selected);
        share::Bytes bigSmoke;
        assert(share::readNative(hostRep.c_str(),bigSmoke) && !bigSmoke.empty());
        assert(share::readNative(guestRep.c_str(),check) && check==bigSmoke);
        // Share both sides of each replay change, including repeated attachments.
        auto pauseGuest=[&](unsigned command=0) {
            guestGame.frame<TestWeapons,TestClipboard,TestLobbyStorage>(nullptr,t,command,{},0,overlay,replay,true,
                lan::Live::Screen::GhostRun);
        };
        auto clickVote=[&](bool ready) {
            PauseMenu p;
            p.show(PauseMenu::Home);
            p.build(guestGame.context(replay,true,false),guestGame.menu,guestGame.feed,"","",t);
            assert(!strcmp(p.label(0),ready ? "Ready" : "Unready"));
            const auto command=p.input(0,0,false,false,guestGame.menu,t);
            assert(command==CmdReady);
            t+=50;
            pauseGuest(command);
            for (int n=0;n<6;++n)
            {
                t+=50;
                pauseHost();
                pauseGuest();
            }
            assert(guestGame.context(replay,true,false).ready==ready);
            assert(hostGame.context(replay,true,false).canStart==ready);
        };
        pauseHost(SegmentMenu::Menu);
        // The ordinary goal picker must launch Little Loop even when
        // the development-only race list editor is disabled.
        assert(!tournamentsEnabled);
        hostGame.menu.field=0;
        for (int i=0;i<=RaceWin;++i) pauseHost(SegmentMenu::Right);
        hostGame.menu.field=2;
        pauseHost(SegmentMenu::Right);
        assert(hostGame.menu.draft.activity==RaceWin && hostGame.menu.draft.last==2);
        pauseHost(SegmentMenu::Apply|SegmentMenu::Ctrl);
        assert(hostGame.menu.confirmed && hostGame.menu.selected.namedCourse()==1);
        pauseHost(SegmentMenu::Menu);
        for (int n=0;n<160 && (!(guestGame.menu.selected==hostGame.menu.selected) || !guestGame.menu.confirmed);++n)
        {
            Sleep(3); t+=50;
            pauseHost();
            pauseGuest();
        }
        assert(guestGame.menu.confirmed && guestGame.menu.selected.namedCourse()==1);
        clickVote(true);
        t+=50;
        pauseHost(CmdStart);
        pauseGuest();
        assert(hostGame.takeLoadRequest() && guestGame.takeLoadRequest());
        hostGame.restarting(t+1);
        guestGame.restarting(t+2);
        hostGame.loaded(t+10,true);
        guestGame.loaded(t+20,true);
        auto both=[&] {
            t+=50;
            step(hostGame,t,0);
            step(guestGame,t,0);
        };
        for (int i=0;i<10;++i) both();
        for (auto* client:{&hostGame,&guestGame})
        {
            assert(client->courseToPrepare()==1 && !client->frozen(t) && client->countdown(t)==-1);
            tournament::CourseLauncher launcher;
            const auto action=launcher.step({client->courseToPrepare(),t,true,true,0,1});
            assert(action.place && action.where.x==tournament::markers[tournament::LosSantos].x);
        }
        auto* raceScript=reinterpret_cast<BYTE*>(0xA8B430);
        auto* globals=reinterpret_cast<int*>(0xA49960);
        auto& state=*reinterpret_cast<int*>(0xA48960+4*native::raceState);
        strcpy_s(reinterpret_cast<char*>(raceScript+8),8,"CPRACE");
        raceScript[0xC4]=raceScript[0xDC]=1;
        globals[121]=1;
        globals[2209]=0;
        globals[352]=2;
        state=8;
        both();
        assert(hostGame.courseToPrepare()==1 && guestGame.courseToPrepare()==1);
        t+=50;
        globals[352]=1;
        step(hostGame,t,0);
        globals[352]=2;
        step(guestGame,t,0);
        assert(hostGame.frozen(t) && hostGame.countdown(t)==-1 && guestGame.courseToPrepare()==1);
        globals[352]=1;
        for (int i=0;i<8;++i) both();
        assert(hostGame.countdown(t)==3 && guestGame.countdown(t)==3);
        state=11;
        globals[2301]=0;
        for (int i=0;i<66;++i) both();
        assert(hostGame.gate.applied() && guestGame.gate.applied() && !hostGame.feed.results);
        raceScript[0xC4]=0;
        both();
        assert(hostGame.courseToLaunch()==1 && guestGame.courseToLaunch()==1);
        assert(hostGame.courseToPrepare()==-1 && !hostGame.frozen(t));
        guestGame.restarting(t+1);
        assert(guestGame.expectsLoad());
        guestGame.loaded(t+10,true);
        both();
        assert(guestGame.courseToLaunch()==1 && guestGame.gate.applied() && !guestGame.frozen(t));
        raceScript[0xC4]=1;
        for (auto* client : {&hostGame,&guestGame}) client->retryAccepted();
        both();
        state=13; // Lower place, no win flag.
        for (int i=0;i<10;++i) both();
        assert(hostGame.feed.results && guestGame.feed.results && !hostGame.takeLobbyRequest());
        memset(raceScript,0,0xE0);
        state=globals[121]=globals[352]=globals[2301]=0;
        hostGame.feed.autoHide(t,10000);
        hostGame.feed.autoHide(t+9999,10000);
        assert(hostGame.feed.shown && hostGame.feed.secondsLeft==1);
        hostGame.feed.autoHide(t+10000,10000);
        assert(!hostGame.feed.shown && hostGame.feed.results);
        hostGame.feed.toggle();
        hostGame.feed.autoHide(t+30000,10000);
        assert(hostGame.feed.shown && !hostGame.feed.secondsLeft);
        puts("Little Loop from Races and schools: both clients wait for the Los Santos grid and finish");
        pauseHost(SegmentMenu::Menu);
        hostGame.menu.field=0;
        for (int i=0;i<=RaceWin;++i) pauseHost(SegmentMenu::Left);
        assert(!hostGame.menu.draft.activity && !hostGame.menu.draft.source);
        hostGame.menu.field=1;
        for (int number:{7,8,9,28,29,35,36,86,87,90,94,99})
        {
            if (sideMission(number) && !fs::exists(fs::path(dir)/packs::sideName)) continue;
            if (number==87)
            {
                hostGame.menu.field=0;
                pauseHost(SegmentMenu::Right);
                assert(hostGame.menu.draft.dlcMissions());
                hostGame.menu.field=1;
            }
            hostGame.menu.setCheckpoint(1,number);
            pauseHost(SegmentMenu::Apply);
            assert(hostGame.menu.confirmed && hostGame.menu.selected.first==number);
            for (int n=0;n<160 && (guestGame.menu.selected.first!=number || !guestGame.menu.confirmed);++n)
            {
                Sleep(3); t+=50;
                pauseHost();
                pauseGuest();
            }
            assert(guestGame.menu.selected.first==number && guestGame.menu.confirmed);
            assert(!guestGame.context(replay,true,false).ready);
            if (number==7 || number==8)
            {
                clickVote(true);
                if (number==8) clickVote(false);
            }
            assert(guestGame.menu.selected.dlcMissions()==(number>=87));
            share::Bytes attachment;
            assert(share::readNative(hostRep.c_str(),attachment) && !attachment.empty());
            assert(share::readNative(guestRep.c_str(),check) && check==attachment);
            SaveHash digest{};
            char hex[65]{};
            assert(saves::digestBytes(check.data(),DWORD(check.size()),digest));
            saves::hexDigest(digest,hex);
            assert(!strcmp(hex,v1Replay(number)->sha256));
        }
        pauseHost(SegmentMenu::Menu);
        testSlot=previousSlot;
        for (const auto& entry:fs::directory_iterator(practice)) assert(fs::remove(entry.path()));
        assert(fs::remove(practice));
        puts("V1 title and pause sharing, NMG replay transitions passed");
    }
    menuStep(guestGame,guest,TitleMenu::Leave);
    // Keep the published segment and let the guest's seat expire. Only a
    // verified solo load followed by a clear fade should start the timer.
    host.show(TitleMenu::Room);
    title();
    assert(!host.solo());
    t+=lan::timeout+100;
    title();
    assert(host.solo() && host.soloSlot && hostGame.expectsLoad());
    auto solo=[&](bool cancel,bool match) {
        host.show(TitleMenu::Room);
        title();
        assert(host.activate(0)==TitleMenu::Solo);
        title(TitleMenu::Solo);
        assert(host.page==TitleMenu::Closed && !host.racing);
        assert(hostGame.takeLoadRequest() && !hostGame.takeLoadRequest());
        if (cancel) hostGame.loadFailed(t);
        hostGame.restarting(t+1);
        hostGame.loaded(t+10,match);
        for (int n=0;n<4;++n)
        {
            t+=50;
            step(hostGame,t,0);
            if (!n) assert(!hostGame.context(replay,true,false).racing);
        }
        assert(hostGame.context(replay,true,false).racing==(match && !cancel));
    };
    solo(true,true);
    solo(false,false);
    solo(false,true);
    assert(hostGame.frozen(t) && hostGame.countdown(t)==3);
    assert(hostGame.countdown(t+1000)==2 && hostGame.countdown(t+2000)==1);
    for (int n=0;n<65;++n) { t+=50; step(hostGame,t,0); }
    assert(hostGame.context(replay,true,false).running && hostGame.gate.applied());
    assert(hostGame.standings.count==1 && hostGame.standings.rows[0].slot==0);
    t+=50;
    assert(hostGame.countdown(t)==0 && hostGame.countdown(t+1000)==-1);
    const auto sameSolo=hostGame.menu.selected;
    step(hostGame,t,CmdReset);
    assert(!hostGame.frozen(t) && hostGame.takeLoadRequest() && hostGame.menu.selected==sameSolo);
    hostGame.restarting(t+1);
    hostGame.loaded(t+10,true);
    for (int n=0;n<70;++n) { t+=50; step(hostGame,t,0); }
    assert(hostGame.context(replay,true,false).running && hostGame.gate.applied());
    t+=50;
    step(hostGame,t,CmdStop);
    assert(!hostGame.frozen(t) && !hostGame.context(replay,true,false).racing);
    puts("Solo auto-load, cancelled or wrong load, fade, GO, same-segment reset and stop passed");

    // Reproduce New Game on the title screen and F10 from the world. The
    // timer still runs, but GTA renders no world frames until after GO.
    auto beforeTaxi=hostGame.menu;
    {
        const auto previousSlot=testSlot;
        testSlot=(scratch/L"AirRetry.b").wstring();
        auto* script=reinterpret_cast<BYTE*>(0xA8B430);
        auto* globals=reinterpret_cast<int*>(0xA49960);
        auto& state=*reinterpret_cast<int*>(0xA48960+4*native::raceState);
        auto advanceFrame=[&] { t+=50; step(hostGame,t,0); };
        {
            host.show(TitleMenu::Room);
            title(TitleMenu::Edit);
            host.editor.draft={2,3,0,Trucking};
            host.editor.choosePractice();
            assert(host.editor.truckLevels());
            for (int i=0;i<5;++i) host.adjust(2,1,false);
            title(TitleMenu::Publish);
            assert(host.solo() && strstr(host.routeName,"Trucking L6 (3)"));
            auto& deliveries=*reinterpret_cast<int*>(0xB79000+4*(161-120));
            deliveries=0;
            t+=50;
            title(TitleMenu::Solo);
            assert(hostGame.takeLoadRequest(true));
            hostGame.restarting(t+1);
            hostGame.loaded(t+10,true);
            assert(!hostGame.pendingPlacement().available());
            for (int i=0;i<70;++i) advanceFrame();
            for (int level=6;level<=8;++level)
            {
                assert(hostGame.pendingPlacement().truckLevel==level);
                hostGame.placementDone(t,true);
                advanceFrame();
                assert(!hostGame.pendingPlacement().available());
                ++deliveries;
                advanceFrame();
                assert(hostGame.standings.rows[0].progress.completed==level-5);
                if (level==7)
                {
                    hostGame.restarting(t+1);
                    deliveries=0;
                    hostGame.loaded(t+10,true);
                    advanceFrame();
                }
            }
            assert(!hostGame.pendingPlacement().available() && hostGame.feed.results);
            deliveries=0;
            for (int i=0;i<5;++i) advanceFrame();
            puts("Trucking levels 6-8, return between deliveries and slot 8 retry passed");
        }
        for (int id=19;id<=24;++id)
        {
            host.show(TitleMenu::Room);
            title(TitleMenu::Edit);
            host.editor.draft={2,1,0,RaceWin};
            host.editor.setGoal(tournament::course(id)->legacy+2);
            host.edited=true;
            title(TitleMenu::Publish);
            assert(host.solo() && hostGame.menu.selected.namedCourse()==id);
            t+=50;
            title(TitleMenu::Solo);
            assert(hostGame.takeLoadRequest(true));
            hostGame.restarting(t+1);
            hostGame.loaded(t+10,true);
            for (int i=0;i<5;++i) advanceFrame();
            assert(hostGame.courseToPrepare()==id);
            hostGame.courseArmed(1,3000);
            strcpy_s(reinterpret_cast<char*>(script+8),8,"CPRACE");
            script[0xC4]=script[0xDC]=1;
            globals[121]=1;
            globals[2209]=3;
            globals[352]=id;
            state=11;
            for (int i=0;i<68;++i) advanceFrame();
            assert(hostGame.gate.applied());
            for (int attempt=0;attempt<2;++attempt)
            {
                // First load before the script exits, then fail and reload
                // while the same marker is already being prepared.
                if (attempt)
                {
                    script[0xC4]=0;
                    advanceFrame();
                    assert(hostGame.courseToLaunch()==id);
                }
                hostGame.restarting(t+1);
                assert(hostGame.expectsLoad() && !hostGame.courseLauncher.active());
                script[0xC4]=0;
                hostGame.loaded(t+10,true);
                advanceFrame();
                assert(hostGame.courseToLaunch()==id && hostGame.gate.applied());
                assert(hostGame.courseToPrepare()<0 && !hostGame.frozen(t) && !hostGame.feed.results);
                tournament::CourseLauncher::Input in{id,t,true,true,0,1};
                auto& launcher=hostGame.courseLauncher;
                assert(!launcher.step(in).place);
                in.now+=20;
                const auto action=launcher.step(in);
                assert(action.place && action.where.x==tournament::markers[tournament::Airport].x);
                in.cprace=true;
                in.state=1;
                in.group=3;
                assert(launcher.step(in).select==id);
                in.selected=id;
                in.state=8;
                assert(!launcher.step(in).failed && launcher.started(in));
                hostGame.retryAccepted();
                script[0xC4]=1;
                advanceFrame();
            }
            state=13;
            for (int n=0;n<5;++n) advanceFrame();
            assert(hostGame.feed.results && !hostGame.feed.lines[0].dnf);
            memset(script,0,0xE0);
            state=globals[121]=globals[2209]=globals[352]=0;
        }
        {
            auto offline=std::make_unique<lan::Live>();
            offline->hooksReady=offline->loadHook=true;
            offline->menu.selected=hostGame.menu.selected;
            offline->menu.confirmed=true;
            offline->restarting(t);
            assert(offline->expectsLoad());
            offline->loaded(t+10,true);
            step(*offline,t+50,0);
            assert(offline->courseToLaunch()<0);
            step(*offline,t+100,0);
            assert(offline->courseToLaunch()==24 && !offline->frozen(t+100));
            offline->restarting(t+110);
            offline->loaded(t+120,false);
            step(*offline,t+150,0);
            step(*offline,t+200,0);
            assert(offline->courseToLaunch()<0);
        }
        // The second leg of a list must never restart the first course.
        host.show(TitleMenu::Room);
        title(TitleMenu::Edit);
        host.editor.draft=Segment::tournamentFrom(Segment{2,1},Segment::playlist({1,22}));
        host.editor.choosePractice();
        host.edited=true;
        title(TitleMenu::Publish);
        assert(host.solo() && hostGame.menu.selected.legs()==2);
        t+=50;
        title(TitleMenu::Solo);
        for (BYTE leg=1;leg<=2;++leg)
        {
            assert(hostGame.takeLoadRequest(true));
            hostGame.restarting(t+1);
            hostGame.loaded(t+10,true);
            for (int n=0;n<5;++n) advanceFrame();
            const int course=leg==1 ? 1 : 22;
            assert(hostGame.courseToPrepare()==course);
            hostGame.courseArmed(leg,3000);
            strcpy_s(reinterpret_cast<char*>(script+8),8,"CPRACE");
            script[0xC4]=script[0xDC]=1;
            globals[121]=1;
            globals[2209]=leg==1 ? 0 : 3;
            globals[352]=course;
            state=11;
            for (int i=0;i<68;++i) advanceFrame();
            if (leg==2)
            {
                script[0xC4]=0;
                advanceFrame();
                assert(hostGame.courseToLaunch()==course);
                hostGame.restarting(t+1);
                hostGame.loaded(t+10,true);
                advanceFrame();
                assert(hostGame.currentLeg()==2 && hostGame.courseToLaunch()==course && !hostGame.frozen(t));
                script[0xC4]=1;
                hostGame.retryAccepted();
                advanceFrame();
            }
            state=13;
            for (int i=0;i<5;++i) advanceFrame();
            memset(script,0,0xE0);
            state=globals[121]=globals[2209]=globals[352]=0;
        }
        assert(hostGame.takeLobbyRequest());
        assert(DeleteFileW(testSlot.c_str()) && DeleteFileW((testSlot+L".grstamp").c_str()));
        testSlot=previousSlot;
        puts("All six airport courses resume twice and finish on the original run");
    }
    {
        const auto previousSlot=testSlot;
        testSlot=(scratch/L"LittleLoop.b").wstring();
        host.show(TitleMenu::Room);
        title(TitleMenu::Edit);
        host.editor.draft={2,1,0,RaceWin};
        host.editor.setGoal(2);
        host.edited=true;
        title(TitleMenu::Publish);
        assert(host.solo() && hostGame.menu.selected.namedCourse()==1);
        t+=50;
        title(TitleMenu::Solo);
        assert(hostGame.takeLoadRequest(true));
        hostGame.restarting(t+1);
        hostGame.loaded(t+10,true);
        for (int i=0;i<80;++i) { t+=50; step(hostGame,t,0); }
        assert(hostGame.courseToPrepare()==1 && !hostGame.frozen(t) && hostGame.countdown(t)==-1);
        hostGame.courseArmed(1,3000);
        t+=50;
        step(hostGame,t,0);
        assert(hostGame.countdown(t)==3 && !hostGame.frozen(t));
        auto& cheatCount=*reinterpret_cast<int*>(0xB79000+4*(137-120));
        ++cheatCount;
        for (int i=0;i<64;++i)
        {
            t+=50;
            step(hostGame,t,CmdFinish);
        }
        cheatCount=0;
        assert(hostGame.feed.results && hostGame.feed.lineCount==1 && hostGame.feed.lines[0].dnf);
        assert(!hostGame.context(replay,true,false).racing && !hostGame.feed.lines[0].time);
        assert(hostGame.courseToPrepare()==-1 && !hostGame.frozen(t));
        const auto raceStart=hostGame.menu.selected;
        // An older installation can leave the released race start without
        // a receipt. A solo host must still be able to switch to Chiliad.
        assert(DeleteFileW((testSlot+L".grstamp").c_str()));
        host.show(TitleMenu::Room);
        title(TitleMenu::Edit);
        host.editor.draft={2,1,0,Challenges};
        host.editor.setGoal(challenge::ChiliadCustom);
        host.editor.draft.order=Segment::playlist({2});
        host.edited=true;
        title(TitleMenu::Publish);
        assert(host.page==TitleMenu::Room && host.solo() && host.activate(0)==TitleMenu::Solo);
        assert(hostGame.menu.selected.customChiliad() && saves::matchesSlot(testSlot.c_str(),hostGame.menu.selected));
        const auto backup=testSlot+L".cdeb5d5eb19eb0cc.grbak";
        assert(saves::matchesSlot(backup.c_str(),raceStart));
        assert(DeleteFileW(backup.c_str()));
        assert(DeleteFileW(testSlot.c_str()) && DeleteFileW((testSlot+L".grstamp").c_str()));
        // An unrelated save stays protected and the host can reopen setup
        // directly instead of waiting for a peer that doesn't exist.
        assert(fs::copy_file(input/L"02 Solo.b",testSlot));
        title(TitleMenu::Edit);
        host.edited=true;
        title(TitleMenu::Publish);
        assert(host.page==TitleMenu::Setup && host.editor.result==saves::Result::Protected);
        host.back();
        title();
        assert(!host.solo() && strstr(host.prompt(),"Slot 8 protected"));
        assert(!strcmp(host.label(0),"Review segment") && host.activate(0)==TitleMenu::Edit);
        assert(DeleteFileW(testSlot.c_str()));
        testSlot=previousSlot;
        puts("Solo race to Chiliad without a receipt, backup and unrelated slot protection passed");
        puts("Solo Little Loop waits for the native grid and a countdown cheat blocks manual finish");
    }
    for (Segment newRoute:{Segment{1,1},Segment{1,2},Segment{1,3,0,Taxi}})
    {
        host.show(TitleMenu::Room);
        title(TitleMenu::Edit);
        host.editor.draft=newRoute;
        host.edited=true;
        title(TitleMenu::Publish);
        assert(hostGame.menu.confirmed && hostGame.menu.selected==newRoute && !hostGame.expectsLoad());
        for (bool fromTitle:{true,false})
        {
            t+=50;
            if (fromTitle) title(TitleMenu::Solo);
            else step(hostGame,t,CmdStart);
            assert(hostGame.takeLoadRequest(fromTitle));
            if (!fromTitle) hostGame.restarting(t+1);
            t+=100;
            fade=255.f;
            // GTA creates CJ before CGame::Process has closed the frontend.
            // Freezing at this point prevents both flags from ever clearing.
            auto& menuActive=*reinterpret_cast<BYTE*>(0xBA67A4);
            auto& userPause=*reinterpret_cast<BYTE*>(0xB7CB49);
            menuActive=userPause=1;
            for (int n=0;n<4;++n,t+=1050)
            {
                hostGame.newGameFrame(t);
                assert(!hostGame.frozen(t) && hostGame.awaitingNewGame());
                if (n==1) menuActive=0;
                if (n==2) { menuActive=1; userPause=0; }
            }
            menuActive=userPause=0;
            hostGame.newGameFrame(t);
            const auto start=t;
            for (int n=0;n<80;++n,t+=50)
            {
                assert(hostGame.frozen(t)==(n<=60));
                intro(hostGame);
                const int expected=n<20 ? 3 : n<40 ? 2 : n<60 ? 1 : 0;
                assert(hostGame.countdown(t)==expected);
            }
            assert(t-start==4000 && hostGame.gate.applied() && !hostGame.frozen(t));
            fade=0.f;
            assert(!hostGame.needsFadeStep());
            step(hostGame,t,0);
            assert(hostGame.context(replay,true,false).running && hostGame.standings.route.count==newRoute.last);
            t+=50;
            step(hostGame,t,CmdStop);
        }
    }
    puts("Solo Big Smoke and Taxi at full fade from title and F10, countdown and GO without world rendering passed");
    menuStep(hostGame,host,TitleMenu::Leave);
    hostGame.menu=beforeTaxi;
    // Apply the same entry in offline practice. Removing the pack before
    // Prepare must not fall through to a personal save or replay.
    pauseHost(SegmentMenu::Menu);
    hostGame.menu.field=SegmentMenu::sourceField;
    pauseHost(SegmentMenu::Left);
    assert(!hostGame.menu.online && hostGame.menu.packed() && hostGame.menu.packed()->path==pack.wstring());
    pauseHost(SegmentMenu::Apply);
    assert(hostGame.menu.confirmed && share::readNative(hostPath.c_str(),check) && check==native);
    pauseHost(SegmentMenu::Menu);
    assert(fs::remove(pack));
    pauseHost(CmdPrepare);
    assert(!hostGame.menu.confirmed && hostGame.menu.result==saves::Result::Missing);
    assert(DeleteFileW(hostPath.c_str()));
    for (const auto& entry:fs::directory_iterator(input)) assert(fs::remove(entry.path()));
    assert(fs::remove(input));
    puts("Custom pack through title and pause, guest replays, offline practice and missing pack passed");
    assert(DeleteFileW(testSlot.c_str()));
    assert(DeleteFileW((testSlot+L".grstamp").c_str()));
    assert(fs::remove(scratch));
    puts("Native replay snapshot, replacement and guest backup passed");
    puts("Late join automatically installed the published save");
    puts("Title lobby to gameplay passed");
    for (const auto& f:{lan,settings,codeFile}) DeleteFileW(f.c_str());
    puts("Room code in game: create and host, own code refused, join passed");
}

// Entry/exit identity from CPed::m_pEnex and the pool at 0x96A7D8, and the
// wire rule that keeps runners in copies of one interior apart.
static void testDoors()
{
    struct Pool { uintptr_t objects, flags; int size; };
    static BYTE slots[0x3C*4]{};
    static Pool pool{uintptr_t(slots),0,4};
    alignas(4) BYTE ped[0x800]{};
    auto& current=*reinterpret_cast<uintptr_t*>(ped+0x78C);
    auto link=[&](int i) -> uintptr_t& { return *reinterpret_cast<uintptr_t*>(slots+0x3C*i+0x38); };
    *reinterpret_cast<Pool**>(0x96A7D8)=&pool;
    assert(!lan::doorOf(uintptr_t(ped)));
    current=uintptr_t(slots+0x3C*2);
    assert(lan::doorOf(uintptr_t(ped))==3);
    link(2)=uintptr_t(slots+0x3C*1);       // entrance -> its interior exit
    assert(lan::doorOf(uintptr_t(ped))==2);
    current=uintptr_t(slots+0x3C*2+4);     // not a slot start
    link(2)=0;
    assert(!lan::doorOf(uintptr_t(ped)));
    current=uintptr_t(slots+0x3C*4);       // past the pool
    assert(!lan::doorOf(uintptr_t(ped)));
    *reinterpret_cast<Pool**>(0x96A7D8)=nullptr;
    current=uintptr_t(slots);
    assert(!lan::doorOf(uintptr_t(ped)));
    assert(lan::sameRoom(10,0,10,5) && lan::sameRoom(10,5,10,5) && lan::sameRoom(10,5,10,0));
    assert(!lan::sameRoom(10,5,10,6) && !lan::sameRoom(10,5,11,5) && lan::sameRoom(0,0,0,0));
    lan::State s{};
    s.actor.area=10;
    s.door=7;
    s.actor.forward.y=s.actor.right.x=s.actor.up.z=1;
    assert(lan::valid(s));
    // The colour travels behind the longest name and is stripped on arrival.
    assert(cleanName("ABCDEFGHIJKL",12,s.name) && !lan::wireColor(s));
    const auto name=s.name;
    lan::setWireColor(s,0xFF80FF02);
    assert(lan::valid(s) && lan::wireColor(s)==0xFF80FF02 && !lan::wireNsfw(s) && !strcmp(s.name.data(),"ABCDEFGHIJKL"));
    lan::setWireColor(s,0);
    assert(s.name==name);
    s.name[12]='M';
    assert(!lan::valid(s));
    s.name={};
    // So does the character, without changing the door it is packed with.
    lan::setWireCharacter(s,31);
    assert(lan::valid(s) && lan::wireCharacter(s)==31);
    lan::Track track;
    track.update(s,1,1);
    assert(track.character==31 && track.current.door==7 && !track.nsfw(1));
    // A marked gesture is flagged with or without a colour, then expires.
    for (DWORD tint:{0u,0xFF80FF02u})
    {
        lan::setWireColor(s,tint,true);
        assert(lan::valid(s) && lan::wireNsfw(s) && lan::wireColor(s)==tint);
    }
    track.update(s,2,1000);
    assert(track.nsfw(1000) && track.nsfw(1499) && !track.nsfw(1502) && !track.current.name[15]);
    s.name={};
    lan::setWireCharacter(s,0);
    assert(s.door==7);
    s.actor.area=0;
    assert(!lan::valid(s));
    s.actor.area=10;
    s.door=lan::maxDoor+1;
    assert(!lan::valid(s));
    puts("Interior doors: pool index, links and shared interiors passed");
}

int main()
{
    _set_error_mode(_OUT_TO_STDERR);
    setvbuf(stdout,nullptr,_IONBF,0);
    static_assert(sizeof(void*)==4);
    if (uintptr_t(storage)>=0x8E0000 || uintptr_t(storage)+sizeof(storage)<=0xCA0000)
    {
        puts("Build GridTests with /link /BASE:0x400000 /DYNAMICBASE:NO");
        return 1;
    }
    testGestureGuards();
    testGestureStreaming();
    testActivityReads();
    testSchools();
    testChallenges();
    testHotdogs();
    testStadiumStarts();
    testTournamentReads();
    testConfigJob();
    testDoors();
    wchar_t path[MAX_PATH]{};
    auto length=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!length || length>=MAX_PATH || !wcsrchr(path,L'\\')) return 1;
    *wcsrchr(path,L'\\')=0;
    if (wcscat_s(path,L"\\GhostRunLAN.ini") ||
        GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES || GetLastError()!=ERROR_FILE_NOT_FOUND)
    {
        puts("Run GridTests from a build folder without GhostRunLAN.ini");
        return 1;
    }
    auto& fade=*reinterpret_cast<float*>(0xB6FC24);
    alignas(float) BYTE actor[0x800]{};
    *reinterpret_cast<BYTE**>(0xB7CD98)=actor;
    float& hp=*reinterpret_cast<float*>(actor+0x540);
    float& maxHp=*reinterpret_cast<float*>(actor+0x544);
    float& armour=*reinterpret_cast<float*>(actor+0x548);
    maxHp=hp=100;
    Sample viewer{};
    viewer.right.x=viewer.forward.y=viewer.up.z=1;
    game.hooksReady=game.loadHook=true;
    game.menu.confirmed=true;
    game.menu.selected={2,5,0,0,{31,51}};
    // Time and weather belong to the save: the plugin never changes them.
    const auto weatherNow=[] { return *reinterpret_cast<short*>(0xC8131C); };
    *reinterpret_cast<short*>(0xC8131C)=4;
    game.menu.selected.settings.items=presets[3].items;
    const auto ped=uintptr_t(actor);
    auto& pistol=TestWeapons::slot(ped,2);
    auto& smg=TestWeapons::slot(ped,4);
    auto& rifle=TestWeapons::slot(ped,5);
    pistol={22,0,7,37};
    smg={28,0,10,20};
    rifle={31,0,25,400};
    actor[0x718]=4;
    for (auto& w:weapons)
    {
        auto info=reinterpret_cast<int*>(0xC8AAB8+0x70*w.type+0xC);
        info[0]=w.model;
        info[1]=w.type==39 ? 364 : -1;
        info[2]=w.slot;
        *reinterpret_cast<uintptr_t*>(0xA9B0C8+4*w.model)=uintptr_t(storage);
    }
    auto frame=[&](DWORD t,unsigned keys=0) {
        game.frame<TestWeapons>(nullptr,t,keys,viewer,ped,overlay,replay,true);
        Sleep(3);
    };
    // Offline practice applies once after the fade, without a countdown.
    game.restarting();
    auto model=reinterpret_cast<int*>(0xC8AAB8+0x70*31+0xC);
    *model=1234;
    game.loaded(1,true);
    frame(5);
    assert(!TestWeapons::requests && !TestWeapons::grants && hp==100);
    assert(strstr(game.raceLabel(),"Weapons unavailable"));
    *model=356;
    game.restarting();
    game.loaded(10,true);
    fade=255;
    assert(!game.frozen(100) && !game.blockingMovement());
    frame(110);
    assert(hp==100 && TestWeapons::requests==2 && !TestWeapons::grants);
    fade=0;
    TestWeapons::status(353)=1;
    frame(120); frame(150);
    assert(hp==100 && !TestWeapons::grants && TestWeapons::requests==2);
    TestWeapons::status(356)=1;
    frame(200); frame(250);
    assert(!game.frozen(250) && hp==31 && armour==50 && weatherNow()==4);
    assert(TestWeapons::grants==2 && smg.type==29 && smg.total==150 && smg.clip==150);
    assert(rifle.type==31 && rifle.total==150 && rifle.clip==150 && pistol.total==37);
    assert(equippedWeapon().type==29 && equippedWeapon().ammo==150);
    smg.total=smg.clip=2;
    hp=80; armour=0;
    frame(300);
    assert(hp==80 && armour==0 && weatherNow()==4 && smg.total==2);
    // Loopback P2 must reconnect even after the host stops polling on load.
    frame(350,8);
    for(DWORD t=400;t<=800;t+=50) frame(t);
    assert(strstr(game.label(),"DEMO"));
    game.restarting();
    game.loaded(900,false);
    frame(950,16);
    assert(!game.blockingMovement() && !game.frozen(951));
    game.restarting();
    game.loaded(1000,true);
    frame(1050); frame(1100);
    assert(game.frozen(1101) && !game.frozen(4101));
    game.restarting();
    game.loaded(5000,true);
    fade=255;
    assert(!game.frozen(7000) && game.blockingMovement());
    fade=55;
    frame(7050,16);
    assert(!game.frozen(7100));
    fade=0;
    frame(7150); frame(7200);
    assert(game.frozen(7250) && !game.blockingMovement());
    frame(7250,16);
    for(DWORD t=7300;t<=7800;t+=50) frame(t);
    assert(strstr(game.raceLabel(),"F10 START"));
    frame(7850,32);
    assert(strstr(game.raceLabel(),"START IN"));
    frame(7900,16);
    assert(game.frozen(7901) && !strstr(game.raceLabel(),"START IN"));
    frame(7950,16);
    for(DWORD t=8000;t<8500;t+=50) frame(t);
    frame(8500,32);
    assert(strstr(game.raceLabel(),"START IN"));
    for(DWORD t=8550;t<11500;t+=50) {
        assert(game.frozen(t) && hp==80 && armour==0 && TestWeapons::grants==2);
        frame(t);
    }
    frame(11500);
    assert(strstr(game.raceLabel(),"GO"));
    assert(!game.frozen(11501) && hp==31 && armour==50 && weatherNow()==4);
    assert(TestWeapons::grants==4 && smg.total==150 && rifle.total==150 && pistol.total==37);
    smg.total=smg.clip=1;
    rifle.total=275;
    hp=21; armour=2;
    frame(11550);
    assert(hp==21 && armour==2);
    assert(TestWeapons::grants==4 && smg.total==1 && rifle.total==275);
    game.restarting();
    frame(12100);
    assert(strstr(game.raceLabel(),"WATCH"));
    frame(12150,8);
    assert(!game.frozen(12200));
    // Connecting drops a custom save. F9 must not silently start a free-roam race.
    game.menu={};
    game.menu.confirmed=true;
    game.menu.selected={51,51,0,0};
    game.menu.selected.source=3;
    game.menu.selected.hash[0]=1;
    assert(game.menu.selected.valid());
    frame(12250,8);
    frame(12300,16);
    for(DWORD t=12350;t<=12800;t+=50) frame(t);
    assert(!game.menu.selected.first && strstr(game.raceLabel(),"Custom save cleared"));
    assert(!strstr(game.raceLabel(),"F10 START") && !game.frozen(12850));
    frame(12850,8);
    frame(12900,8);
    for(DWORD t=12950;t<=13300;t+=50) frame(t);
    assert(!strstr(game.raceLabel(),"Custom save cleared"));
    puts("Grid smoke passed");
    testRoomCodeInGame(viewer,ped);

    // Check native slot mapping, including both ends of CJ's inventory.
    *reinterpret_cast<uintptr_t*>(0xB7CD98)=ped;
    for (int i=0;i<13;++i) TestWeapons::slot(ped,i)={};
    for (const auto& w:weapons) TestWeapons::status(w.model)=1;
    auto all=presets[6].items;
    all[6]={39,15};
    const int before=TestWeapons::grants;
    assert(!applyWeapons<TestWeapons>(ped,all) && TestWeapons::grants==before);
    auto info=reinterpret_cast<int*>(0xC8AAB8+0x70*40+0xC);
    info[0]=364; info[1]=-1; info[2]=12;
    *reinterpret_cast<uintptr_t*>(0xA9B0C8+4*364)=uintptr_t(storage);
    TestWeapons::status(364)=0;
    assert(checkWeapons<TestWeapons>(ped,all,true)==WeaponStatus::Loading && TestWeapons::status(364)==2);
    TestWeapons::status(364)=1;
    assert(applyWeapons<TestWeapons>(ped,all) && TestWeapons::grants==before+13);
    for (size_t i=0;i<all.size();++i)
    {
        const auto& slot=TestWeapons::slot(ped,loadoutSlots[i].id);
        assert(slot.type==all[i].type && slot.total==all[i].ammo);
        actor[0x718]=BYTE(loadoutSlots[i].id);
        assert(equippedWeapon().type==slot.type);
    }
    assert(TestWeapons::slot(ped,12).type==40);
    actor[0x718]=7;
    TestWeapons::slot(ped,7).total=5500;
    assert(equippedWeapon().ammo==5500);
    puts("All 12 starting slots, extra detonator and live ammo passed");
}
