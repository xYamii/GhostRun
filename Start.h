#pragma once
#include "Segment.h"
#include "Telemetry.h"
#include "Weapons.h"
#include <algorithm>

namespace ghost
{
struct WeatherFrame
{
    BYTE from{},to{};
    WORD blend{};
    bool valid() const
    {
        return (!from && !to && !blend) || (from && from<=20 && to && to<=20);
    }
};
static_assert(sizeof(WeatherFrame)==4);

inline WeatherFrame readWeather()
{
    short from{},to{};
    float blend{};
    if (!readAt(0xC81320,0,from) || !readAt(0xC8131C,0,to) || !readAt(0xC8130C,0,blend) ||
        from<0 || from>=20 || to<0 || to>=20 || !(blend>=0 && blend<=1)) return {};
    return {BYTE(from+1),BYTE(to+1),WORD(blend*65535.f+.5f)};
}

inline void setWeather(WeatherFrame w)
{
    if (!w.valid() || !w.from) return;
    // Do not touch GTA's forced-weather flag or the gameplay RNG.
    *reinterpret_cast<short*>(0xC81320)=short(w.from-1);
    *reinterpret_cast<short*>(0xC8131C)=short(w.to-1);
    *reinterpret_cast<float*>(0xC8130C)=w.blend/65535.f;
}

template<class Calls=WeaponCalls>
inline bool applyConditions(const Conditions& c)
{
    if (!c.valid()) return false;
    uintptr_t ped{};
    float hp{},maxHp{};
    DWORD clockCode{};
    if (c.time && (!readAt(0x52D150,0,clockCode) || clockCode!=0xB7CB84A1)) return false;
    if (c.health || c.armour || c.items!=Loadout{})
    {
        if (!readAt(0xB7CD98,0,ped) || !readAt(ped,0x540,hp) ||
            !readAt(ped,0x544,maxHp) || !(hp>0 && maxHp>0 && maxHp<10000)) return false;
        // The player slot is local and stable during this game-thread callback.
        if (!applyWeapons<Calls>(ped,c.items)) return false;
        if (c.health) *reinterpret_cast<float*>(ped+0x540)=(std::min)(float(c.health),maxHp);
        if (c.armour) *reinterpret_cast<float*>(ped+0x548)=float(c.armour-1);
    }
    if (c.time)
        reinterpret_cast<void(__cdecl*)(BYTE,BYTE,BYTE)>(0x52D150)(
            BYTE((c.time-1)/60),BYTE((c.time-1)%60),0);
    if (c.weather) setWeather({c.weather,c.weather,0});
    return true;
}

// Render2dStuff is skipped during a black fade. Let GTA advance its clock,
// scripts and camera until a live player is visible, then pause the grid.
class StartGrid
{
    Segment plan{};
    DWORD lastFrame{};
    bool waiting{}, clearFrame{};
public:
    bool pending() const { return waiting; }
    bool held() const { return plan.first && !waiting; }
    bool matches(Segment selected) const { return plan.first && plan==selected; }
    void begin(DWORD now,Segment selected)
    {
        plan=selected;
        lastFrame=now;
        waiting=true;
        clearFrame=false;
    }
    // Called from the timer even when the render hook cannot run.
    bool expired(DWORD now) const
    {
        return plan.first && now-lastFrame >= (waiting ? 15000u : 3000u);
    }
    bool update(DWORD now,Segment selected,bool confirmed,bool visible)
    {
        if (!plan.first) return false;
        if (!confirmed || !(selected==plan) || expired(now))
        {
            *this={};
            return false;
        }
        if (!waiting)
        {
            if (visible) lastFrame=now;
            return false;
        }
        // Avoid latching the single clear frame before a scripted fade.
        if (!visible || !clearFrame)
        {
            clearFrame=visible;
            return false;
        }
        lastFrame=now;
        waiting=false;
        return true;
    }
};

// Scope an extra control-disable bit to CGame::Process during the fade.
// Preserve any changes GTA makes to its other flags during the update.
template<class Callback>
inline void blockMovement(bool block,volatile WORD& flags,Callback process)
{
    constexpr WORD mask=0x8000;
    if (!block || (flags&mask)) { process(); return; }
    flags|=mask;
    process();
    flags&=WORD(~mask);
}

constexpr LONG startGraceMs=1500;

class StartGate
{
    DWORD epoch{}, deadline{};
    Segment approved{};
    bool waiting{}, started{}, sawCountdown{};
public:
    bool failed{};
    bool frozen(DWORD now) const { return waiting && LONG(deadline-now)>0; }
    bool following() const { return started && approved.settings.follow && !failed; }

    template<class Apply>
    void update(DWORD now,DWORD round,LONG elapsed,bool participating,bool ready,
                bool confirmed,Segment plan,bool live,Apply apply)
    {
        if (!round || !participating || !ready || !confirmed || !plan.valid())
        {
            *this={};
            return;
        }
        if (epoch!=round || !(approved==plan))
        {
            *this={};
            epoch=round;
            approved=plan;
        }
        if (started || failed) return;
        if (elapsed<0)
        {
            if (!waiting)
            {
                // A fixed watchdog also releases us if the HUD stops rendering.
                deadline=now+DWORD(-elapsed)+startGraceMs;
                waiting=sawCountdown=true;
            }
            return;
        }
        waiting=false;
        if (!sawCountdown || elapsed>startGraceMs) { failed=true; return; }
        if (!live) return;
        started=true;
        if (plan.settings.custom()) failed=!apply(approved.settings);
    }
};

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
}
