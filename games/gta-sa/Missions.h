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
    {131,"BCOUR","","LS Courier"},{131,"BCOUR","","SF Courier"},{131,"BCOUR","","LV Courier"},
    {13,"CPRACE","","Tournament win"},
    {122,"AMBULAN","","Paramedic levels"},{0,"","","Tags"},{0,"","","Snapshots"},
    {0,"","","Horseshoes"},{0,"","","Oysters"},{0,"","","Collectibles"},{0,"","","Unique stunts"},{0,"","","Hotdogs"},
    {1,"","","Challenges"},{13,"CPRACE","","Race tournament"}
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
    const Mission* event{};     // one race, stadium event, school or challenge
    const SchoolStart* school{};
    Route()=default;
    // Tournament legs have no manual finish: only the verified native
    // finish may advance the shared list.
    bool allowsManual() const { return !autoFinish || activity==RaceWin; }
    bool showSplits() const { return !activity || school; }
    bool canFinish(unsigned completed) const
    {
        return (!autoFinish && completed==count) || (activity==RaceWin && completed<count);
    }
    // A tournament route is one step: the given leg of the race list.
    explicit Route(Segment segment,unsigned leg=0)
    {
        if (!segment.valid() || !segment.first) return;
        if (segment.activity==Tournament && leg>=segment.legs()) return;
        if (segment.activity)
        {
            activity=segment.activity;
            if (segment.downhill())
            {
                count=segment.customChiliad() ? segment.order.count : challenge::event(segment.last)->target;
                for (unsigned i=0;i<count;++i) steps[i]=challenge::course(segment.downhillCourse(i));
                autoFinish=true;
                return;
            }
            event=activity==Challenges ? challenge::event(segment.last) :
                activity==RaceWin ? raceEvent(segment.last) :
                activity==Tournament ? tournamentStep(segment.leg(leg)) : nullptr;
            school=segment.school();
            count=school ? school->count() : activity==Challenges ? event->target : activity==RaceWin ? 1 : segment.last;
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

// A display-only counter for this attempt. A zero total means unavailable.
struct SubProgress
{
    BYTE done{},total{};
    static SubProgress checked(int done,int total)
    {
        if (total<1 || total>255 || done<0 || done>total) return {};
        return {BYTE(done),BYTE(total)};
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
    int raceState=-1;
    int rings=-1;
    unsigned hotdogs{};     // vendors serving CJ right now, one bit each
    DWORD scriptIP{};
    BYTE unlockedTest{},selectedTest{};
    SubProgress sub{};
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

// CStuntJumpManager::Update marks a jump at takeoff (+0x41) and a
// successful landing later (+0x40). Accept only a complete vanilla pool.
inline bool stuntFlags(int& found,int& done)
{
    struct Pool { uintptr_t objects,flags; int capacity; };
    struct Jump { BYTE data[0x40],done,found,pad[2]; };
    static_assert(sizeof(Jump)==0x44);
    uintptr_t address{};
    Pool pool{};
    BYTE flags[256]{};
    Jump jumps[256];
    if (!readAt(0xA9A888,0,address) || !readAt(address,0,pool) ||
        pool.capacity<70 || pool.capacity>256) return false;
    SIZE_T bytes{};
    if (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(pool.flags),flags,pool.capacity,&bytes) ||
        bytes!=SIZE_T(pool.capacity) ||
        !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(pool.objects),jumps,
            sizeof(Jump)*pool.capacity,&bytes) || bytes!=sizeof(Jump)*pool.capacity) return false;
    int total=0,discovered=0,landed=0;
    for (int i=0;i<pool.capacity;++i)
    {
        if (flags[i]&0x80) continue;
        const auto& jump=jumps[i];
        if (jump.found>1 || jump.done>jump.found) return false;
        ++total;
        discovered+=jump.found;
        landed+=jump.done;
    }
    if (total!=70) return false;
    found=discovered;
    done=landed;
    return true;
}

// Every PC hotdog vendor: the 14 chillidogcart objects (model 1340), then the
// 6 parked Hotdog vans (model 588), from the binary IPLs in gta3.img.
// Noodle and ice cream stands also charge $1 but are not hotdogs.
struct HotdogVendor { float x,y; };
inline constexpr unsigned hotdogStands=14;
inline constexpr HotdogVendor hotdogVendors[]={
    {-197.49f,2659.91f},{-799.78f,1624.22f},{-2199.99f,-2386.89f},{-2691.68f,384.49f},
    {-2146.52f,-424.77f},{-2094.23f,-396.46f},{-2036.32f,-396.76f},{2537.82f,2137.12f},
    {2327.86f,2421.25f},{1558.20f,979.45f},{2144.64f,1441.93f},{1589.70f,-1287.27f},
    {1000.48f,-1849.04f},{388.86f,-2071.66f},
    {-291.30f,1731.62f},{-201.59f,2595.97f},{680.84f,1831.32f},{-907.49f,1991.87f},
    {19.70f,-2634.60f},{-2318.85f,-126.67f}
};
static_assert(std::size(hotdogVendors)==goals[AllHotdogs].maximum);

// FODVEND (stands) sets its L1 to 2, HOTDOGV (vans) its L2 to 1, as it takes
// the dollar, and stays there for 3 s. These are streamed scripts with their
// own locals at +0x3C, not missions, so observe() would skip them.
inline bool observeHotdogs(Observation& out)
{
    struct Slot { BYTE raw[0xE0]; };
    Slot pool[96];
    if (!readAt(0xA8B430,0,pool)) return false;
    bool stand{},van{};
    for (const auto& slot:pool)
    {
        if (!slot.raw[0xC4]) continue;
        char name[9]{};
        int locals[3]{};
        memcpy(name,slot.raw+8,8);
        memcpy(locals,slot.raw+0x3C,sizeof(locals));
        stand=stand || (!_stricmp(name,"FODVEND") && locals[1]==2);
        van=van || (!_stricmp(name,"HOTDOGV") && locals[2]==1);
    }
    if (!stand && !van) return true;
    Sample player{};
    if (!sample(0xB7CD98,player)) return false;
    if (player.area) return true;
    // CJ eats beside the vendor. The nearest other $1 stand is 12 m from a
    // hotdog stand. A van can be nudged or driven a little way.
    for (unsigned i=0;i<std::size(hotdogVendors);++i)
    {
        const bool cart=i<hotdogStands;
        const float x=player.position.x-hotdogVendors[i].x, y=player.position.y-hotdogVendors[i].y;
        const float reach=cart ? 5.f : 30.f;
        if ((cart ? stand : van) && x*x+y*y<=reach*reach) out.hotdogs|=1u<<i;
    }
    return true;
}

// Use the main.scm completion globals (LiveSplit-ASL GTASA). The last
// level can start long before success, and the script can exit between polls.
inline bool observeGoal(BYTE activity,Observation& out)
{
    out.sub={};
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
        const bool stats=activityStat(144,found) && activityStat(145,done) && found<=70 && done<=found;
        int discovered{},landed{};
        if (stuntFlags(discovered,landed))
        {
            found=stats ? (std::max)(found,discovered) : discovered;
            done=stats ? (std::max)(done,landed) : landed;
        }
        else if (!stats) return false;
        out.sub=SubProgress::checked(found,70);
        out.active=true;
        out.value=done>=69 && found==70 ? 70 : done;
        return true;
    }
    if (activity==AllHotdogs) return observeHotdogs(out);
    if (activity>=AllTags) return collectible(activity,out.value);

    unsigned flag{},stat{},shopId{},counter{};
    switch (activity)
    {
    case Vigilante: flag=1488; stat=157; break;
    case Paramedic: flag=1487; stat=158; break;
    case Firefighter: flag=1489; stat=159; break;
    case Courier:   flag=1992; shopId=1; counter=761; break;
    case CourierSF: flag=1994; shopId=2; counter=760; break;
    case CourierLV: flag=1993; shopId=3; counter=762; break;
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
        // Current level, independent of the highest-level stat used to split.
        int done{},total{};
        if (out.active && activity==Paramedic && readAt(0xA48960,4*37,total) &&
            total<=12 && readAt(0xA48960,4*46,done))
            out.sub=SubProgress::checked(done,total);
        if (out.active && activity==Firefighter && readAt(0xA48960,4*88,total) &&
            total<=12 && readAt(0xA48960,4*89,done))
            out.sub=SubProgress::checked(done,total);
        if (out.active && activity==Vigilante && readAt(0xA49960,4*8227,total) &&
            total>=1 && total<=12 && readAt(0xA49960,4*8223,done) && done>=0)
        {
            // COPCAR counts all targets this attempt, one on the first
            // level, two on the next, etc. L51 advances between waves.
            int wave{};
            if (readAt(0xA48960,4*51,wave) && wave==total-1)
                out.sub=SubProgress::checked(done-total*(total-1)/2,total);
        }
    }
    else
    {
        // BCOUR local 872 identifies the shop (1 = LS). Only read the
        // completed returns while BCOUR owns the mission locals. The
        // fourth run still needs the city completion flag above.
        out.value=0;
        if (out.active)
        {
            unsigned shop{};
            int returns{};
            if (!readAt(0xA48960,4*872,shop)) return false;
            if (shop!=shopId) return true;
            if (!readAt(0xA48960,4*counter,returns) || returns<0 || returns>4) return false;
            out.value=(std::min)(returns,3);
            // Delivery phase, then the trip back to the shop. Returning
            // advances the main split and starts a fresh set of drops.
            int phase{},done{},total{};
            if (returns<4 && readAt(0xA48960,4*746,phase) && (phase==9 || phase==10 || phase==20) &&
                readAt(0xA48960,4*756,total) && total==3+returns && readAt(0xA48960,4*757,done))
                out.sub=SubProgress::checked(done,total);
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
            memcpy(&out.scriptIP,slot.raw+0x14,sizeof(out.scriptIP));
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

// Shared TV globals are meaningful only while this school's script owns
// them. Unlocks persist across attempts. The separate pass flag ends the run.
inline bool observeSchool(const Route& route,Observation& out)
{
    if (!observe(*route.event,out)) return false;
    int unlocked{},selected{};
    const auto& school=*route.school;
    if (readAt(0xA49960,4*school.unlocked,unlocked))
        out.unlockedTest=school.testNumber(unlocked,false);
    if (out.active && readAt(0xA49960,4*school.selected,selected))
    {
        const auto n=school.testNumber(selected,true);
        if (n<=out.unlockedTest) out.selectedTest=n;
    }
    return true;
}

// Stock US main.scm mission 132 starts at 3056863. MTBIKER yields at
// +103 and +154 before the G1799 branch at +564. Only select a course
// during this setup, never change the layout under a running race.
inline void selectChiliadCourse(BYTE id)
{
    constexpr DWORD mission=0xA7A6A0;
    constexpr BYTE branch[]={0x38,0,2,0x1C,0x1C,4,1};
    BYTE code[sizeof(branch)]{};
    const auto* course=challenge::course(id);
    Observation obs{};
    if (!course || !observe(*course,obs) || !obs.active || !challenge::course(obs.value) ||
        obs.value==id || (obs.scriptIP!=mission+103 && obs.scriptIP!=mission+154) ||
        !readAt(mission,564,code) || memcmp(code,branch,sizeof(code))) return;
    *reinterpret_cast<volatile int*>(0xA49960+4*course->flag)=id;
}

// main.scm mission 133 uses STUNT for both bikes. G726 selects the bike,
// L58 marks the playable phase, L59 counts rings and L187 is the total.
// The last pickup, win and cleanup can all happen between two polls.
// On a repeat the saved flag is already 1. Check the final locals only
// on leaving a matching attempt, before any other mission takes them.
inline bool observeChallenge(BYTE goal,bool wasActive,Observation& out)
{
    const auto* event=challenge::event(goal);
    if (!event || !observe(*event,out)) return false;
    if (goal>=challenge::Chiliad)
    {
        if (out.value<1 || out.value>3) return false;
        // MTBIKER stores CJ's grid slot in L757 when it sets up the
        // bikes. L745[] is indexed by slot, not by race position.
        int phase{},racers{},slot{},done{},total{};
        if (out.active && readAt(0xA48960,4*756,phase) && (phase==7 || phase==8) &&
            readAt(0xA48960,4*92,racers) && racers>=1 && racers<=6 &&
            readAt(0xA48960,4*757,slot) && slot>=0 && slot<racers &&
            readAt(0xA48960,4*700,total) && readAt(0xA48960,4*(745+slot),done))
            out.sub=SubProgress::checked(done,total);
        return true;
    }
    if (!out.active && (!wasActive || out.thread[0])) return true;
    int bike{},playing{},total{},rings{};
    if (!readAt(0xA49960,4*726,bike) || !readAt(0xA48960,4*58,playing) ||
        !readAt(0xA48960,4*187,total) || !readAt(0xA48960,4*59,rings)) return false;
    if (bike!=goal-1 || playing!=1 || total!=event->target || rings<0 || rings>total)
        out.active=false;
    else out.rings=rings;
    return true;
}

// Native tournament state of mission 35.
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
// CPRACE shares the same arrays across road, air and stadium circuits.
// L442 is the player slot. L257[] rolls over each lap, L273[] does not.
inline SubProgress raceCheckpoints()
{
    int state{},racers{},slot{},perLap{},laps{},passed{},finishedLaps{};
    if (!readAt(0xA48960,4*native::raceState,state) || (state!=native::Racing && state!=native::Crossing) ||
        !readAt(0xA48960,4*256,racers) || racers<1 || racers>16 ||
        !readAt(0xA48960,4*442,slot) || slot<0 || slot>=racers ||
        !readAt(0xA48960,4*250,perLap) || perLap<1 || perLap>255 ||
        !readAt(0xA48960,4*224,laps) || laps<1 || laps>255/perLap ||
        !readAt(0xA48960,4*(257+slot),passed) || passed<0 || passed>perLap ||
        !readAt(0xA48960,4*(273+slot),finishedLaps) || finishedLaps<0 || finishedLaps>=laps)
        return {};
    return SubProgress::checked(finishedLaps*perLap+passed,laps*perLap);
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
// Named race goals retain the first-win flag as a fallback if the
// whole finish transition occurred between two observations.
inline bool observeNamedRace(const Mission& event,Observation& out)
{
    if (!observe(event,out)) return false;
    if (!out.active) return true;
    // KICKSTA and BLOOD compare the live score or clock to a record.
    // Reaching the display target alone never awards the race.
    int score{},record{};
    if (event.flag==90)
    {
        if (readAt(0xA49960,4*1804,record) && record>=0 && record<255 &&
            readAt(0xA49960,4*8262,score) && score>=0 && score<=255)
            out.sub=SubProgress::checked((std::min)(score,record+1),record+1);
        return true;
    }
    if (event.flag==1941)
    {
        if (readAt(0xA49960,4*8248,record) && record>0 && record<=255000 && record%1000==0 &&
            readAt(0xA49960,4*8247,score) && score>=0 && score<=record+15000)
            out.sub=SubProgress::checked((std::min)(score,record)/1000,record/1000);
        return true;
    }
    const int id=int(event.flag)-2300;
    if (id<0 || id>26) return true;
    int selected{},state{},mode{},group{};
    const auto* course=tournament::course(id);
    if (!readAt(0xA49960,4*native::tournamentCourse,selected) ||
        !readAt(0xA49960,4*native::tournamentMode,mode) ||
        !readAt(0xA48960,4*native::raceState,state) ||
        (course && !readAt(0xA49960,4*native::tournamentGroup,group))) return false;
    out.active=state>=2 && state<=native::Results && selected==id && (course ? mode==1 && group==course->venue : mode==0);
    if (out.active) out.raceState=state;
    return true;
}
inline int routeCourse(const Route& route)
{
    return route.activity==Tournament && route.event ? int(route.event->flag)-2300 : -1;
}

using Progress=RaceProgress<maxProgress>;
using SplitLog=SplitHistory<maxProgress>;
struct Board : Standings<Route,maxProgress>
{
    BYTE schoolTest[8]{};
    SubProgress sub[8]{};
    const char* subHeading(const Row& row) const
    {
        const auto& p=row.progress;
        if (row.offline || !p.active || p.completed>=route.count || !sub[row.slot&7].total) return nullptr;
        if (courier(route.activity)) return "Drops";
        if (route.activity==UniqueStunts && route.count==70) return "Found";
        if (route.activity==Paramedic) return "Saved";
        if (route.activity==Firefighter) return "Fires";
        if (route.activity==Vigilante) return "Targets";
        const auto thread=route.steps[p.completed]->thread;
        if (!strcmp(thread,"KICKSTA")) return "Points";
        if (!strcmp(thread,"BLOOD")) return "Sec";
        if (!strcmp(thread,"MTBIKER") || !strcmp(thread,"CPRACE")) return "CP";
        return nullptr;
    }
    SubProgress progressFor(const Row& row) const
    {
        return subHeading(row) ? sub[row.slot&7] : SubProgress{};
    }
    const char* task(const Row& row) const
    {
        if (row.progress.completed>=route.count) return "";
        if (!route.school) return route.steps[row.progress.completed]->title;
        const BYTE test=schoolTest[row.slot&7];
        const unsigned index=row.progress.active && test && test<=route.count ?
            unsigned(test-1) : unsigned(row.progress.completed);
        return route.school->tests[index].title;
    }
};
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
    SubProgress sub{};
    int initial{};
    BYTE schoolTest{},initialTest{};
    bool downhillCleanup{};
    // A tournament finish needs a racing state seen in this attempt, so a
    // stale results screen or an earlier attempt never counts.
    bool raceSeen{};
    int manualCourse=-1;
    unsigned hotdogs{};     // vendors already bought from this race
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

    void updateChallenge(const Route& route,const Observation& obs,DWORD elapsed)
    {
        const bool ended=side.active && !obs.active;
        bool won=false;
        if (selected.downhill())
        {
            // MTBIKER advances the selector before leaving. Its remaining
            // cleanup frames do not start an attempt at the next course.
            if (downhillCleanup)
            {
                downhillCleanup=obs.active;
                return;
            }
            const int expected=selected.downhillCourse(side.completed);
            won=side.active && obs.value==expected%3+1;
            if (won)
            {
                ++side.completed;
                side.split=elapsed;
                downhillCleanup=obs.active;
            }
            else if (ended && side.failures<65535) ++side.failures;
            side.active=BYTE(!won && obs.active && obs.value==expected);
            return;
        }
        else
        {
            // G2795/G2796 rise on a first win. An old flag alone is never
            // a finish. A fresh attempt starts with its own ring count.
            won=baseline && obs.value==1 && (!initial ||
                (side.active && obs.rings==int(route.count)));
            const BYTE count=won ? BYTE(route.count) :
                obs.active && obs.rings>0 ? BYTE((std::min)(obs.rings,int(route.count)-1)) : 0;
            if (count!=side.completed) side.split=count ? elapsed : 0;
            side.completed=count;
        }
        if (ended && !won && side.failures<65535) ++side.failures;
        side.active=BYTE(obs.active && !won && side.completed<route.count);
    }

    bool crossedFinish(int state)
    {
        if (state==native::Racing || state==native::Crossing) raceSeen=true;
        else if (state!=native::Finished && state!=native::Results) raceSeen=false;
        return raceSeen && (state==native::Finished || state==native::Results);
    }

    void updateGoal(const Route& route,const Observation& obs,DWORD elapsed,bool changed)
    {
        if (side.completed>=route.count || side.manual) return;
        const auto activity=route.activity;
        if (!baseline) initial=obs.value-(activity==Trucking ? side.completed : 0);
        if (activity==Challenges) { updateChallenge(route,obs,elapsed); return; }
        // A fresh run always starts at zero. The first sample can already
        // include progress after a skip or a delayed frame.
        int value=obs.value;
        if (activity==Trucking) value-=initial;
        else if (route.school)
        {
            // Moving the TV cursor (including replays) changes the label
            // only. Splits require a new unlock or the final school pass.
            if (!baseline) initialTest=obs.unlockedTest;
            schoolTest=obs.active ? obs.selectedTest : 0;
            value=0;
            if (!initial && obs.value>0) value=int(route.count);
            else if (!initial && obs.unlockedTest>initialTest && obs.unlockedTest<=route.count)
                value=obs.unlockedTest-1;
        }
        else if (activity==RaceWin && route.event)
            value=crossedFinish(obs.raceState) || (initial==0 && obs.value>0) ? 1 : 0;
        else if (activity==RaceWin)
            value=side.active && changed && raceWin(obs.pass) ? 1 : 0;
        // The player's own final-lap crossing (13), or results (14) if the
        // one-tick crossing state fell between polls. Never the pass key or
        // the first-win global, which a repeat or lower place leaves alone.
        else if (activity==Tournament)
        {
            value=crossedFinish(obs.value) ? 1 : 0;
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
    int lastCourse() const { return manualCourse; }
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
        baseline=strandBase=raceSeen=downhillCleanup=false;
        if (selected.ringChallenge() && side.completed<route.count)
        {
            if (side.active && side.failures<65535) ++side.failures;
            side.completed=0;
            side.split=0;
        }
        early=flagStep=side.active=schoolTest=0;
        sub={};
        flagBefore=-1;
        previous[0]=script[0]=0;
    }
    void ingest(const Route& route,const Observation& obs,DWORD elapsed)
    {
        sub=obs.active ? obs.sub : SubProgress{};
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
    SubProgress currentSub() const { return current().active ? sub : SubProgress{}; }
    BYTE currentTest() const { return side.active ? schoolTest : 0; }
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
            const bool read=route.activity==Challenges ? observeChallenge(plan.last,p.active!=0,obs) :
                route.activity==Tournament ? observeTournament(routeCourse(route),obs) :
                route.school ? observeSchool(route,obs) :
                route.activity==RaceWin && route.event ? observeNamedRace(*route.event,obs) :
                ((route.activity>=AllTags && route.activity<=AllHotdogs) || observe(*route.steps[p.completed],obs)) &&
                observeGoal(route.activity,obs) && (route.activity || observeStrands(route,obs));
            if (read)
            {
                if (route.activity==AllHotdogs)
                {
                    hotdogs|=obs.hotdogs;
                    for (unsigned left=hotdogs;left;left&=left-1) ++obs.value;
                }
                if (obs.active && !_stricmp(obs.thread,"CPRACE"))
                {
                    obs.sub=raceCheckpoints();
                    // "Any race win" has no course in its setup. Remember
                    // the runner's actual choice, never the menu cursor.
                    if (route.activity==RaceWin && !route.event)
                    {
                        int courseId{},mode{},group{},state{};
                        if (readAt(0xA49960,4*native::tournamentCourse,courseId) &&
                            readAt(0xA49960,4*native::tournamentMode,mode) && mode==1 &&
                            readAt(0xA49960,4*native::tournamentGroup,group) &&
                            readAt(0xA48960,4*native::raceState,state) && state>=2 && state<=native::Crossing)
                            if (const auto* c=tournament::course(courseId); c && group==c->venue) manualCourse=courseId;
                    }
                }
                ingest(route,obs,DWORD(elapsed));
            }
            else sub={};
        }
        const auto after=current();
        if (manual && !native && !after.manual && route.canFinish(after.completed))
            side={DWORD(elapsed),BYTE(route.count),0,after.failures,1};
        return current();
    }
};
}
