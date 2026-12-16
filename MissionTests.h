#pragma once
#include "Missions.h"
#include <cassert>

inline void testMissions()
{
    using namespace ghost;
    Segment plan{2,5,0,0};
    Route route(plan);
    assert(route.count==4 && route.autoFinish);
    assert(Route({2,109,0,0}).count==83);
    assert(Route({23,24,0,0}).count==1);
    assert(Route({106,109,0,0}).count==1);
    assert(!Route({29,30,0,0}).autoFinish);
    assert(!Route({46,47,1,0}).count);
    MissionTracker t;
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
        t.ingest(r,observed,100);
        assert(t.current().completed==1);
    }
}