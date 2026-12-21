#pragma once
#include "Segment.h"
#include "Telemetry.h"
#include <algorithm>
#include <cstring>
#include "core/racing/Results.h"

namespace ghost
{
inline constexpr Mission activities[]={
    {},{121,"TAXIODD","","Taxi fares"},{124,"COPCAR","","Vigilante levels"},
    {123,"FIRETRU","","Firefighter levels"},{117,"TRUCK","","Truck deliveries"},
    {131,"BCOUR","","Courier runs"},{13,"CPRACE","","Tournament win"}
};
static_assert(std::size(activities)==std::size(goals));

struct Route
{
    const Mission* steps[missionCount]{};
    unsigned count{};
    bool autoFinish{};
    BYTE activity{};
    const Mission* event{};     // one race, stadium event or school
    Route()=default;
    bool allowsManual() const { return !autoFinish || activity==RaceWin; }
    bool showSplits() const { return !activity; }
    explicit Route(Segment segment)
    {
        if (!segment.valid() || !segment.first) return;
        if (segment.activity)
        {
            activity=segment.activity;
            event=activity==RaceWin ? raceEvent(segment.last) : nullptr;
            count=activity==RaceWin ? 1 : segment.last;
            std::fill_n(steps,count,event ? event : &activities[activity]);
            autoFinish=true;
            return;
        }
        const auto order=segment.story();
        for (unsigned i=0;i<order.count;++i)
            steps[count++]=storyMission(order.ids[i]);
        autoFinish=count && (segment.order.count || steps[count-1]->checkpoint==canonical(segment.last));
    }
};

struct Observation
{
    char pass[9]{};
    bool active{};
    char thread[9]{};
    int value{};
    // Strand counter per route step (Story.h strands), when read.
    bool strandsRead{};
    std::array<int,missionCount> strands{};
};

// Reads each route step's strand counter. Steps without one read -1.
inline bool observeStrands(const Route& route,Observation& out)
{
    for (unsigned i=0;i<route.count;++i)
    {
        const auto* s=strandOf(route.steps[i]->checkpoint);
        out.strands[i]=-1;
        if (s && !readAt(0xA49960,4*s->global,out.strands[i])) return false;
    }
    out.strandsRead=true;
    return true;
}

// TAXIODD and TRUCK increment cumulative stats. Read mission locals only
// while the expected script owns them. FIRETRU can exit on its final frame.
inline bool observeGoal(BYTE activity,Observation& out,bool wasActive=false)
{
    if (!activity) return true;
    if (activity==Taxi || activity==Trucking)
        return readAt(0xB79000,4*((activity==Taxi ? 150 : 161)-120),out.value) && out.value>=0;
    if (!out.active)
    {
        int level{};
        if (activity==Firefighter && wasActive && !out.thread[0] &&
            readAt(0xA49960,4*8213,level) && level==13) out.value=12;
        return true;
    }
    if (activity==Firefighter)
    {
        int level{};
        if (!readAt(0xA49960,4*8213,level) || level<1 || level>13) return false;
        out.value=level-1;
    }
    if (activity==Vigilante && !readAt(0xA48960,4*51,out.value)) return false;
    if (activity==Courier)
    {
        int runs[3]{};
        if (!readAt(0xA48960,4*760,runs)) return false;
        for (auto n:runs)
        {
            if (n<0 || n>4) return false;
            out.value+=n;
        }
    }
    return out.value>=0 && out.value<=goals[activity].maximum;
}

inline bool raceWin(const char* key)
{
    return !_strnicmp(key,"RACE",4) && key[4]>='0' && key[4]<='2' &&
        key[5]>='0' && key[5]<=(key[4]=='2' ? '4' : '9') && !key[6];
}

// Inspect the fixed script pool once per observation. Do not follow script
// pointers, modify the SCM interpreter, or infer success from thread cleanup.
inline bool observe(const Mission& expected, Observation& out)
{
    struct Slot { BYTE raw[0xE0]; };
    Slot pool[96];
    char key[8];
    if (!readAt(0xA8B430,0,pool) || !readAt(0xB78A00,0,key))
        return false;
    out={};
    memcpy(out.pass,key,8);
    for (const auto& slot:pool)
    {
        if (!expected.thread[0]) break;
        if (!slot.raw[0xC4] || !slot.raw[0xDC]) continue;
        memcpy(out.thread,slot.raw+8,8);
        if (!_strnicmp(out.thread,expected.thread,8))
        {
            out.active=true;
            break;
        }
    }
    switch (expected.kind)
    {
    case Step::Starts:
        out.value=out.active;
        return true;
    case Step::Busted:
    {
        // CPed::m_nPedState at +0x530; PEDSTATE_ARRESTED is 63.
        uintptr_t ped{};
        DWORD state{};
        if (!readAt(0xB7CD98,0,ped) || !ped || !readAt(ped,0x530,state)) return false;
        out.value=state==63;
        return true;
    }
    case Step::Counter:
        return readAt(0xA49960,4*expected.flag,out.value) && out.value>=0 && out.value<=255;
    default:
        // A keyless step reports its success global as the observed value.
        return !expected.flag || (readAt(0xA49960,4*expected.flag,out.value) &&
            (out.value==0 || out.value==1));
    }
}

using Progress=RaceProgress<missionCount>;
using SplitLog=SplitHistory<missionCount>;
using Board=Standings<Route,missionCount>;
using FinishFeed=ResultsFeed<Board>;
static_assert(sizeof(Progress)==12);

class MissionTracker
{
    Race race;
    DWORD epoch{}, lastPoll{};
    Segment selected{};
    bool baseline{};
    BYTE early{}, flagStep{};
    int flagBefore{-1};
    char previous[9]{}, script[9]{};
    Progress side{};
    int initial{};
    bool armed{};
    // Strand counters at the first observation of this race.
    bool strandBase{};
    std::array<int,missionCount> strandStart{};

    // A step passes when its strand counter reaches its value during this
    // race, also without an observed attempt or pass key: a dupe passes a
    // mission twice and skips the next one of its strand. Chains pass at once.
    void strandPasses(const Route& route,const Observation& obs,DWORD elapsed)
    {
        if (!obs.strandsRead) return;
        if (!strandBase)
        {
            strandStart=obs.strands;
            strandBase=true;
            return;
        }
        while (race.passedCount()<route.count)
        {
            const unsigned i=race.passedCount();
            const auto* s=strandOf(route.steps[i]->checkpoint);
            if (!s || strandStart[i]<0 || strandStart[i]>=s->value || obs.strands[i]<s->value) return;
            const int id=route.steps[i]->checkpoint;
            if (race.phase()==Race::State::Between) race.enter(id,elapsed);
            if (!race.leave(id,true,elapsed)) return;
            if (early==id) early=0;
        }
    }

    void updateGoal(const Route& route,const Observation& obs,DWORD elapsed,bool changed)
    {
        if (side.completed>=route.count || side.manual) return;
        const auto activity=route.activity;
        const bool cumulative=activity==Taxi || activity==Trucking;
        if (!baseline) initial=obs.value;
        int value=0;
        if (cumulative)
            value=obs.value-initial;
        else if (activity==RaceWin && route.event)
            value=initial==0 && obs.value>0 ? 1 : 0;   // won or passed during this race
        else if (activity==RaceWin)
            value=side.active && changed && raceWin(obs.pass) ? 1 : 0;
        else if (activity==Firefighter && side.active && armed && !obs.active && obs.value==12)
            value=12;
        else if (obs.active)
        {
            // Require a fresh attempt, not stale mission locals from a save.
            if (!obs.value) armed=true;
            if (armed) value=obs.value;
        }
        if (value>side.completed)
        {
            side.completed=BYTE((std::min)(int(route.count),value));
            side.split=elapsed;
        }
        if (side.active && !obs.active)
        {
            if (side.failures<65535 && !cumulative && side.completed<route.count) ++side.failures;
            armed=false;
        }
        side.active=BYTE(obs.active && side.completed<route.count);
    }
public:
    void begin(DWORD id, Segment plan,const Route& route)
    {
        *this=MissionTracker{};
        epoch=id;
        selected=plan;
        int ids[missionCount]{};
        for (unsigned i=0;i<route.count;++i) ids[i]=route.steps[i]->checkpoint;
        if (route.count) race.start(ids,route.count,0);
    }
    void retry(DWORD elapsed)
    {
        // Leave the completed route and clock intact, but never compare a
        // pre-load script, pass key or strand counter with the new world.
        const Route route(selected);
        if (!selected.activity && race.phase()==Race::State::Active && race.passedCount()<route.count)
        {
            const auto& step=*route.steps[race.passedCount()];
            if (!step.event()) race.leave(step.checkpoint,false,elapsed);
        }
        baseline=strandBase=armed=false;
        early=flagStep=side.active=0;
        flagBefore=-1;
        previous[0]=script[0]=0;
    }
    void ingest(const Route& route,const Observation& obs,DWORD elapsed)
    {
        if (side.manual || current().completed>=route.count) return;
        const bool changed=baseline && _stricmp(previous,obs.pass)!=0;
        memcpy(previous,obs.pass,sizeof(previous));
        memcpy(script,obs.thread,sizeof(script));
        if (route.activity)
        {
            updateGoal(route,obs,elapsed,changed);
            baseline=true;
            return;
        }
        baseline=true;
        strandPasses(route,obs,elapsed);
        if (race.passedCount()>=route.count) return;
        const auto& expected=*route.steps[race.passedCount()];
        const auto id=expected.checkpoint;
        if (changed && obs.pass[0] && !early)
            for (unsigned i=race.passedCount()+1;i<route.count;++i)
                if (!_stricmp(route.steps[i]->pass,obs.pass))
                {
                    early=route.steps[i]->checkpoint;
                    break;
                }
        // A keyless step passes when its value rises to the target from just
        // below it, both seen during this step. A save that already holds
        // the target (or a thread already running) never produces a split.
        const bool flagged=expected.flag!=0 || expected.event();
        const int target=expected.event() ? expected.target : 1;
        const bool flagSet=flagged && flagStep==id && flagBefore==target-1 && obs.value==target;
        if (flagged)
        {
            flagStep=BYTE(id);
            flagBefore=obs.value;
        }
        // Event steps have no attempt thread: active from the previous split,
        // they never fail and only split on their transition.
        if (expected.event())
        {
            if (race.phase()==Race::State::Between) race.enter(id,elapsed);
            if (flagSet && race.leave(id,true,elapsed) && early==id) early=0;
            return;
        }
        // A matching pass requires a previously observed active attempt.
        // On the last frame the game may already have removed the script.
        if (race.phase()==Race::State::Active)
        {
            if (flagged ? flagSet : changed && !_stricmp(expected.pass,obs.pass))
            {
                if (race.leave(id,true,elapsed) && early==id) early=0;
            }
            else if (!obs.active)
                race.leave(id,false,elapsed);
        }
        else if (obs.active)
            race.enter(id,elapsed);
    }
    BYTE passedEarly() const { return early; }
    void trace(char (&text)[48]) const
    {
        sprintf_s(text,"Script: %.8s    Pass: %.8s",script[0] ? script : "-",
            previous[0] ? previous : "-");
    }
    Progress current() const
    {
        if (selected.activity || side.manual) return side;
        const auto n=race.passedCount();
        return {n ? DWORD(race.split(n-1)) : 0,BYTE(n),
            BYTE(race.phase()==Race::State::Active),
            WORD((std::min)(65535u,race.failedCount()))};
    }
    Progress tick(DWORD now,DWORD id,Segment plan,const Route& route,
                  LONG elapsed,bool participant,bool native,bool manual=false)
    {
        if (!participant || elapsed<0 || !plan.first)
        {
            if (epoch) *this=MissionTracker{};
            return {};
        }
        if (epoch!=id || !(selected==plan)) begin(id,plan,route);
        const auto p=current();
        if (!native && !p.manual && p.completed<route.count && (!baseline || now-lastPoll>=25 || manual))
        {
            lastPoll=now;
            Observation obs{};
            if (observe(*route.steps[p.completed],obs) && observeGoal(route.activity,obs,p.active!=0) &&
                (route.activity || observeStrands(route,obs)))
                ingest(route,obs,DWORD(elapsed));
        }
        const auto after=current();
        if (manual && !native && !after.manual &&
            ((!route.autoFinish && after.completed==route.count) ||
             (route.activity==RaceWin && !after.completed)))
            side={DWORD(elapsed),BYTE(route.count),0,after.failures,1};
        return current();
    }
};
}
