#pragma once
#include "core/WindowsApi.h"
#include <array>

namespace ghost::lan
{
constexpr int capacity=8;
using SetupId=std::array<DWORD,2>;

// Only the host publishes a phase. A runner's location in the game is separate
// from the shared race clock (late arrivals can be in menus during a race).
enum class Phase : DWORD { Lobby, Loading, Countdown, Racing, Returning };
// An organizer sends the clock without a player pose, even from gameplay.
enum class Presence : BYTE { World, Title, Loading, Organizer };
template<class Segment,class Offer>
struct RaceControl
{
    DWORD epoch;
    LONG elapsed;
    BYTE ready, runners;
    BYTE countdownAck, request;
    Segment segment{};
    SetupId setup{};
    DWORD revision{};
    Phase phase{};
    Offer files{};
};

template<class Control>
bool validControl(const Control& c,Presence presence)
{
    if (!c.files.valid() || (c.files.length && (!c.revision || !c.epoch || c.request ||
        (c.ready && c.files.request)))) return false;
    if (presence>Presence::Organizer || c.phase>Phase::Returning) return false;
    const bool organizer=presence==Presence::Organizer;
    if (organizer && (c.ready || c.request || c.files.request)) return false;
    if (c.runners)
    {
        if (!c.epoch || bool(c.runners&1)==organizer ||
            c.phase!=(c.elapsed<0 ? Phase::Countdown : Phase::Racing)) return false;
    }
    else if (c.phase==Phase::Countdown || c.phase==Phase::Racing) return false;
    if ((c.phase==Phase::Loading || c.phase==Phase::Returning) && c.ready) return false;
    return c.ready<=1 && c.countdownAck<=1 && (!c.countdownAck || (c.ready && c.epoch && !c.runners)) &&
        (!c.request || (!c.ready && !c.runners && c.epoch)) &&
        c.elapsed>=-3000 && c.elapsed<=86400000 && (c.runners || !c.elapsed);
}
}
