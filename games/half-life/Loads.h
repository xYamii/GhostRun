#pragma once
#include "core/replay/Position.h"
#include <cstdint>
#include <cstring>

namespace ghost::hl
{
// Decides when a runner's path is broken: a level change, a loaded save or a
// teleport. Each break starts a new epoch. Never interpolate between epochs.
//
// The client is told about none of these directly. A quicksave followed at once
// by a quickload can go unnoticed, which is harmless: the position is the same.
enum class Break : uint8_t { None, Start, Map, Load, Jump };

class LoadTracker
{
public:
    static constexpr float stall=1;             // seconds the game clock may gain on the wall clock
    static constexpr float maxSpeed=4000, slack=64;   // units per second, units
    uint32_t epoch{};
    char map[32]{};

    // clock: the game's client time, which a loaded save restores.
    // wall: monotonic seconds. Call once per rendered frame.
    Break update(const char* level,float clock,double wall,Position at)
    {
        Break reason=Break::None;
        const float passed=clock-lastClock;
        const Position moved=at+last*-1;
        const float reach=maxSpeed*passed+slack;
        if (!epoch) reason=Break::Start;
        else if (strncmp(map,level,sizeof(map)-1)) reason=Break::Map;
        else if (passed<0 || passed>wall-lastWall+stall) reason=Break::Load;
        else if (!bounded(moved,reach)) reason=Break::Jump;
        if (reason!=Break::None) ++epoch;
        strncpy_s(map,level,_TRUNCATE);
        lastClock=clock;
        lastWall=wall;
        last=at;
        return reason;
    }

private:
    float lastClock{};
    double lastWall{};
    Position last{};
};

inline const char* name(Break reason)
{
    constexpr const char* names[]={"none","start","map","load","jump"};
    return names[size_t(reason)];
}

// "maps/c1a0.bsp" to "c1a0". False when no map is loaded or the name is odd.
inline bool mapName(const char* path,char (&out)[32])
{
    out[0]=0;
    if (!path || strncmp(path,"maps/",5)) return false;
    const char* begin=path+5;
    const char* end=strstr(begin,".bsp");
    const size_t length=end ? size_t(end-begin) : 0;
    if (!length || length>=sizeof(out)) return false;
    memcpy(out,begin,length);
    out[length]=0;
    _strlwr_s(out);
    return true;
}
}
