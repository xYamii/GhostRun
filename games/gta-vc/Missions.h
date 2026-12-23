#pragma once
#include "Segment.h"
#include "Telemetry.h"
#include <algorithm>
#include <cstring>
#include "core/racing/Results.h"

namespace ghost
{
constexpr unsigned maxProgress=missionCount;
struct Route
{
    const Mission* steps[maxProgress]{};
    unsigned count{};
    bool autoFinish{};
    Route()=default;
    explicit Route(const Segment& segment)
    {
        if (!segment.valid() || !segment.first) return;
        const auto order=segment.story();
        for (unsigned i=0;i<order.count;++i) steps[count++]=storyMission(order.ids[i]);
        autoFinish=count!=0;
    }
    bool allowsManual() const { return false; }
    bool showSplits() const { return true; }
};

struct Observation
{
    std::array<int,missionCount> passed{};  // completion global per route step
    char thread[9]{};                       // expected script, while it runs
    bool active{};
};

// Walk the active script list. A load can free it between two reads, so
// each pointer is checked and the walk is bounded.
inline bool scriptRunning(const char* name)
{
    uintptr_t script{};
    if (!readAt(vc::data::activeScripts,0,script)) return false;
    for (int i=0;script && i<128;++i)
    {
        char text[8]{};
        uintptr_t next{};
        if (!readAt(script,8,text) || !readAt(script,0,next)) return false;
        if (!_strnicmp(text,name,8)) return true;
        script=next;
    }
    return false;
}

inline bool observe(const Route& route,unsigned step,Observation& out)
{
    out={};
    for (unsigned i=0;i<route.count;++i)
        if (!readAt(vc::data::scriptSpace,4u*route.steps[i]->flag,out.passed[i])) return false;
    if (step<route.count)
    {
        out.active=scriptRunning(route.steps[step]->thread);
        if (out.active) strcpy_s(out.thread,route.steps[step]->thread);
    }
    return true;
}

using Progress=RaceProgress<maxProgress>;
using SplitLog=SplitHistory<maxProgress>;
using Board=Standings<Route,maxProgress>;
using FinishFeed=ResultsFeed<Board>;
static_assert(sizeof(Progress)==12);

class MissionTracker
{
    DWORD epoch{}, lastPoll{};
    Segment selected{};
    Progress state{};
    char script[9]{};
    BYTE early{};
    bool baseline{};
    // A global already set at the start can never finish its step.
    std::array<int,missionCount> start{};
public:
    void begin(DWORD id,const Segment& plan)
    {
        *this=MissionTracker{};
        epoch=id;
        selected=plan;
    }
    // A verified reload keeps finished splits and the clock, but compares
    // the remaining globals with the reloaded world.
    void retry(DWORD)
    {
        if (state.active && state.failures<65535) ++state.failures;
        state.active=0;
        early=0;
        baseline=false;
        script[0]=0;
    }
    void ingest(const Route& route,const Observation& obs,DWORD elapsed)
    {
        if (state.completed>=route.count) return;
        if (!baseline)
        {
            start=obs.passed;
            baseline=true;
        }
        const auto rose=[&](unsigned i) { return start[i]==0 && obs.passed[i]==1; };
        const BYTE before=state.completed;
        // One pass can complete several steps when a mission was duped or
        // passed ahead of its place in the route.
        while (state.completed<route.count && rose(state.completed))
        {
            ++state.completed;
            state.split=elapsed;
        }
        early=0;
        for (unsigned i=state.completed+1u;i<route.count && !early;++i)
            if (rose(i)) early=route.steps[i]->checkpoint;
        const bool passed=state.completed!=before;
        if (state.active && !obs.active && !passed && state.failures<65535) ++state.failures;
        state.active=BYTE(!passed && obs.active);
        memcpy(script,obs.thread,sizeof(script));
    }
    BYTE passedEarly() const { return early; }
    void trace(char (&text)[48]) const { sprintf_s(text,"Script: %.8s",script[0] ? script : "-"); }
    Progress current() const { return state; }
    Progress tick(DWORD now,DWORD id,const Segment& plan,const Route& route,
                  LONG elapsed,bool participant,bool native)
    {
        if (!participant || elapsed<0 || !plan.first)
        {
            if (epoch) *this=MissionTracker{};
            return {};
        }
        if (epoch!=id || !(selected==plan)) begin(id,plan);
        if (!native && state.completed<route.count && (!baseline || now-lastPoll>=25))
        {
            lastPoll=now;
            Observation obs{};
            if (observe(route,state.completed,obs)) ingest(route,obs,DWORD(elapsed));
        }
        return state;
    }
};
}
