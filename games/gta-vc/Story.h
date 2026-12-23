#pragma once
#include "core/WindowsApi.h"
#include <array>
#include <algorithm>
#include <iterator>

namespace ghost
{
// Each mission sets its own main.scm global to 1 when it is passed, and a
// step passes when that global rises during the race. A duped or instapassed
// mission raises the same global, so it needs no special case. The globals
// were read from the stock main.scm and checked against ordered Any% saves.
struct Mission
{
    BYTE checkpoint;        // one-based position in this list, sent on the wire
    const char* thread;     // script name while an attempt runs
    const char* title;
    WORD flag;
};

// The usual Any% order first, then the rest of the story by contact.
inline constexpr Mission missions[] = {
    {1, "LAWYER1", "The Party", 224},
    {2, "LAWYER2", "Back Alley Brawl", 225},
    {3, "LAWYER3", "Jury Fury", 226},
    {4, "LAWYER4", "Riot", 227},
    {5, "GENERL1", "Treacherous Swine", 229},
    {6, "COL2", "Mall Shootout", 230},
    {7, "GENERL3", "Guardian Angels", 231},
    {8, "BARON1", "The Chase", 235},
    {9, "BARON2", "Phnom Penh '86", 236},
    {10, "BARON3", "The Fastest Boat", 237},
    {11, "BARON4", "Supply & Demand", 238},
    {12, "COL_4", "Sir, Yes Sir!", 232},
    {13, "KENT1", "Death Row", 242},
    {14, "BARON5", "Rub Out", 239},
    {15, "PROTEC1", "Shakedown", 266},
    {16, "PROTEC2", "Bar Brawl", 267},
    {17, "PROTEC3", "Cop Land", 268},
    {18, "COUNT1", "Spilling the Beans", 272},
    {19, "COUNT2", "Hit the Courier", 273},
    {20, "CAP_1", "Cap the Collector", 269},
    {21, "FIN_1", "Keep Your Friends Close", 270},
    {22, "COL_5", "All Hands On Deck!", 233},
    {23, "SERG1", "Four Iron", 244},
    {24, "SERG3", "Demolition Man", 245},
    {25, "SERG2", "Two Bit Hit", 246},
    {26, "BANKJO1", "No Escape?", 248},
    {27, "BANKJO2", "The Shootist", 249},
    {28, "BANKJO3", "The Driver", 250},
    {29, "BANKJO4", "The Job", 251},
    {30, "PHIL1", "Gun Runner", 254},
    {31, "PHIL2", "Boomshine Saigon", 255},
    {32, "PORNO1", "Recruitment Drive", 257},
    {33, "PORNO2", "Dildo Dodo", 258},
    {34, "PORNO3", "Martha's Mug Shot", 259},
    {35, "PORNO4", "G-Spotlight", 260},
    {36, "BIKE1", "Alloy Wheels of Steel", 275},
    {37, "BIKE2", "Messing with the Man", 276},
    {38, "BIKE3", "Hog Tied", 277},
    {39, "CUBAN1", "Stunt Boat Challenge", 279},
    {40, "CUBAN2", "Cannon Fodder", 280},
    {41, "CUBAN3", "Naval Engagement", 281},
    {42, "CUBAN4", "Trojan Voodoo", 282},
    {43, "HAIT1", "Juju Scramble", 284},
    {44, "HAIT2", "Bombs Away!", 285},
    {45, "HAIT3", "Dirty Lickin's", 286},
    {46, "ROCKB1", "Love Juice", 288},
    {47, "ROCKB2", "Psycho Killer", 289},
    {48, "ROCKB3", "Publicity Tour", 290},
    {49, "ASSIN1", "Road Kill", 298},
    {50, "ASSIN2", "Waste the Wife", 299},
    {51, "ASSIN3", "Autocide", 300},
    {52, "ASSIN4", "Check Out at the Check In", 301},
    {53, "ASSIN5", "Loose Ends", 302},
    {54, "TAXWAR1", "V.I.P.", 308},
    {55, "TAXWAR2", "Friendly Rivalry", 309},
    {56, "TAXWAR3", "Cabmaggedon", 623},
    {57, "ICECRE1", "Distribution", 612},
};
constexpr unsigned missionCount=unsigned(std::size(missions));
constexpr BYTE anyPercentEnd=21;
constexpr WORD lastFlag()
{
    WORD last=0;
    for (const auto& mission:missions) if (mission.flag>last) last=mission.flag;
    return last;
}
constexpr bool numbered()
{
    for (unsigned i=0;i<missionCount;++i) if (missions[i].checkpoint!=i+1) return false;
    return true;
}
static_assert(numbered());

inline const Mission* storyMission(int id)
{
    return id>=1 && id<=int(missionCount) ? &missions[id-1] : nullptr;
}

struct StoryOrder
{
    BYTE count{};
    std::array<BYTE,missionCount> ids{};

    bool operator==(const StoryOrder& b) const { return count==b.count && ids==b.ids; }
    bool valid() const
    {
        if (count>ids.size()) return false;
        bool seen[missionCount+1]{};
        for (unsigned i=0;i<ids.size();++i)
        {
            const BYTE id=ids[i];
            if (i>=count) { if (id) return false; continue; }
            if (!storyMission(id) || seen[id]) return false;
            seen[id]=true;
        }
        return true;
    }
    static StoryOrder range(int first,int last)
    {
        StoryOrder order;
        for (int id=first;id<=last && storyMission(id);++id) order.ids[order.count++]=BYTE(id);
        return order;
    }
    // Cycle over available missions, skipping entries already timed elsewhere.
    BYTE choice(int start,int direction,int distance) const
    {
        int id=std::clamp(start,1,int(missionCount));
        distance=(std::min)(distance,int(missionCount)-count);
        for (unsigned n=0;n<missionCount;++n)
        {
            id=(id-1+direction+int(missionCount))%int(missionCount)+1;
            if (std::find(ids.begin(),ids.begin()+count,BYTE(id))==ids.begin()+count && --distance==0)
                return BYTE(id);
        }
        return 0;
    }
};
static_assert(sizeof(StoryOrder)==missionCount+1);
}
