#pragma once
#include "Address.h"
#include "Missions.h"

namespace ghost::bm
{
struct GameState { int mission=-1; DWORD milliseconds{}; bool finished{}; };

inline GameState observe()
{
    GameState result;
    DWORD system{},ticks{};
    char scene[sys::sceneLength]{};
    if (!readAt(data::system,&system,sizeof(system)) ||
        !readAt(system+sys::scene,scene,sizeof(scene)) ||
        !readAt(system+sys::clock,&ticks,sizeof(ticks))) return result;
    result.mission=playedMission(scene,sizeof(scene));
    result.finished=postMission(scene,sizeof(scene));
    result.milliseconds=DWORD(uint64_t(ticks)*1000/1024);
    return result;
}

// Presented frames per second over half-second windows. The engine's own
// field stays at 60 whatever the real rate is.
class FrameRate
{
    double since{};
    int frames{};
    bool started{};
public:
    static constexpr double limit=61;           // allows for timer jitter at 60
    double value{};
    void tick(double seconds)
    {
        if (!started) { started=true; since=seconds; return; }
        ++frames;
        if (seconds-since<.5) return;
        value=frames/(seconds-since);
        since=seconds;
        frames=0;
    }
    bool tooFast() const { return value>limit; }
};
}
