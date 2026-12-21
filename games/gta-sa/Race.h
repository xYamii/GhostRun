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

// A route choice only overrides San Fierro. Checkpoint numbers are not SCM IDs.
inline constexpr const Checkpoint* lookup(bool satchel, int number)
{
    const bool alternate = satchel && number >= 42 && number <= 64;
    for (const auto& entry : checkpoints)
        if (entry.satchel == alternate && entry.number == number)
            return &entry;
    return nullptr;
}
}
