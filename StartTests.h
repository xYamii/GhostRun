#pragma once
#include "Start.h"
#include <cassert>

inline void testStart()
{
    using namespace ghost;
    Segment plan{2,5,0,0};
    auto& c=plan.settings;
    assert(!c.custom());
    c.change(3,1,false);
    for (int i=0;i<3;++i) c.change(3,1,true);
    char line[48]{};
    c.describe(3,line);
    assert(!strcmp(line,"03:00"));
    c.change(4,1,false);
    c.change(5,1,false);
    c.change(6,-1,false);
    c.change(7,1,false);
    assert(c.health==100 && c.armour==1 && c.follow && c.weather==1);
    assert(plan.valid());
    Segment bad=plan;
    bad.settings.time=1441;
    assert(!bad.valid());
    auto invalid=WeatherFrame{1,21,0};
    assert(!invalid.valid());

    StartGate gate;
    int calls=0;
    auto apply=[&](Conditions settings){ assert(settings==c); ++calls; return true; };
    gate.update(100,1,-3000,true,true,true,plan,true,apply);
    assert(gate.frozen(100) && gate.frozen(3099) && !gate.frozen(3300));
    gate.update(800,1,-2300,true,false,true,plan,true,apply);
    assert(!gate.frozen(800) && !calls);
    gate.update(1000,2,-3000,true,true,true,plan,true,apply);
    gate.update(4000,2,0,true,true,true,plan,true,apply);
    assert(!gate.frozen(4000) && gate.following() && calls==1);
    gate.update(4010,2,10,true,true,true,plan,true,apply);
    gate.update(50000,2,46000,true,true,true,plan,true,apply);
    assert(calls==1);
    gate.update(51000,3,-3000,true,true,false,plan,true,apply);
    assert(!gate.frozen(51000) && !gate.following());
    gate.update(54000,3,0,false,true,true,plan,true,apply);
    assert(calls==1);
    gate.update(55000,4,-3000,true,true,true,plan,true,apply);
    gate.update(58000,4,0,true,true,true,plan,false,apply);
    assert(!gate.frozen(58000) && calls==1);
    gate.update(58200,4,200,true,true,true,plan,true,apply);
    assert(calls==2);
    gate.update(59000,5,-3000,true,true,true,plan,true,apply);
    gate.update(62000,5,0,true,true,true,{},true,apply);
    assert(calls==2 && !gate.frozen(62000));
    BYTE code=0;
    pausedStep(true,code,[&]{assert(code==1);});
    assert(!code);
    code=1;
    pausedStep(true,code,[&]{assert(code==1);});
    assert(code);
    code=0;
    pausedStep(false,code,[&]{assert(!code);});
}