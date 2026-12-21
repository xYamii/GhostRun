#pragma once
#include "core/replay/Position.h"
#include "core/WindowsApi.h"

namespace ghost
{
struct Sample
{
    Position position;
    Position right, forward, up;
    float health, armour;
    BYTE area;
    WORD model;
    bool riding;
    unsigned mesh{}, palette{}, nextPalette{};
    float blend{};
};
}
