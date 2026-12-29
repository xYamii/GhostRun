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
    {34,358,6, 20,"Sniper rifle"},
    {35,359,7, 10,"Rocket launcher"}, {36,360,7,10,"Heat-seeking RPG"},
    {37,361,7,500,"Flamethrower"},    {38,362,7,500,"Minigun"},
    {16,342,8, 10,"Grenades"},        {17,343,8,10,"Tear gas"},
    {18,344,8, 10,"Molotovs"},        {39,363,8,10,"Satchel charges"},
    {41,365,9,500,"Spray can"},       {42,366,9,500,"Extinguisher"},
    {43,367,9, 36,"Camera"},
    {2,333,1,1,"Golf club"}, {3,334,1,1,"Nightstick"}, {4,335,1,1,"Knife"},
    {5,336,1,1,"Baseball bat"}, {6,337,1,1,"Shovel"}, {7,338,1,1,"Pool cue"},
    {8,339,1,1,"Katana"}, {9,341,1,1,"Chainsaw"},
    {44,368,11,1,"Night vision"}, {45,369,11,1,"Thermal goggles"}, {46,371,11,1,"Parachute"},
    {1,331,0,1,"Brass knuckles"},
    {10,321,10,1,"Purple dildo"}, {11,322,10,1,"White dildo"}, {12,323,10,1,"Vibrator"},
    {13,324,10,1,"Silver vibrator"}, {14,325,10,1,"Flowers"}, {15,326,10,1,"Cane"}
};

// Keep the original five rows in place. Menu order differs from CPed slots.
struct LoadoutSlot { WORD id; const char* name; bool ammo; };
inline constexpr LoadoutSlot loadoutSlots[]={
    {2,"Handgun",true},{3,"Shotgun",true},{4,"SMG",true},{5,"Assault rifle",true},
    {6,"Rifle",true},{7,"Heavy",true},{8,"Thrown",true},{9,"Tools",true},
    {1,"Melee",false},{11,"Equipment",false},{0,"Hand",false},{10,"Gift",false}
};

struct WeaponChoice
{
    // Six bits for the weapon ID and ten for the starting ammo.
    WORD type:6, ammo:10;
    bool operator==(WeaponChoice b) const { return type==b.type && ammo==b.ammo; }
};
using Loadout=std::array<WeaponChoice,std::size(loadoutSlots)>;
// Live ammo from a save or pickup can exceed the setup limit.
struct EquippedWeapon { WORD type{},ammo{}; };
static_assert(sizeof(Loadout)==24);
struct Preset { const char* name; Loadout items; };
inline constexpr Preset presets[]={
    {"Original",{}},
    {"Pistol and Micro Uzi",{{{22,51},{},{28,150},{},{}}}},
    {"Shotgun and AK-47",{{{},{25,25},{},{30,120},{}}}},
    {"MP5 and M4",{{{},{},{29,150},{31,150},{}}}},
    {"Silenced and sniper",{{{23,51},{},{},{},{34,20}}}},
    {"Five firearms",{{{24,35},{27,35},{29,150},{31,150},{34,20}}}},
    {"All 12 slots",{{{24,35},{27,35},{29,150},{31,150},{34,20},
                       {38,500},{16,10},{41,500},{8,1},{46,1},{1,1},{14,1}}}}
};

inline const Weapon* weaponInSlot(WORD slot,WORD type)
{
    for (const auto& w:weapons)
        if (w.slot==slot && w.type==type) return &w;
    return nullptr;
}
inline const Weapon* weaponFor(size_t index,WORD type)
{
    return index<std::size(loadoutSlots) ? weaponInSlot(loadoutSlots[index].id,type) : nullptr;
}

inline bool validLoadout(const Loadout& items)
{
    for (size_t i=0;i<items.size();++i)
    {
        const auto item=items[i];
        if (!item.type ? item.ammo!=0 :
            !weaponFor(i,item.type) || !item.ammo || item.ammo>999 ||
            (!loadoutSlots[i].ammo && item.ammo!=1)) return false;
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
        if (!choice.type || !loadoutSlots[index].ammo) return;
        const int ammo=choice.ammo+direction*(shift ? (ctrl ? 100 : 10) : 1);
        choice.ammo=WORD(ammo<1 ? 1 : ammo>999 ? 999 : ammo);
        return;
    }
    const Weapon* previous=nullptr;
    for (const auto& w:weapons)
    {
        if (w.slot!=loadoutSlots[index].id) continue;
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
