#pragma once
#include <array>
#include <cstdint>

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

class Race
{
public:
    using Tick = std::uint64_t; // monotonic milliseconds
    enum class State { Idle, Between, Active, Finished };

    bool start(const int* missions, unsigned count, Tick now)
    {
        if (!missions || !count || count > route.size() ||
            (state != State::Idle && state != State::Finished))
            return false;
        for (unsigned i = 0; i < count; ++i)
            if (missions[i] <= 0)
                return false;
        *this = Race{};
        for (unsigned i = 0; i < count; ++i)
            route[i] = missions[i];
        total = count;
        started = last = now;
        state = State::Between;
        return true;
    }

    bool enter(int mission, Tick now)
    {
        if (state != State::Between || route[completed] != mission || now < last)
            return false;
        last = now;
        state = State::Active;
        return true;
    }

    bool leave(int mission, bool passed, Tick now)
    {
        if (state != State::Active || route[completed] != mission || now < last)
            return false;
        last = now;
        if (passed)
            splits[completed++] = now - started;
        else
            ++failures;
        state = completed == total ? State::Finished : State::Between;
        return true;
    }

    Tick elapsed(Tick now) const
    {
        if (state == State::Idle)
            return 0;
        return (state == State::Finished || now < last ? last : now) - started;
    }

    State phase() const { return state; }
    unsigned passedCount() const { return completed; }
    unsigned failedCount() const { return failures; }
    Tick split(unsigned index) const { return index < completed ? splits[index] : 0; }

private:
    State state = State::Idle;
    std::array<int, 128> route{};
    std::array<Tick, 128> splits{};
    unsigned completed = 0, total = 0, failures = 0;
    Tick started = 0, last = 0;
};
}
