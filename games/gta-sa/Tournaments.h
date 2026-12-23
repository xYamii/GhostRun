#pragma once
#include "Story.h"
#include <cstdio>
#include <iterator>

namespace ghost
{
// GTA SA 1.0 US race tournaments, keyed by the native course ID that
// CPRACE selects (global 352). See RACE_TOURNAMENTS.md for the evidence.
// Venue groups match TRACE's tournament selector (global 2209). Never use
// an index into raceEvents as a native ID. Stadium IDs 25 and 26 are not
// tournament courses.
//
// Vehicle and distance are still unverified: no source has been read
// that states them, so they stay empty until checked in gameplay.
namespace tournament
{
constexpr BYTE catalogueVersion=1;
constexpr BYTE courseCount=25;
// A race list holds 1 to 25 entries, repeats allowed.
constexpr BYTE maxLegs=25;

enum Venue : BYTE { LosSantos, SanFierro, LasVenturas, Airport };
inline constexpr const char* venueNames[]={"Los Santos","San Fierro","Las Venturas","LV Airport"};
inline constexpr const char* venueShort[]={"LS","SF","LV","Air"};
// First native ID of each venue, plus the end.
inline constexpr BYTE venueStart[]={0,9,15,19,courseCount};

struct Course
{
    BYTE id;            // native CPRACE course ID 0-24
    Venue venue;
    const char* name;
    signed char legacy; // index into raceEvents, or -1 (story rematch)
    const char* vehicle;  // nullptr until verified
    WORD metres;          // 0 until verified
};

inline constexpr Course courses[]={
    {0,LosSantos,"Lowrider Race",-1},
    {1,LosSantos,"Little Loop",0},
    {2,LosSantos,"Backroad Wanderer",1},
    {3,LosSantos,"City Circuit",2},
    {4,LosSantos,"Vinewood",3},
    {5,LosSantos,"Freeway",4},
    {6,LosSantos,"Into the Country",5},
    {7,LosSantos,"Badlands A",-1},
    {8,LosSantos,"Badlands B",-1},
    {9,SanFierro,"Dirtbike Danger",6},
    {10,SanFierro,"Bandito County",7},
    {11,SanFierro,"Go-Go Karting",8},
    {12,SanFierro,"San Fierro Fastlane",9},
    {13,SanFierro,"San Fierro Hills",10},
    {14,SanFierro,"Country Endurance",11},
    {15,LasVenturas,"SF to LV",12},
    {16,LasVenturas,"Dam Rider",13},
    {17,LasVenturas,"Desert Tricks",14},
    {18,LasVenturas,"LV Ringroad",15},
    {19,Airport,"World War Ace",16},
    {20,Airport,"Barnstorming",17},
    {21,Airport,"Military Service",18},
    {22,Airport,"Chopper Checkpoint",19},
    {23,Airport,"Whirly Bird Waypoint",20},
    {24,Airport,"Heli Hell",21},
};
static_assert(std::size(courses)==courseCount);

inline constexpr bool catalogueOrdered()
{
    for (BYTE i=0;i<courseCount;++i)
    {
        const auto& c=courses[i];
        if (c.id!=i || c.id<venueStart[c.venue] || c.id>=venueStart[c.venue+1]) return false;
    }
    return true;
}
static_assert(catalogueOrdered());

inline const Course* course(int id)
{
    return id>=0 && id<courseCount ? &courses[id] : nullptr;
}
inline bool air(int id) { return id>=venueStart[Airport] && id<courseCount; }

// The menu's own map art: models/txd/LD_RCE{1+n/6}.txd, texture race%02d.
// Dictionary boundaries differ from venue boundaries. LD_RACE.txd is
// incomplete and never used.
struct Preview { char dictionary[8]; char texture[8]; };
inline bool preview(int id,Preview& out)
{
    if (!course(id)) return false;
    sprintf_s(out.dictionary,"LD_RCE%d",1+id/6);
    sprintf_s(out.texture,"race%02d",id);
    return true;
}

// The next course in the catalogue, or with jump the first course of the
// next or previous venue. Wraps around.
inline BYTE cycle(int id,int direction,bool jump)
{
    if (!course(id) || !direction) return BYTE(course(id) ? id : 0);
    if (!jump) return BYTE((id+direction+courseCount)%courseCount);
    const int venue=courses[id].venue;
    const int next=(venue+(direction>0 ? 1 : (id==venueStart[venue] ? -1 : 0))+4)%4;
    return venueStart[next];
}

// What the menu and HUD show for a course, e.g. "LS  Little Loop".
inline void label(int id,char (&text)[48])
{
    const auto* c=course(id);
    if (!c) { strcpy_s(text,"Unknown race"); return; }
    sprintf_s(text,"%s   %s",venueShort[c->venue],c->name);
}
}
}
