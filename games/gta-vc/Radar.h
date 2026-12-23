#pragma once
#include <cmath>
#include "Telemetry.h"
#include "games/gta-common/Markers.h"

// Other players as small arrows on the radar. The transform is the one the
// game's own DrawBlips uses at 0x4C3D14: scale by the radar range, rotate
// by its cached sine and cosine, clamp to the rim, then place the 94 x 76
// disc 116 units from the bottom of a 640 x 448 screen. The left margin is 40
// real pixels: the game never scales it.
namespace ghost::radar
{
struct Point { float x,y; };
struct View { float originX{},originY{},range{},sine{},cosine{},width{},height{}; };

inline bool readView(View& v)
{
    int w{},h{};
    if (!readAt(vc::data::radarOrigin,0,v.originX) || !readAt(vc::data::radarOrigin,4,v.originY) ||
        !readAt(vc::data::radarRange,0,v.range) || !readAt(vc::data::radarSin,0,v.sine) ||
        !readAt(vc::data::radarCos,0,v.cosine) || !readAt(vc::data::width,0,w) || !readAt(vc::data::height,0,h))
        return false;
    v.width=float(w);
    v.height=float(h);
    return w>=320 && w<=16384 && h>=200 && h<=16384 && v.range>1 && v.range<10000 &&
        std::abs(v.sine*v.sine+v.cosine*v.cosine-1)<.1f;
}
inline Point place(const View& v,float x,float y)
{
    const float dx=(x-v.originX)/v.range,dy=(y-v.originY)/v.range;
    Point p{v.cosine*dx+v.sine*dy,v.cosine*dy-v.sine*dx};
    const float length=std::sqrt(p.x*p.x+p.y*p.y);
    if (length>1) { p.x/=length; p.y/=length; }
    const float sx=v.width/640,sy=v.height/448;
    return {40+47*(1+p.x)*sx,v.height-116*sy+38*(1-p.y)*sy};
}

template<class Triangle>
void draw(const Markers& m,DWORD now,Triangle triangle)
{
    View v{};
    if (!m.count || now-m.updated>500 || !readView(v)) return;
    const float size=v.width/640*5;
    for (int i=0;i<m.count;++i)
    {
        const auto& k=m.items[i];
        const auto at=place(v,k.x,k.y);
        // Heading in the world, then turned by the same radar rotation.
        const float fx=-std::sin(k.heading),fy=std::cos(k.heading);
        const float x=v.cosine*fx+v.sine*fy,y=-(v.cosine*fy-v.sine*fx);
        const auto arrow=[&](float s,DWORD color) {
            triangle(Point{at.x+x*s,at.y+y*s},Point{at.x-x*s*.7f-y*s*.7f,at.y-y*s*.7f+x*s*.7f},
                Point{at.x-x*s*.7f+y*s*.7f,at.y-y*s*.7f-x*s*.7f},color);
        };
        arrow(size*1.45f,0xFF000000);
        arrow(size,k.color);
    }
}
}
