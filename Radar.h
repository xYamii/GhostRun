#pragma once
#include <windows.h>
#include <cmath>
#include "Telemetry.h"

// Other players as small arrows on the radar and the pause-menu map, in the
// game's own style. Drawn from inside CRadar::DrawBlips, so they appear only
// when the game draws its blips (never in cutscenes or with the radar off).
// Addresses are GTA SA 1.0 US, the same ones sa-coop uses.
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

struct Vector2 { float x, y; };
struct Rgba { BYTE r, g, b, a; };
using Transform=void(__cdecl*)(Vector2*,const Vector2*);
using Limit=float(__cdecl*)(Vector2*);
using Rotating=void(__cdecl*)(void*,float,float,float,unsigned,unsigned,Rgba);

// Called right after the game's own blips. Markers older than half a second
// are skipped, so a stopped session never leaves arrows behind.
inline void draw(const Markers& m,DWORD now) noexcept
{
    if (!m.count || now-m.updated>500) return;
    const auto toRadar=reinterpret_cast<Transform>(0x583530);   // TransformRealWorldPointToRadarSpace
    const auto limit=reinterpret_cast<Limit>(0x5832F0);         // LimitRadarPoint: clamp to the edge
    const auto toScreen=reinterpret_cast<Transform>(0x583480);  // TransformRadarPointToScreenSpace
    const auto sprite=reinterpret_cast<Rotating>(0x584850);     // DrawRotatingRadarSprite
    int width{};
    float orientation{};
    BYTE active{};
    WORD mode{};
    if (!readAt(0xC17044,0,width) || width<320 || width>16384 ||
        !readAt(0xBA8310,0,orientation) || !std::isfinite(orientation) ||
        !readAt(0xB6F081,0,active) || active>2 || !readAt(0xB6F1A8+active*0x238u,0,mode))
        return;
    // Slightly smaller than CJ's own arrow (8 at 640 wide).
    const unsigned size=unsigned(width/640.0f*6.0f);
    const bool topDown=mode==1;
    for (int i=0;i<m.count;++i)
    {
        const auto& k=m.items[i];
        Vector2 world{k.x,k.y}, onRadar{}, screen{};
        toRadar(&onRadar,&world);
        limit(&onRadar);
        toScreen(&screen,&onRadar);
        if (!std::isfinite(screen.x) || !std::isfinite(screen.y)) continue;
        const float angle=topDown ? k.heading+3.14159265f : k.heading-(orientation+3.14159265f);
        const Rgba color{BYTE(k.color>>16),BYTE(k.color>>8),BYTE(k.color),255};
        sprite(reinterpret_cast<void*>(0xBAA258),screen.x,screen.y,angle,size,size,color); // RadarBlipSprites[centre]
    }
}
}
