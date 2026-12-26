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
};

inline constexpr int lastCheckpoint=checkpoints[std::size(checkpoints)-1].number;
// Keep the exported checkpoint layout. The NMG set has a single route.
inline constexpr const Checkpoint* lookup(bool satchel, int number)
{
    return !satchel && number>=2 && number<=lastCheckpoint ? &checkpoints[number-2] : nullptr;
}
}
