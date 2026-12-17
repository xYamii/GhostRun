#pragma once
#include "Missions.h"
#include <cassert>

inline void testMissions()
{
    using namespace ghost;
    Segment plan{2,5,0,0};
    Route route(plan);
    assert(route.count==4 && route.autoFinish);
    assert(Route({2,109,0,0}).count==84);
    assert(Route({23,24,0,0}).count==1);
    assert(Route({106,109,0,0}).count==1);
    assert(!Route({29,30,0,0}).autoFinish && Route({29,33,0,0}).autoFinish);
    assert(!Route({46,47,1,0}).count);
    MissionTracker t;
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
        Segment p{m.checkpoint,m.checkpoint,0,0};
        Route r(p);
        assert(r.count==1 && r.autoFinish);
        t.begin(i+1,p,r);
        t.ingest(r,{"",true},5);
        Observation observed{};
        strcpy_s(observed.pass,m.pass);
        observed.value=m.flag ? 1 : 0;
        t.ingest(r,observed,100);
        assert(t.current().completed==1);
        assert(m.flag ? !m.pass[0] && m.flag<0x4000 : m.pass[0]);
    }
    // King in Exile has no pass key. Its success global must rise during
    // an observed attempt. A failed call or an already-set flag never splits.
    Segment exile{32,35,0,0};
    Route kingRoute(exile);
    assert(kingRoute.count==3 && kingRoute.steps[1]->flag==2163 && kingRoute.autoFinish);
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
    t.ingest(kingRoute,{"TRUTH_1",true,"CAT2",1},80);
    t.ingest(kingRoute,{"CAT_2",false},90);
    assert(t.current().completed==3);
    Segment stale{33,33,0,0};
    Route staleRoute(stale);
    t.begin(13,stale,staleRoute);
    t.ingest(staleRoute,{"",false,{},1},10);
    t.ingest(staleRoute,{"",true,"CATCUT",1},20);
    t.ingest(staleRoute,{"",false,{},1},30);
    assert(!t.current().completed && t.current().failures==1);
    for (auto activity:{Taxi,Trucking,Vigilante,Firefighter,Courier})
    {
        Segment goal{42,2,0,activity};
        Route r(goal);
        assert(r.count==2 && r.autoFinish && r.activity==activity);
        t.begin(8,goal,r);
        const bool cumulative=activity==Taxi || activity==Trucking;
        const int base=cumulative ? 33 : 0;
        t.ingest(r,{"",false,{},base},0);
        if (!cumulative) t.ingest(r,{"",true,{},3},10);
        assert(!t.current().completed);
        t.ingest(r,{"",true,{},base},50);
        t.ingest(r,{"",true,{},base+1},80);
        t.ingest(r,{"",false,{},base+1},100);
        t.ingest(r,{"",true,{},base},120);
        t.ingest(r,{"",true,{},base+1},150);
        assert(t.current().completed==1 && t.current().split==80);
        t.ingest(r,{"",true,{},base+2},190);
        t.ingest(r,{"",false,{},base+3},200);
        assert(t.current().completed==2 && t.current().split==190 && !t.current().active);
        assert(t.tick(200,8,goal,r,200,true,false,true).manual==0);
        goal.last=goals[activity].maximum;
        assert(Route(goal).count==goal.last);
        ++goal.last;
        assert(!goal.valid());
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
    Segment unmapped{46,47,0,Story};
    Route end(unmapped);
    assert(!t.tick(600,11,unmapped,end,-5,true,false,true).manual);
    const auto finish=t.tick(700,11,unmapped,end,550,true,false,true);
    assert(finish.valid() && finish.manual && t.tick(800,11,unmapped,end,650,true,false,true).split==550);
    Board manual;
    manual.route=end;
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
