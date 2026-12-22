#pragma once
#include "core/WindowsApi.h"

namespace ghost
{
constexpr LONG startGraceMs=1500;

// Pause world updates only once the adapter reports a stable loaded frame.
template<class Rules>
class GridHold
{
    using Segment=typename Rules::Segment;
    Segment plan{};
    DWORD lastFrame{};
    bool waiting{}, clearFrame{};
public:
    bool pending() const { return waiting; }
    bool held() const { return Rules::selected(plan) && !waiting; }
    bool matches(Segment selected) const { return Rules::selected(plan) && plan==selected; }
    void begin(DWORD now,Segment selected)
    {
        plan=selected;
        lastFrame=now;
        waiting=true;
        clearFrame=false;
    }
    // A native New Game can start inside a fade. Its first world update
    // is the synchronization point, before the intro can be skipped.
    void hold(DWORD now,Segment selected)
    {
        begin(now,selected);
        waiting=false;
    }
    // Called from the timer even when the render hook cannot run.
    bool expired(DWORD now) const
    {
        return Rules::selected(plan) && now-lastFrame >= (waiting ? 15000u : 3000u);
    }
    bool update(DWORD now,Segment selected,bool confirmed,bool visible)
    {
        if (!Rules::selected(plan)) return false;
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

template<class Rules>
class CountdownGate
{
    using Segment=typename Rules::Segment;
    DWORD epoch{}, deadline{};
    Segment approved{};
    bool waiting{}, started{}, sawCountdown{};
public:
    bool failed{};
    bool frozen(DWORD now) const { return waiting && LONG(deadline-now)>0; }
    bool applied() const { return started && !failed; }

    template<class Apply>
    void update(DWORD now,DWORD round,LONG elapsed,bool participating,bool ready,
                bool confirmed,Segment plan,bool live,Apply apply)
    {
        if (!round || !participating || !ready || !confirmed || !Rules::valid(plan))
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
        failed=!Rules::apply(approved,apply);
    }
};
}
