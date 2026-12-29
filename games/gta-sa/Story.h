#pragma once
#include "core/WindowsApi.h"
#include "Race.h"
#include <array>
#include <algorithm>
#include <iterator>

namespace ghost
{
// Script: the thread runs the attempt; it passes on its key, or on flag
// rising from 0 to 1. Event steps have no attempt thread: they are active
// from the previous split and pass on a transition seen during the race:
//   Counter  global `flag` rises from target-1 to target
//   Busted   the player's ped state becomes arrested (63)
//   Starts   the `thread` script starts after it was seen not running
// Split rules match the SA LiveSplit autosplitter (tduva/LiveSplit-ASL).
enum class Step : BYTE { Script, Counter, Busted, Starts };
struct Mission
{
    BYTE checkpoint;
    const char* thread;
    const char* pass;
    const char* title;
    WORD flag{};
    Step kind=Step::Script;
    BYTE target=1;
    bool event() const { return kind!=Step::Script; }
};

// GTA SA 1.0 US. Story IDs are route positions, not SCM IDs.
// Keys come from opcode 0318. The same script can report two different keys.
// A step without a key names a main.scm global that only its success path
// sets to one. King in Exile (CATCUT) sets $2163 just before cleanup.
inline constexpr Mission missions[] = {
    {1, "INTRO1", "INTRO_1", "Big Smoke"},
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
    {30, "", "", "Busted warp 1", 0, Step::Busted},
    {31, "CAT3", "CAT_3", "Tanker Commander"},
    {32, "TRUTH1", "TRUTH_1", "Body Harvest"},
    {33, "CATCUT", "", "King in Exile", 2163},
    {34, "", "", "Busted warp 2", 0, Step::Busted},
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
    // $SYNDICATE_TOTAL_PASSED_MISSIONS: 2 at the Jizzy mission start.
    {47, "", "", "Jizzy (cutscene)", 545, Step::Counter, 2},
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
    {99, "GROVE2", "", "Gang territories 1", 0, Step::Starts},
    {100, "GROVE2", "GROVE_2", "Grove 4 Life"},
    {101, "MANSON5", "", "Gang territories 2", 0, Step::Starts},
    {102, "MANSON5", "MAN_5", "Cut Throat Business"},
    {104, "RIOT1", "RIOT_1", "Riot"},
    {105, "RIOT2", "RIOT_2", "Los Desperados"},
    {107, "FINALEA", "", "End of the Line Part 1",629,Step::Counter,3},
    {108, "FINALEB", "", "End of the Line Part 2",629,Step::Counter,4},
    {109, "FINALEC", "RIOT_4", "End of the Line Part 3"},
    {110, "ZERO1", "ZERO_1", "Air Raid"},
    {111, "ZERO2", "ZERO_2", "Supply Lines"},
    {112, "ZERO4", "ZERO_4", "New Model Army"},
    {113, "STEAL1", "STEAL_1", "Zeroing In"},
    {114, "STEAL2", "STEAL_2", "Test Drive"},
    {115, "STEAL4", "STEAL_4", "Customs Fast Track"},
    {116, "STEAL5", "STEAL_5", "Puncture Wounds"},
    {117, "HEIST1", "HEIST_1", "Architectural Espionage"},
    {118, "HEIST3", "HEIST_3", "Key to Her Heart"},
    {119, "HEIST2", "HEIST_2", "Dam and Blast"},
    {120, "HEIST4", "HEIST_4", "Cop Wheels"},
    {121, "HEIST5", "HEIST_5", "Up, Up and Away!"},
    {122, "HEIST9", "HEIST_9", "Breaking the Bank at Caligula's"},
};
constexpr unsigned missionCount=unsigned(std::size(missions));
constexpr unsigned missionLimit=missions[missionCount-1].checkpoint+1;
// The packet fits the longer of the two packs, including intermediate splits.
constexpr unsigned maxStorySplits=92;

// Strand counters: the main.scm global a step's pass raises and the value
// it reaches, as the SA LiveSplit autosplitter splits on them (global
// index = (autosplitter address - 0x649960) / 4). A duped mission passes
// twice and raises its strand by two, so the next mission of that strand
// is skipped without being played; its counter still says it is done.
// Learning to Fly uses its own flag $87 ($MISSION_LEARNING_TO_FLY_PASSED):
// a Verdant Meadows dupe raises the Toreno counter past it, but the school
// still has to be flown. Wu Zi Mu and Farewell keep key-only detection;
// event steps and King in Exile's flag are separate.
struct Strand
{
    BYTE checkpoint;
    WORD global;
    BYTE value;
};
inline constexpr Strand strands[]={
    {1,448,1},
    {2,448,2},
    {3,452,1},
    {4,452,2},
    {5,452,3},
    {6,452,4},
    {7,454,1},
    {8,455,1},
    {9,454,2},
    {10,452,5},
    {11,452,6},
    {12,452,7},
    {13,457,1},
    {14,455,2},
    {15,455,3},
    {16,456,1},
    {17,454,3},
    {18,454,4},
    {19,452,8},
    {20,456,2},
    {21,452,9},
    {22,453,1},
    {24,455,5},
    {25,453,2},
    {26,453,3},
    {27,458,1},
    {28,458,2},
    {29,493,1},
    {31,716,1},
    {32,491,1},
    {33,2163,1},
    {35,715,1},
    {36,714,1},
    {37,717,1},
    {41,491,2},
    {42,541,1},
    {43,546,1},
    {44,541,2},
    {45,545,1},
    {47,545,2},
    {48,545,3},
    {49,543,1},
    {50,543,2},
    {51,545,4},
    {52,545,5},
    {53,543,3},
    {55,545,6},
    {56,546,2},
    {58,545,7},
    {60,543,4},
    {61,545,8},
    {63,545,9},
    {64,543,5},
    {65,545,10},
    {67,593,1},
    {68,593,2},
    {69,593,3},
    {70,593,4},
    {71,87,1},
    {72,593,6},
    {73,593,7},
    {75,597,1},
    {76,597,2},
    {77,597,3},
    {78,597,4},
    {79,597,5},
    {80,597,6},
    {81,597,7},
    {82,599,1},
    {84,597,8},
    {86,598,1},
    {88,593,8},
    {89,598,2},
    {90,593,9},
    {92,597,9},
    {94,626,1},
    {95,626,2},
    {97,626,3},
    {98,627,1},
    {100,627,2},
    {102,626,4},
    {104,629,1},
    {105,629,2},
    {107,629,3},{108,629,4},{109,629,5},
    {110,542,1},{111,542,2},{112,542,3},
    {113,544,1},{114,544,2},{115,544,3},{116,544,4},
    {117,600,1},{118,600,2},{119,600,3},{120,600,4},{121,600,5},{122,600,6}
};
inline const Strand* strandOf(int checkpoint)
{
    for (const auto& s:strands)
        if (s.checkpoint==checkpoint) return &s;
    return nullptr;
}

// NMG save numbers and story split IDs are separate. Events between saves
// still count in a range. G629 advances once per finale part.
inline constexpr BYTE checkpointSplits[]={
    0,1,
    2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,24,25,26,27,28, // Los Santos
    29,31,32,35,36,37,38,39,41,                                           // Badlands
    42,43,44,45,48,49,50,51,52,53,55,56,58,60,61,63,64,65,               // San Fierro
    67,68,69,71,72,73,                                                    // Desert
    75,76,77,78,79,80,82,84,86,88,89,90,92,94,                           // Las Venturas
    95,97,98,99,100,101,102,104,105,107,108,109,                         // Return to Los Santos
    110,111,112,113,114,115,116,117,118,119,120,121,122                   // Zero, Cesar, Heist
};
inline constexpr int canonical(int number)
{
    return unsigned(number)<std::size(checkpointSplits) ? checkpointSplits[number] : 0;
}

inline constexpr int saveForSplit(int id)
{
    for (int n=1;n<int(std::size(checkpointSplits));++n)
        if (canonical(n)==id) return n;
    return 0;
}

inline const Mission* storyMission(int checkpoint)
{
    static constexpr auto table=[] {
        std::array<const Mission*,missionLimit> result{};
        for (const auto& m:missions) result[m.checkpoint]=&m;
        return result;
    }();
    return unsigned(checkpoint)<table.size() ? table[checkpoint] : nullptr;
}

// Only canonical, individually observable passes go on the wire. The
// starting checkpoint can still be an alternate setup or a manual step.
struct StoryOrder
{
    BYTE count{};
    std::array<BYTE,maxStorySplits> ids{};

    bool operator==(const StoryOrder& b) const { return count==b.count && ids==b.ids; }
    bool valid() const
    {
        if (count>ids.size()) return false;
        bool seen[missionLimit]{};
        for (unsigned i=0;i<ids.size();++i)
        {
            const BYTE id=ids[i];
            if (i>=count) { if (id) return false; continue; }
            if (id>=std::size(seen) || seen[id] || !storyMission(id)) return false;
            seen[id]=true;
        }
        return true;
    }
    static StoryOrder range(int first,int last)
    {
        StoryOrder order;
        if (sideMission(first)!=sideMission(last)) return {};
        const int from=canonical(first), to=canonical(last);
        for (const auto& m:missions)
            if (m.checkpoint>=from && m.checkpoint<=to && order.count<order.ids.size())
                order.ids[order.count++]=m.checkpoint;
        return order;
    }
    // Cycle over available missions, skipping entries already timed elsewhere.
    BYTE choice(int start,int direction,int distance) const
    {
        int position=0;
        while (position<int(missionCount) && missions[position].checkpoint<start) ++position;
        if (direction>0 && (position==int(missionCount) || missions[position].checkpoint!=start))
            --position;
        // Stay in the selected route even when wrapping or jumping ten splits.
        const bool dlc=start>=canonical(firstSide);
        BYTE last=0;
        for (unsigned n=0;n<missionCount;++n)
        {
            position=(position+direction+int(missionCount))%int(missionCount);
            const auto candidate=missions[position].checkpoint;
            // A saved game has already passed Big Smoke. Only a New Game
            // range can include that split.
            if (candidate==1 || (candidate>=canonical(firstSide))!=dlc) continue;
            if (std::find(ids.begin(),ids.begin()+count,candidate)!=ids.begin()+count) continue;
            last=candidate;
            if (--distance==0) break;
        }
        return last;
    }
};
static_assert(sizeof(StoryOrder)==maxStorySplits+1);
}
