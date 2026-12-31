#pragma once
#include "Segment.h"
#include "Telemetry.h"
#include "Weapons.h"
#include <algorithm>
#include "core/lobby/Start.h"

namespace ghost
{
template<class Calls=WeaponCalls>
inline bool applyConditions(const Conditions& c)
{
    if (!c.valid()) return false;
    uintptr_t ped{};
    float hp{},maxHp{};
    if (c.health || c.armour || c.items!=Loadout{})
    {
        if (!readAt(0xB7CD98,0,ped) || !readAt(ped,0x540,hp) ||
            !readAt(ped,0x544,maxHp) || !(hp>0 && maxHp>0 && maxHp<10000)) return false;
        // The player slot is local and stable during this game-thread callback.
        if (!applyWeapons<Calls>(ped,c.items)) return false;
        if (c.health) *reinterpret_cast<float*>(ped+0x540)=(std::min)(float(c.health),maxHp);
        if (c.armour) *reinterpret_cast<float*>(ped+0x548)=float(c.armour-1);
    }
    return true;
}

struct StartRules
{
    using Segment=ghost::Segment;
    static bool selected(const Segment& plan) { return plan.first!=0; }
    static bool valid(const Segment& plan) { return plan.valid(); }
    template<class Apply>
    static bool apply(const Segment& plan,Apply& callback)
    {
        return !plan.settings.custom() || callback(plan.settings);
    }
};
using StartGrid=GridHold<StartRules>;
using StartGate=CountdownGate<StartRules>;

// Scope the overlay / start-grid lock to one CGame::Process update.
template<class Callback>
inline void blockMovement(bool block,volatile WORD& flags,const volatile BYTE& menuActive,
    volatile WORD& savedFlags,Callback process)
{
    constexpr WORD mask=0x8000;
    if (!block || menuActive || (flags&mask)) { process(); return; }
    flags|=mask;
    process();
    // On pause GTA copies the pad flags (0x576E59 / 0x576F5E), then
    // replaces them with 1. Resume restores that copy at 0x576DFB.
    // Remove only our bit, and only from a newly captured snapshot.
    if (menuActive && flags==1 && (savedFlags&mask)) savedFlags&=WORD(~mask);
    flags&=WORD(~mask);
}

// Scope the engine pause to a single update. HUD, networking and the race
// timer continue, and no pause bit stays set between frames.
template<class Callback>
inline void pausedStep(bool freeze,volatile BYTE& codePause,Callback process)
{
    if (!freeze || codePause) { process(); return; }
    codePause=1;
    process();
    codePause=0;
}

// Code pause skips CHeli::UpdateHelis (0x53BFE2), including its per-frame
// reset at 0x6C79AC. PreRender still appends lights at 0x6C54F7 without
// checking the two-entry limit. Restore just that reset on held frames.
template<class Callback>
inline void worldStep(bool freeze,volatile BYTE& codePause,volatile DWORD& heliLights,Callback process)
{
    if (freeze) heliLights=0;
    pausedStep(freeze,codePause,process);
}
}
