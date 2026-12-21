#pragma once
#include "Sample.h"

namespace ghost::radar
{
constexpr int capacity=8;
// One colour per slot, also used for nothing else yet: P1 to P8.
constexpr DWORD colors[capacity]={
    0xFFFFD24A, 0xFF4AB8FF, 0xFFFF6B6B, 0xFF7CF28A,
    0xFFC58BFF, 0xFFFF9F43, 0xFF4AF2E5, 0xFFFF7FD0,
};

struct Marker { float x, y, heading; DWORD color; };
struct Markers
{
    Marker items[capacity]{};
    int count{};
    DWORD updated{};
    void add(const Sample& s,int slot)
    {
        if (count>=capacity || slot<0 || slot>=capacity) return;
        // CPlaceable::GetHeading from the forward vector.
        items[count++]={s.position.x,s.position.y,std::atan2(-s.forward.x,s.forward.y),colors[slot]};
    }
};
}
