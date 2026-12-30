#pragma once
#include "Missions.h"
#include <cassert>

inline void testMissions()
{
    using namespace ghost;
    Segment plan{2,5,0,0};
    Route route(plan);
    assert(route.count==4 && route.autoFinish);
    assert(Route({2,86,0,0}).count==91);
    assert(Route({1,86}).count==92 && !Route({1,87}).count);
    Segment intro{1,1};
    assert(intro.newGame() && intro.valid() && !strcmp(Route(intro).steps[0]->pass,"INTRO_1"));
    assert(strandOf(1)->global==448 && strandOf(1)->value==1);
    intro.source=1;
    assert(!intro.valid());
    assert(Route({23,23,0,0}).count==1);
    assert(Route({84,86,0,0}).count==3);
    assert(Route({28,29,0,0}).count==3 && Route({40,41,0,0}).count==3);
    assert(Route({66,67,0,0}).count==3 && Route({41,41,0,0}).steps[0]->checkpoint==48);
    assert(!Route({2,87,0,0}).count && !Route({2,5,1,0}).count);
    assert(Route({87,99}).count==13 && Route({87,89}).count==3);
    assert(Route({90,93}).count==4 && Route({94,99}).count==6);
    assert(!Route({86,87}).count && !Route({99,100}).count);
    assert(!strcmp(Route({95,95}).steps[0]->pass,"HEIST_3"));
    assert(!strcmp(Route({96,96}).steps[0]->pass,"HEIST_2"));
    assert(!strcmp(Route({99,99}).steps[0]->pass,"HEIST_9"));
    for (BYTE n=1;n<=99;++n)
    {
        const Route one({n,n});
        assert(one.count==1 && one.autoFinish && canonical(n)>=canonical(n-1));
        assert(saveForSplit(one.steps[0]->checkpoint)==n);
    }
    MissionTracker t;
    for (BYTE start=84;start<=86;++start)
    {
        const Segment finale{start,86};
        const Route r(finale);
        t.begin(start,finale,r);
        Observation obs{};
        obs.strandsRead=true;
        for (int part=start;part<=87;++part)
        {
            obs.strands.fill(part-82);
            t.ingest(r,obs,part*100);
            assert(t.current().completed==part-start);
        }
        assert(t.current().split==8700);
    }
    Segment ordered{2,5,0,Story};
    ordered.order={3,{2,5,3}};
    Route custom(ordered);
    assert(custom.count==3 && custom.autoFinish && custom.steps[1]->checkpoint==5);
    t.begin(6,ordered,custom);
    t.ingest(custom,{"",true},100);
    t.ingest(custom,{"INTRO_2",false},200);
    t.ingest(custom,{"SWEET1B",false},300); // Untimed mission
    assert(!t.passedEarly() && t.current().completed==1);
    t.ingest(custom,{"SWEET_1",false},400); // Later split
    assert(t.passedEarly()==3 && t.current().completed==1);
    t.ingest(custom,{"SWEET_1",true},500);
    t.ingest(custom,{"SWEET_1",false},600);
    t.ingest(custom,{"SWEET_1",true},700);
    t.ingest(custom,{"SWEET_3",false},800);
    assert(t.current().completed==2 && t.current().failures==1);
    t.ingest(custom,{"SWEET_3",true},900);
    t.ingest(custom,{"SWEET_1",false},1000);
    assert(!t.passedEarly() && t.current().completed==3 && t.current().split==1000);
    ordered.order={1,{107}};
    assert(t.tick(1100,6,ordered,Route(ordered),1100,true,true).completed==0);
    t.begin(1,plan,route);
    t.ingest(route,{"INTRO_2",false},50);
    t.ingest(route,{"SWEET_1",false},100);
    assert(!t.current().completed);
    t.ingest(route,{"INTRO_1",true},500);
    assert(t.current().active);
    t.ingest(route,{"INTRO_1",false},1000);
    t.ingest(route,{"INTRO_1",false},2000);
    assert(t.current().failures==1 && t.current().completed==0);
    t.ingest(route,{"INTRO_1",true},3000);
    t.ingest(route,{"INTRO_2",true},4200);
    t.ingest(route,{"INTRO_2",false},4500);
    assert(t.current().completed==1 && t.current().split==4200);
    t.retry(5000);
    assert(t.current().completed==1 && t.current().split==4200 && t.current().failures==1);
    t.ingest(route,{"SWEET_1",false},5100); // Stale pass from the restored save.
    assert(t.current().completed==1 && !t.current().active);
    t.ingest(route,{"INTRO_2",true},6000);
    t.ingest(route,{"SWEET_1",false},7000);
    assert(t.current().completed==2);
    t.ingest(route,{"SWEET_1",true},9000);
    t.ingest(route,{"SWEET1B",true},10000);
    t.ingest(route,{"SWEET1B",true},11000);
    t.ingest(route,{"SWEET_3",false},12500);
    t.ingest(route,{"SWEET_3",false},18000);
    assert(t.current().completed==4 && t.current().split==12500);
    Board board;
    board.route=route;
    board.add(0,t.current(),false);
    board.add(1,{11000,4},false);
    board.add(2,{1000,1},false);
    board.add(3,{900,1},true);
    board.add(4,{1000,9},false);
    board.rank();
    assert(board.count==4 && board.rows[0].slot==1 && board.rows[1].slot==0);
    assert(strstr(board.finish,"00:12.500"));
    assert(t.tick(0,2,plan,route,0,true,true).completed==0);
    // Verify every adjacent pair with a key change, including the shared race thread.
    for (unsigned i=0;i<missionCount;++i)
    {
        const auto& m=missions[i];
        assert(strlen(m.thread)<=8 && strlen(m.pass)<=8);
        Segment p{2,86};
        p.order={1,{m.checkpoint}};
        if (m.checkpoint==1)
        {
            assert(!p.valid());
            p={1,1};
        }
        Route r(p);
        assert(r.count==1 && r.autoFinish);
        t.begin(i+1,p,r);
        t.ingest(r,{"",true},5);
        Observation observed{};
        strcpy_s(observed.pass,m.pass);
        if (m.event())
        {
            observed.value=m.target-1;
            t.ingest(r,observed,50);
            assert(!t.current().completed && t.current().active);
            observed.value=m.target;
        }
        else observed.value=m.flag ? 1 : 0;
        t.ingest(r,observed,100);
        assert(t.current().completed==1);
        assert(m.event() ? !m.pass[0] && (m.kind!=Step::Starts || m.thread[0]) &&
                           (m.kind==Step::Counter)==(m.flag!=0) :
               m.flag ? !m.pass[0] && m.flag<0x4000 : m.pass[0]);
    }
    // Busted warp: active right after Badlands, splits when CJ is arrested.
    // Being arrested already at the first look (a stale state) never splits,
    // and wasted or leaving the area is not a failure.
    {
        Segment warp{28,29};
        Route r(warp);
        assert(r.count==3 && r.steps[1]->kind==Step::Busted);
        t.begin(20,warp,r);
        t.ingest(r,{"",true,"BCRASH1"},10);
        t.ingest(r,{"BCRASH1",false},20);
        assert(t.current().completed==1);
        t.ingest(r,{"BCRASH1",false,{},0},30);
        assert(t.current().active);
        t.ingest(r,{"BCRASH1",false,{},0},40);
        t.ingest(r,{"BCRASH1",false,{},1},90);
        assert(t.current().completed==2 && t.current().split==90 && !t.current().failures);
        t.ingest(r,{"BCRASH1",true,"CAT3"},100);
        t.ingest(r,{"CAT_3",false},120);
        assert(t.current().completed==3);
        Segment again{28,29};
        again.order={1,{30}};
        Route one(again);
        t.begin(21,again,one);
        t.ingest(one,{"",false,{},1},10);
        t.ingest(one,{"",false,{},1},20);
        assert(!t.current().completed && !t.current().failures);
        t.ingest(one,{"",false,{},0},30);
        t.ingest(one,{"",false,{},1},40);
        assert(t.current().completed==1 && t.current().split==40);
    }
    // The Jizzy cutscene is still a split between saves 40 and 41.
    {
        Segment cut{40,41};
        cut.order={2,{47,48}};
        Route r(cut);
        assert(r.count==2 && r.steps[0]->kind==Step::Counter && r.steps[0]->flag==545);
        t.begin(30,cut,r);
        t.ingest(r,{"SYND_1",false,{},1},10);
        t.ingest(r,{"SYND_1",false,{},1},20);
        assert(!t.current().completed && t.current().active);
        t.ingest(r,{"SYND_1",false,{},2},30);
        assert(t.current().completed==1 && t.current().split==30);
        t.ingest(r,{"SYND_1",true,"SYN2"},40);
        t.ingest(r,{"SYND_2",false},50);
        assert(t.current().completed==2);
    }
    {
        Segment cut{40,41};
        cut.order={1,{47}};
        Route r(cut);
        t.begin(40,cut,r);
        t.ingest(r,{"",false,{},2},10);
        t.ingest(r,{"",false,{},2},20);
        t.ingest(r,{"",false,{},3},30);
        assert(!t.current().completed);
    }
    // Gang territories end when the next mission's script starts. Its own
    // split then follows on the pass key.
    {
        Segment turf{77,80};
        Route r(turf);
        assert(r.count==4 && r.steps[1]->kind==Step::Starts && r.steps[3]->kind==Step::Starts);
        t.begin(50,turf,r);
        t.ingest(r,{"",true,"GROVE1"},10);
        t.ingest(r,{"GROVE_1",false},20);
        t.ingest(r,{"GROVE_1",false,{},0},30);
        t.ingest(r,{"GROVE_1",false,{},0},500);
        t.ingest(r,{"GROVE_1",true,"GROVE2",1},900);
        assert(t.current().completed==2 && t.current().split==900);
        t.ingest(r,{"GROVE_1",true,"GROVE2"},950);
        t.ingest(r,{"GROVE_2",false},2000);
        assert(t.current().completed==3 && t.current().split==2000);
        t.ingest(r,{"GROVE_2",false,{},0},2100);
        t.ingest(r,{"GROVE_2",true,"MANSON5",1},3000);
        assert(t.current().completed==4 && t.current().split==3000 && !t.current().failures);
        // Already running at the first look: no split.
        Segment late{78,78};
        Route one(late);
        t.begin(51,late,one);
        t.ingest(one,{"",true,"GROVE2",1},10);
        t.ingest(one,{"",true,"GROVE2",1},20);
        assert(!t.current().completed);
    }
    // One chosen race, stadium event or school: its won/passed global rises
    // from 0 during the attempt. A failed attempt counts once; a save that
    // already holds the win never splits (Ctrl+F9 for a repeat).
    {
        assert(goals[RaceWin].maximum==1+eventCount && eventCount==30);
        assert(raceEvent(1)==nullptr && raceEvent(2)->flag==2301 && !raceEvent(2+eventCount));
        for (BYTE goal=2;goal<2+eventCount;++goal)
        {
            const auto* e=raceEvent(goal);
            assert(e->kind==Step::Counter && e->flag && strlen(e->thread)<=8);
            Segment pick{14,goal,0,RaceWin};
            assert(pick.valid());
            Route r(pick);
            assert(r.count==(pick.school() ? pick.school()->count() : 1) && r.event==e && r.steps[0]==e && r.autoFinish);
            t.begin(70+goal,pick,r);
            t.ingest(r,{"",false,{},0},10);
            t.ingest(r,{"",true,{},0},20);
            t.ingest(r,{"",false,{},0},30);
            assert(!t.current().completed && t.current().failures==1);
            t.ingest(r,{"",true,{},0},40);
            t.ingest(r,{"",true,{},goal==2+26 ? 2 : 1},50);    // schools may jump to 2
            assert(t.current().completed==r.count && t.current().split==50 && t.current().failures==1);
        }
        Segment won{14,2+25,0,RaceWin};   // Blood Bowl already won in the save
        Route r(won);
        assert(!strcmp(r.event->thread,"BLOOD") && r.event->flag==1941);
        t.begin(120,won,r);
        t.ingest(r,{"",false,{},1},10);
        t.ingest(r,{"",true,{},1},20);
        t.ingest(r,{"",false,{},1},30);
        assert(!t.current().completed);
        assert(t.tick(40,120,won,r,40,true,false,true).manual);
        // "Any race win" keeps the tournament pass-key rule.
        Segment any{14,1,0,RaceWin};
        Route a(any);
        assert(a.count==1 && !a.event && a.steps[0]==&activities[RaceWin]);
        const Segment beyond{14,BYTE(2+eventCount),0,RaceWin};
        assert(!beyond.valid());
    }
    // Dupes: strand counters pass steps without an attempt or pass key.
    {
        auto strandObservation=[](std::initializer_list<int> values) {
            Observation o{};
            o.strandsRead=true;
            unsigned i=0;
            for (int v:values) o.strands[i++]=v;
            return o;
        };
        // Ran Fa Li duped: Woozie counter 1 -> 3. Lure (three steps later)
        // is skipped and splits as soon as the route reaches it.
        Segment woozie{43,46};
        Route r(woozie);
        assert(r.count==4 && r.steps[3]->checkpoint==53 && strandOf(53)->value==3);
        t.begin(60,woozie,r);
        t.ingest(r,strandObservation({1,3,3,1}),10);
        t.ingest(r,strandObservation({1,3,3,1}),20);
        assert(!t.current().completed);
        t.ingest(r,strandObservation({3,3,3,3}),100);
        assert(t.current().completed==1 && t.current().split==100);
        t.ingest(r,strandObservation({3,4,4,3}),200);
        assert(t.current().completed==2);
        t.ingest(r,strandObservation({3,5,5,3}),300);
        assert(t.current().completed==4 && t.current().split==300 && !t.current().failures);
        // Verdant Meadows duped: Toreno 3 -> 5. Learning to Fly has its own
        // flag and must still be flown; its pass then also passes N.O.E.
        Segment desert{57,59};
        desert.order={3,{70,71,72}};
        Route d(desert);
        assert(d.count==3 && strandOf(71)->global==87);
        t.begin(61,desert,d);
        t.ingest(d,strandObservation({3,0,3}),10);
        t.ingest(d,strandObservation({5,0,5}),50);
        assert(t.current().completed==1);
        t.ingest(d,strandObservation({5,0,5}),70);
        assert(t.current().completed==1);
        t.ingest(d,strandObservation({6,1,6}),90);
        assert(t.current().completed==3 && t.current().split==90);
        // A save already past the counter never splits by it.
        t.begin(62,desert,d);
        t.ingest(d,strandObservation({5,0,5}),10);
        t.ingest(d,strandObservation({6,0,6}),20);
        assert(!t.current().completed);
        // Normal passes still split once, by key or counter, whichever is first.
        Segment one{3,4,0,0};
        Route o(one);
        t.begin(63,one,o);
        auto first=strandObservation({0,0});
        t.ingest(o,first,10);
        auto attempt=strandObservation({0,0});
        attempt.active=true;
        strcpy_s(attempt.thread,"SWEET1");
        t.ingest(o,attempt,20);
        auto passed=strandObservation({1,1});
        strcpy_s(passed.pass,"SWEET_1");
        t.ingest(o,passed,30);
        assert(t.current().completed==1 && t.current().split==30);
        auto keyLater=strandObservation({1,1});
        strcpy_s(keyLater.pass,"SWEET_1");
        t.ingest(o,keyLater,40);
        assert(t.current().completed==1);
    }
    // King in Exile has no pass key. Its success global must rise during
    // an observed attempt. A failed call or an already-set flag never splits.
    Segment exile{30,31};
    Route kingRoute(exile);
    assert(kingRoute.count==4 && kingRoute.steps[1]->flag==2163 && kingRoute.autoFinish);
    assert(kingRoute.steps[2]->kind==Step::Busted);
    t.begin(12,exile,kingRoute);
    t.ingest(kingRoute,{"",true,"TRUTH1"},10);
    t.ingest(kingRoute,{"TRUTH_1",false},20);
    assert(t.current().completed==1);
    t.ingest(kingRoute,{"TRUTH_1",false,{},0},30);
    t.ingest(kingRoute,{"TRUTH_1",true,"CATCUT",0},40);
    t.ingest(kingRoute,{"TRUTH_1",false,{},0},50);
    assert(t.current().completed==1 && t.current().failures==1);
    t.ingest(kingRoute,{"TRUTH_1",true,"CATCUT",0},60);
    t.ingest(kingRoute,{"TRUTH_1",false,{},1},70);
    assert(t.current().completed==2 && t.current().split==70);
    t.ingest(kingRoute,{"TRUTH_1",false,{},0},72);
    t.ingest(kingRoute,{"TRUTH_1",false,{},1},75);
    assert(t.current().completed==3 && t.current().split==75);
    t.ingest(kingRoute,{"TRUTH_1",true,"CAT2",1},80);
    t.ingest(kingRoute,{"CAT_2",false},90);
    assert(t.current().completed==4);
    Segment stale{30,31};
    stale.order={1,{33}};
    Route staleRoute(stale);
    t.begin(13,stale,staleRoute);
    t.ingest(staleRoute,{"",false,{},1},10);
    t.ingest(staleRoute,{"",true,"CATCUT",1},20);
    t.ingest(staleRoute,{"",false,{},1},30);
    assert(!t.current().completed && t.current().failures==1);
    Segment truck{42,2,0,Trucking};
    Route deliveries(truck);
    t.begin(8,truck,deliveries);
    t.ingest(deliveries,{"",false,{},33},0);
    t.ingest(deliveries,{"",true,{},34},80);
    assert(t.current().completed==1 && t.current().split==80);
    t.retry(90);
    t.ingest(deliveries,{"",false,{},33},105);
    assert(t.current().completed==1 && t.current().split==80);
    t.ingest(deliveries,{"",false,{},34},190);
    assert(t.current().completed==2 && t.current().split==190);
    for (BYTE id=1;id<std::size(goals);++id)
    {
        if (!startsNewGame(id)) continue;
        Segment goal=Segment::fresh(id);
        Route r(goal);
        assert(goal.valid() && r.count==goals[id].maximum && r.autoFinish && !r.allowsManual());
        t.begin(8,goal,r);
        t.ingest(r,{"",false,{},1},80);
        assert(t.current().completed==1 && t.current().split==80);
        t.ingest(r,{"",true,{},0},100);
        assert(t.current().completed==1);
        t.ingest(r,{"",false,{},goal.last},190);
        assert(t.current().valid() && t.current().completed==goal.last && t.current().split==190);
        assert(t.tick(200,8,goal,r,200,true,false,true).manual==0);
        auto bad=goal;
        bad.first=2;
        assert(!bad.valid());
        bad=goal; bad.source=1;
        assert(!bad.valid());
        bad=goal; bad.settings.health=50;
        assert(!bad.valid());
        bad=goal; bad.last=0;
        assert(!bad.valid());
        bad=goal; ++bad.last;
        assert(!bad.valid());
        goal.last=2;
        Route shorter(goal);
        assert(goal.valid() && shorter.count==2 && shorter.autoFinish);
        t.begin(9,goal,shorter);
        t.ingest(shorter,{"",false,{},1},70);
        assert(t.current().completed==1 && t.current().split==70);
        t.ingest(shorter,{"",false,{},3},90);
        assert(t.current().completed==2 && t.current().split==90);
    }
    Segment race{25,1,0,RaceWin};
    Route tournament(race);
    t.begin(9,race,tournament);
    t.ingest(tournament,{"RACE01",true},100);
    t.ingest(tournament,{"RACE01",false},200);
    t.ingest(tournament,{"RACE25",true},300);
    t.ingest(tournament,{"CESAR_1",true},350);
    assert(!t.current().completed);
    t.ingest(tournament,{"RACE24",false},400);
    assert(t.current().completed==1 && t.current().failures==1 && !t.current().manual);
    t.begin(10,race,tournament);
    assert(t.tick(500,10,race,tournament,500,true,false,true).manual);
    // Ctrl+F9 is refused on story splits. The tournament still finishes manually.
    Segment mapped{40,41,0,Story};
    Route end(mapped);
    assert(end.autoFinish && !t.tick(700,11,mapped,end,550,true,false,true).manual);
    t.begin(12,race,tournament);
    assert(!t.tick(600,12,race,tournament,-5,true,false,true).manual);
    const auto finish=t.tick(700,12,race,tournament,550,true,false,true);
    assert(finish.valid() && finish.manual && t.tick(800,12,race,tournament,650,true,false,true).split==550);
    Board manual;
    manual.route=tournament;
    manual.add(1,{},false);
    manual.add(0,finish,false);
    manual.rank();
    assert(manual.rows[0].slot==0 && strstr(manual.finish,"MANUAL"));
    // Gaps compare each runner at its own latest split, not the leader's.
    SplitLog log;
    DWORD best{};
    assert(!log.best(3,1,best));
    log.record(3,0,{40000,1});
    log.record(3,1,{41500,1});
    log.record(3,1,{99999,1}); // A later update for the same split is ignored.
    log.record(3,0,{90000,2});
    log.record(3,2,{0,0});
    log.record(3,9,{1,1});
    assert(log.best(3,1,best) && best==40000 && log.best(3,2,best) && best==90000);
    assert(!log.best(3,3,best) && !log.best(4,1,best));
    Board gaps;
    gaps.route=route;
    gaps.add(0,{90000,2},false);
    gaps.add(1,{41500,1},false);
    gaps.add(2,{},false);
    gaps.add(3,{30000,1},true);
    gaps.rank();
    gaps.compare(log,3);
    assert(gaps.rows[0].slot==0 && gaps.rows[0].gap==0);
    assert(gaps.rows[1].slot==1 && gaps.rows[1].gap==1500);
    assert(gaps.rows[2].gap==-1 && gaps.rows[3].gap==-1);
    log.record(4,0,{5000,1});
    assert(!log.best(4,2,best) && log.best(4,1,best) && best==5000);
    log.record(5,0,{0,1});
    assert(log.best(5,1,best) && best==0);
    puts("Activity retries, existing progress and finishes passed");
}
