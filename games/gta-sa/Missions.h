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
    {131,"BCOUR","","LS Courier"},{13,"CPRACE","","Tournament win"},
    {122,"AMBULAN","","Paramedic levels"},{0,"","","Tags"},{0,"","","Snapshots"},
    {0,"","","Horseshoes"},{0,"","","Oysters"},{0,"","","Collectibles"},{0,"","","Unique stunts"},
    {13,"CPRACE","","Race tournament"}
};
static_assert(std::size(activities)==std::size(goals));

// One CPRACE step per native course. $RACES_WON[n] ($2300+n) only rises on
// a first win, so it cannot finish a tournament leg by itself.
inline const Mission* tournamentStep(int id)
{
    static const auto table=[] {
        std::array<Mission,tournament::courseCount> t{};
        for (BYTE i=0;i<tournament::courseCount;++i)
            t[i]={1,"CPRACE","",tournament::courses[i].name,WORD(2300+i),Step::Counter};
        return t;
    }();
    return tournament::course(id) ? &table[id] : nullptr;
}

constexpr unsigned maxProgress=goals[AllCollectibles].maximum;
static_assert(maxProgress>=missionCount);
struct Route
{
    const Mission* steps[maxProgress]{};
    unsigned count{};
    bool autoFinish{};
    BYTE activity{};
    const Mission* event{};     // one race, stadium event or school
    Route()=default;
    // Tournament legs have no manual finish: only the verified native
    // finish may advance the shared list.
    bool allowsManual() const { return !autoFinish || activity==RaceWin; }
    bool showSplits() const { return !activity; }
    // A tournament route is one step: the given leg of the race list.
    explicit Route(Segment segment,unsigned leg=0)
    {
        if (!segment.valid() || !segment.first) return;
        if (segment.activity==Tournament && leg>=segment.legs()) return;
        if (segment.activity)
        {
            activity=segment.activity;
            event=activity==RaceWin ? raceEvent(segment.last) :
                activity==Tournament ? tournamentStep(segment.leg(leg)) : nullptr;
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
    // Tournament legs: native race time in ms, from L206 (game time at GO)
    // to now, while racing or finished. -1 otherwise.
    int raceMs=-1;
};

// Reads each route step's strand counter. Steps without one read -1.
inline bool observeStrands(const Route& route,Observation& out)
{
    if (route.activity) return false;
    for (unsigned i=0;i<route.count;++i)
    {
        const auto* s=strandOf(route.steps[i]->checkpoint);
        out.strands[i]=-1;
        if (s && !readAt(0xA49960,4*s->global,out.strands[i])) return false;
    }
    out.strandsRead=true;
    return true;
}

// SA US 1.0 CStats integer IDs (plugin-sdk eStats) and CTagManager.
// Validate each component separately, so a bad read can't finish a set.
inline bool activityStat(unsigned id,int& value)
{
    return readAt(0xB79000,4*(id-120),value) && value>=0;
}
inline bool collectible(BYTE id,int& count)
{
    switch (id)
    {
    case AllTags: if (!readAt(0xA9AD74,0,count)) return false; break;
    case AllSnapshots: if (!activityStat(231,count)) return false; break;
    case AllHorseshoes: if (!activityStat(241,count)) return false; break;
    case AllOysters: if (!activityStat(243,count)) return false; break;
    default: return false;
    }
    return count>=0 && count<=goals[id].maximum;
}

// Use the main.scm completion globals (LiveSplit-ASL GTASA). The last
// level can start long before success, and the script can exit between polls.
inline bool observeGoal(BYTE activity,Observation& out)
{
    if (!activity || activity==RaceWin || activity==Tournament) return true;
    if (activity==Taxi || activity==Trucking)
        return activityStat(activity==Taxi ? 150 : 161,out.value);
    if (activity==AllCollectibles)
    {
        out.value=0;
        for (auto id:{AllTags,AllSnapshots,AllHorseshoes,AllOysters})
        {
            int n{};
            if (!collectible(id,n)) return false;
            out.value+=n;
        }
        return true;
    }
    if (activity==UniqueStunts)
    {
        // Steps 1-69 are landings. Step 70 requires discovering every
        // jump, even if the remaining one was attempted before landing 69.
        int found{},done{};
        if (!activityStat(144,found) || !activityStat(145,done) || found>70 || done>found) return false;
        out.value=done>=69 && found==70 ? 70 : done;
        return true;
    }
    if (activity>=AllTags) return collectible(activity,out.value);

    unsigned flag{},stat{};
    switch (activity)
    {
    case Vigilante: flag=1488; stat=157; break;
    case Paramedic: flag=1487; stat=158; break;
    case Firefighter: flag=1489; stat=159; break;
    case Courier: flag=1992; break; // LS only. The three cities share BCOUR locals.
    default: return false;
    }
    int passed{};
    if (!readAt(0xA49960,4*flag,passed) || passed<0 || passed>2) return false;
    if (passed>=(activity==Firefighter ? 2 : 1)) out.value=goals[activity].maximum;
    else if (stat)
    {
        int level{};
        if (!activityStat(stat,level)) return false;
        out.value=(std::min)(level,11);
    }
    else
    {
        // BCOUR local 872 identifies the shop (1 = LS). Only read the
        // completed returns while BCOUR owns the mission locals. The
        // fourth run still needs the LS completion flag above.
        out.value=0;
        if (out.active)
        {
            int shop{},returns{};
            if (!readAt(0xA48960,4*872,shop)) return false;
            if (shop!=1) return true;
            if (!readAt(0xA48960,4*761,returns) || returns<0 || returns>4) return false;
            out.value=(std::min)(returns,3);
        }
    }
    return true;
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

// Native tournament state of mission 35 (research/phase1-findings.md).
// TRACE sets G121 = 1 and the venue G2209; G352 is the course; CPRACE keeps
// its state in L49: 1 menu, 2 accepted, 3-6 setup, 7-10 countdown (8-10 one
// second each), 11-12 racing (a solo air race goes 10 -> 12), 13 the
// player's final-lap crossing (about 190 ms), 14 results. Confirmed live
// for one air race; road races and failures are still unconfirmed.
// G121 stays 1 after a race: never use it without CPRACE and L49.
namespace native
{
constexpr unsigned tournamentMode=121, tournamentGroup=2209, tournamentCourse=352, raceState=49, raceStart=206,
    countdownDeadline=6960;
constexpr uintptr_t gameTimer=0xB7CB84;    // CTimer::m_snTimeInMilliseconds
enum : int { Countdown=7, LastCount=10, Racing=11, Crossing=12, Finished=13, Results=14 };
}
// value is L49 while CPRACE runs this course from the tournament menu,
// else -1. active only counts an attempt at this course.
inline bool observeTournament(int course,Observation& out)
{
    out={};
    if (!observe(activities[Tournament],out)) return false;
    out.value=-1;
    const auto* c=tournament::course(course);
    if (!out.active || !c) { out.active=false; return true; }
    int mode{},group{},selected{},state{};
    if (!readAt(0xA49960,4*native::tournamentMode,mode) || !readAt(0xA49960,4*native::tournamentGroup,group) ||
        !readAt(0xA49960,4*native::tournamentCourse,selected) || !readAt(0xA48960,4*native::raceState,state))
        return false;
    if (mode==1 && group==c->venue && selected==course && state>=1 && state<=native::Results) out.value=state;
    out.active=out.value>=0;
    // Game time minus L206 matched the solo race timer to one frame live.
    int start{},clock{};
    if (out.value>=native::Racing && readAt(0xA48960,4*native::raceStart,start) &&
        readAt(native::gameTimer,0,clock) && start>0 && clock>=start)
        out.raceMs=clock-start;
    return true;
}
inline int routeCourse(const Route& route)
{
    return route.activity==Tournament && route.event ? int(route.event->flag)-2300 : -1;
}

using Progress=RaceProgress<maxProgress>;
using SplitLog=SplitHistory<maxProgress>;
using Board=Standings<Route,maxProgress>;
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
    // A tournament finish needs a racing state seen in this attempt, so a
    // stale results screen or an earlier attempt never counts.
    bool raceSeen{};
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
        if (!baseline) initial=obs.value;
        // A fresh run always starts at zero. The first sample can already
        // include progress after a skip or a delayed frame.
        int value=obs.value;
        if (activity==Trucking) value-=initial;
        else if (activity==RaceWin && route.event)
            value=initial==0 && obs.value>0 ? 1 : 0;
        else if (activity==RaceWin)
            value=side.active && changed && raceWin(obs.pass) ? 1 : 0;
        // The player's own final-lap crossing (13), or results (14) if the
        // one-tick crossing state fell between polls. Never the pass key or
        // the first-win global, which a repeat or lower place leaves alone.
        else if (activity==Tournament)
        {
            if (obs.value==native::Racing || obs.value==native::Crossing) raceSeen=true;
            value=raceSeen && (obs.value==native::Finished || obs.value==native::Results) ? 1 : 0;
            // Score the native race time, so the countdown left after the
            // shared GO never counts. At results (13 missed between polls)
            // it is late by at most the ~190 ms that 13 lasts.
            if (value>side.completed && obs.raceMs>=0)
            {
                side.completed=1;
                side.split=DWORD(obs.raceMs);
            }
        }
        if (value>side.completed)
        {
            side.completed=BYTE((std::min)(int(route.count),value));
            side.split=elapsed;
        }
        if (side.active && !obs.active)
        {
            if (side.failures<65535 && activity!=Taxi && activity!=Trucking && side.completed<route.count) ++side.failures;
        }
        side.active=BYTE(obs.active && side.completed<route.count);
    }
public:
    void begin(DWORD id, Segment plan,const Route& route)
    {
        *this=MissionTracker{};
        epoch=id;
        selected=plan;
        if (route.activity) return;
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
        baseline=strandBase=raceSeen=false;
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
            const bool read=route.activity==Tournament ? observeTournament(routeCourse(route),obs) :
                ((route.activity>=AllTags && route.activity<=UniqueStunts) || observe(*route.steps[p.completed],obs)) &&
                observeGoal(route.activity,obs) && (route.activity || observeStrands(route,obs));
            if (read) ingest(route,obs,DWORD(elapsed));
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
