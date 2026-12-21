#pragma once
#include "core/WindowsApi.h"
#include <array>
#include <iterator>

namespace ghost
{
struct Weapon
{
    WORD type, model, slot, rounds;
    const char* name;
};

// Only these local weapon/slot combinations may be used. The network
// carries a selection and total ammo, never a model number or game address.
inline constexpr Weapon weapons[]={
    {22,346,2, 51,"Pistol"},       {23,347,2, 51,"Silenced pistol"},
    {24,348,2, 35,"Desert Eagle"}, {25,349,3, 25,"Shotgun"},
    {26,350,3, 24,"Sawed-off"},    {27,351,3, 35,"Combat shotgun"},
    {28,352,4,150,"Micro Uzi"},    {29,353,4,150,"MP5"},
    {32,372,4,150,"Tec-9"},        {30,355,5,120,"AK-47"},
    {31,356,5,150,"M4"},           {33,357,6, 25,"Country rifle"},
    {34,358,6, 20,"Sniper rifle"}
};

struct WeaponChoice
{
    WORD type{}, ammo{};
    bool operator==(WeaponChoice b) const { return type==b.type && ammo==b.ammo; }
};
using Loadout=std::array<WeaponChoice,5>;
static_assert(sizeof(Loadout)==20);
struct Preset { const char* name; Loadout items; };
inline constexpr Preset presets[]={
    {"Original",{}},
    {"Pistol and Micro Uzi",{{{22,51},{},{28,150},{},{}}}},
    {"Shotgun and AK-47",{{{},{25,25},{},{30,120},{}}}},
    {"MP5 and M4",{{{},{},{29,150},{31,150},{}}}},
    {"Silenced and sniper",{{{23,51},{},{},{},{34,20}}}},
    {"All five slots",{{{24,35},{27,35},{29,150},{31,150},{34,20}}}}
};

inline const Weapon* weaponFor(size_t index,WORD type)
{
    for (const auto& w:weapons)
        if (w.slot==index+2 && w.type==type) return &w;
    return nullptr;
}

inline bool validLoadout(const Loadout& items)
{
    for (size_t i=0;i<items.size();++i)
    {
        const auto item=items[i];
        if (!item.type ? item.ammo!=0 :
            !weaponFor(i,item.type) || !item.ammo || item.ammo>999) return false;
    }
    return true;
}

inline int presetIndex(const Loadout& items)
{
    for (int i=0;i<int(std::size(presets));++i)
        if (presets[i].items==items) return i;
    return -1;
}

inline void changeLoadout(Loadout& items,int row,int direction,bool shift,bool ctrl)
{
    if (!row)
    {
        const int n=int(std::size(presets));
        const int old=presetIndex(items);
        items=presets[old<0 ? (direction>0 ? 0 : n-1) : (old+n+direction)%n].items;
        return;
    }
    const auto index=size_t(row-1);
    if (index>=items.size()) return;
    auto& choice=items[index];
    if (shift || ctrl)
    {
        if (!choice.type) return;
        const int ammo=choice.ammo+direction*(shift ? (ctrl ? 100 : 10) : 1);
        choice.ammo=WORD(ammo<1 ? 1 : ammo>999 ? 999 : ammo);
        return;
    }
    const Weapon* previous=nullptr;
    for (const auto& w:weapons)
    {
        if (w.slot!=index+2) continue;
        if (direction>0 && (!previous ? !choice.type : previous->type==choice.type))
        {
            choice={w.type,w.rounds};
            return;
        }
        if (direction<0 && w.type==choice.type) break;
        previous=&w;
    }
    choice=direction<0 && previous ? WeaponChoice{previous->type,previous->rounds} : WeaponChoice{};
}
}
