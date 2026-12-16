#pragma once
#include "Segment.h"
#include "Telemetry.h"
#include <algorithm>
#include <cstring>

namespace ghost
{
struct Mission
{
    BYTE checkpoint;
    const char* thread;
    const char* pass;
    const char* title;
};

// GTA SA 1.0 US. Checkpoint numbers are route positions, not SCM IDs.
// Keys come from opcode 0318. The same script can report two different keys.
inline constexpr Mission missions[] = {
    {2, "INTRO2", "INTRO_2", "Ryder"},
    {3, "SWEET1", "SWEET_1", "Tagging up Turf"},
    {4, "SWEET1B", "SWEET1B", "Cleaning the Hood"},
    {5, "SWEET3", "SWEET_3", "Drive-thru"},
    {6, "SWEET2", "SWEET_2", "Nines and AK's"},
    {7, "TWAR7", "SMOKE_1", "OG Loc"},
    {8, "MUSIC1", "STRAP_1", "Life's a Beach"},
    {9, "SMOKE2", "SMOKE_2", "Running Dog"},
    {10, "SWEET4", "SWEET_4", "Drive-By"},
    {11, "HOODS5", "SWEET_5", "Sweet's Girl"},
    {12, "SWEET6", "SWEET_6", "Cesar Vialpando"},
    {13, "CPRACE", "CESAR_1", "High Stakes, Low-rider"},
    {14, "MUSIC2", "STRAP_2", "Madd Dogg's Rhymes"},
    {15, "MUSIC3", "STRAP_3", "Management Issues"},
    {16, "CRASH1", "CRASH_1", "Burning Desire"},
    {17, "SMOKE3", "SMOKE_3", "Wrong Side of the Tracks"},
    {18, "DRUGS1", "SMOKE_4", "Just Business"},
    {19, "CRASH4", "CRASH_2", "Doberman"},
    {20, "DRUGS3", "CRASH_3", "Gray Imports"},
    {21, "SWEET7", "SWEET_7", "Los Sepulcros"},
    {22, "GUNS1", "RYDER_1", "Home Invasion"},
    {24, "MUSIC5", "STRAP_4", "House Party"},
    {25, "RYDER3", "RYDER_3", "Catalyst"},
    {26, "RYDER2", "RYDER_2", "Robbing Uncle Sam"},
    {27, "DRUGS4", "LA1FIN1", "Reuniting the Families"},
    {28, "LA1FIN2", "LA1FIN2", "The Green Sabre"},
    {29, "BCRASH1", "BCRASH1", "Badlands"},
    {31, "CAT3", "CAT_3", "Tanker Commander"},
    {32, "TRUTH1", "TRUTH_1", "Body Harvest"},
    {35, "CAT2", "CAT_2", "Small Town Bank"},
    {36, "CAT1", "CAT_1", "Local Liquor Store"},
    {37, "CAT4", "CAT_4", "Against All Odds"},
    {38, "BCESAR4", "BCESAR4", "Wu Zi Mu"},
    {39, "BCESAR4", "BCES4_2", "Farewell, my love..."},
    {41, "TRUTH2", "TRUTH_2", "Are you going to San Fierro?"},
    {42, "GARAG1", "GAR_1", "Wear Flowers in your Hair"},
    {43, "SCRASH3", "SCRA_1", "555 WE TIP"},
    {44, "DECON", "GAR_2", "Deconstruction"},
    {45, "SYN1", "SYND_1", "Photo Opportunity"},
    {48, "SYN2", "SYND_2", "Jizzy"},
    {49, "WUZI1", "WUZI_1", "Mountain Cloud Boys"},
    {50, "FARLIE4", "FAR_4", "Ran Fa Li"},
    {51, "DRIV2", "FAR_2", "T-Bone Mendez"},
    {52, "DRIV3", "FAR_3", "Mike Toreno"},
    {53, "DRIV6", "FAR_5", "Lure"},
    {55, "SYN3", "SYND_3", "Outrider"},
    {56, "SCRASH2", "SCRA_2", "Snail Trail"},
    {58, "SYND4", "SYND_4", "Ice Cold Killa"},
    {60, "WUZI2", "WUZI_2", "Amphibious Assault"},
    {61, "SYN5", "SYND_5", "Pier 69"},
    {63, "SYN6", "SYND_6", "Toreno's Last Flight"},
    {64, "WUZI5", "WUZI_4", "The Da Nang Thang"},
    {65, "SYN7", "SYND_7", "Yay Ka-Boom-Boom"},
    {67, "TORENO1", "DESERT1", "Monster"},
    {68, "TORENO2", "DESERT2", "Highjack"},
    {69, "DES3", "DESERT3", "Interdiction"},
    {70, "DESERT4", "DESERT4", "Verdant Meadows"},
    {71, "DESERT5", "DESERT5", "Learning to Fly"},
    {72, "DESERT6", "DESERT6", "N.O.E."},
    {73, "DESERT9", "DESERT9", "Stowaway"},
    {75, "CASINO1", "CASINO1", "Fender Ketchup"},
    {76, "CASINO2", "CASEEN2", "Explosive Situation"},
    {77, "CASINO3", "CASINO3", "You've had your Chips"},
    {78, "CASINO4", "CASINO4", "Don Peyote"},
    {79, "CASINO5", "CASINO5", "Intensive Care"},
    {80, "CASINO6", "CASINO6", "The Meat Business"},
    {81, "CASINO7", "CASINO7", "Fish in a Barrel"},
    {82, "DOC2", "DOC_2", "Madd Dogg"},
    {84, "CASINO9", "CASINO9", "Freefall"},
    {86, "VCRASH1", "VCRASH1", "Misappropriation"},
    {88, "MAF4", "DESERT8", "Black Project"},
    {89, "VCR2", "VCRASH2", "High Noon"},
    {90, "DES10", "DESER10", "Green Goo"},
    {92, "CASIN10", "CASIN10", "Saint Mark's Bistro"},
    {94, "MANSIO1", "MAN_1", "A Home In The Hills"},
    {95, "MANSIO2", "MAN_2", "Vertical Bird"},
    {97, "MANSIO3", "MAN_3", "Home Coming"},
    {98, "GROVE1", "GROVE_1", "Beat Down on B Dup"},
    {100, "GROVE2", "GROVE_2", "Grove 4 Life"},
    {102, "MANSON5", "MAN_5", "Cut Throat Business"},
    {104, "RIOT1", "RIOT_1", "Riot"},
    {105, "RIOT2", "RIOT_2", "Los Desperados"},
    {107, "FINALEC", "RIOT_4", "End Of The Line"},
};
constexpr unsigned missionCount=unsigned(std::size(missions));

inline int canonical(int n)
{
    switch (n)
    {
    case 23: case 40: case 54: case 57: case 59: case 62: case 66:
    case 74: case 83: case 85: case 87: case 91: case 93: case 96: case 103:
        return n+1;
    case 106: case 108: case 109: return 107;
    default: return n;
    }
}

struct Route
{
    const Mission* steps[missionCount]{};
    unsigned count{};
    bool autoFinish{};
    explicit Route(Segment segment)
    {
        if (!segment.valid() || !segment.first) return;
        const auto first=canonical(segment.first), last=canonical(segment.last);
        for (const auto& mission:missions)
            if (mission.checkpoint>=first && mission.checkpoint<=last)
                steps[count++]=&mission;
        autoFinish=count && steps[count-1]->checkpoint==last;
    }
};

struct Observation
{
    char pass[9]{};
    bool active{};
    char thread[9]{};
};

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
        if (!slot.raw[0xC4] || !slot.raw[0xDC]) continue;
        memcpy(out.thread,slot.raw+8,8);
        if (!_strnicmp(out.thread,expected.thread,8))
        {
            out.active=true;
            break;
        }
    }
    return true;
}

struct Progress
{
    DWORD split{};
    BYTE completed{}, active{};
    WORD failures{};
    bool valid() const
    {
        return completed<=missionCount && active<=1 && split<=86400000 &&
            (completed || !split);
    }
};
static_assert(sizeof(Progress)==8);

class MissionTracker
{
    Race race;
    DWORD epoch{}, lastPoll{};
    Segment selected{};
    bool baseline{};
    char previous[9]{}, script[9]{};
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
    void ingest(const Route& route,const Observation& obs,DWORD elapsed)
    {
        if (race.passedCount()>=route.count) return;
        const auto& expected=*route.steps[race.passedCount()];
        const bool changed=baseline && _stricmp(previous,obs.pass)!=0;
        memcpy(previous,obs.pass,sizeof(previous));
        memcpy(script,obs.thread,sizeof(script));
        baseline=true;
        const auto id=expected.checkpoint;
        // A matching pass requires a previously observed active attempt.
        // On the last frame the game may already have removed the script.
        if (race.phase()==Race::State::Active)
        {
            if (changed && !_stricmp(expected.pass,obs.pass))
                race.leave(id,true,elapsed);
            else if (!obs.active)
                race.leave(id,false,elapsed);
        }
        else if (obs.active)
            race.enter(id,elapsed);
    }
    void trace(char (&text)[48]) const
    {
        sprintf_s(text,"Script: %.8s    Pass: %.8s",script[0] ? script : "-",
            previous[0] ? previous : "-");
    }
    Progress current() const
    {
        const auto n=race.passedCount();
        return {n ? DWORD(race.split(n-1)) : 0,BYTE(n),
            BYTE(race.phase()==Race::State::Active),
            WORD((std::min)(65535u,race.failedCount()))};
    }
    Progress tick(DWORD now,DWORD id,Segment plan,const Route& route,
                  LONG elapsed,bool participant,bool native)
    {
        if (!participant || elapsed<0 || !route.count)
        {
            if (epoch) *this=MissionTracker{};
            return {};
        }
        if (epoch!=id || !(selected==plan)) begin(id,plan,route);
        if (!native && race.passedCount()<route.count && (!baseline || now-lastPoll>=25))
        {
            lastPoll=now;
            Observation obs{};
            if (observe(*route.steps[race.passedCount()],obs)) ingest(route,obs,DWORD(elapsed));
        }
        return current();
    }
};

struct Board
{
    struct Row { int slot; Progress progress; bool offline; };
    Row rows[8]{};
    unsigned count{};
    Route route{Segment{}};
    int local{};
    char finish[48]{}, diagnostic[48]{};

    void add(int slot,Progress p,bool offline)
    {
        if (count>=8 || !p.valid() || p.completed>route.count) return;
        rows[count++]={slot,p,offline};
    }
    void rank()
    {
        std::sort(rows,rows+count,[](const Row& a,const Row& b) {
            if (a.offline!=b.offline) return !a.offline;
            if (a.progress.completed!=b.progress.completed)
                return a.progress.completed>b.progress.completed;
            if (a.progress.split!=b.progress.split)
                return a.progress.split<b.progress.split;
            return a.slot<b.slot;
        });
        for (unsigned i=0;i<count;++i)
        {
            const auto& row=rows[i];
            if (row.slot==local && route.autoFinish && row.progress.completed==route.count)
            {
                const auto t=row.progress.split;
                sprintf_s(finish,"FINISH  %02lu:%02lu.%03lu%s",t/60000,t/1000%60,t%1000,
                    local==0 ? "  CTRL+F10 RESET" : "");
            }
        }
    }
};
}
