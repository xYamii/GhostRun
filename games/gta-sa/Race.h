#pragma once
#include <array>
#include <cstdint>
#include "core/racing/Race.h"

namespace ghost
{
struct Checkpoint
{
    bool satchel;
    int number;
    const char* name;
    const char* path;
    const char* sha256;
};

inline constexpr Checkpoint checkpoints[] = {
#include "Checkpoints.inc"
#include "SideMissions.inc"
};

// V1 appends dedicated school starts after the numbered story entries.
// Their replay numbers do not add missions to the story picker.
inline constexpr Checkpoint schoolSaves[] = {
#include "Schools.inc"
};

inline constexpr int lastCheckpoint=checkpoints[std::size(checkpoints)-1].number;
inline constexpr int firstSide=87;
inline constexpr bool sideMission(int number) { return number>=firstSide && number<=lastCheckpoint; }
inline constexpr int packFirst(int number) { return sideMission(number) ? firstSide : 2; }
inline constexpr int packMissionCount(int number)
{
    return sideMission(number) ? lastCheckpoint-firstSide+1 : firstSide-2;
}
inline constexpr int packCount(int number)
{
    return packMissionCount(number)+(sideMission(number) ? 0 : int(std::size(schoolSaves)));
}
inline constexpr const Checkpoint& packEntry(int first,int index)
{
    return index<packMissionCount(first) ? checkpoints[first-2+index] : schoolSaves[index-packMissionCount(first)];
}
// Keep the exported checkpoint layout. Both packs use the same numbering.
inline constexpr const Checkpoint* lookup(bool satchel, int number)
{
    return !satchel && number>=2 && number<=lastCheckpoint ? &checkpoints[number-2] : nullptr;
}
}
