#pragma once
#include "Telemetry.h"

namespace ghost::im2d
{
// RwIm2DVertex of the D3D8 driver.
struct Vertex { float x,y,z,w; DWORD color; float u,v; };
static_assert(sizeof(Vertex)==28);

inline void state(int id,uintptr_t value)
{
    reinterpret_cast<int(__cdecl*)(int,uintptr_t)>(vc::code::renderState)(id,value);
}
// The states every 2D pass of the game starts from.
inline void begin(bool depth)
{
    state(1,0);                 // no texture
    state(6,depth);             // z test
    state(8,0);                 // no z write
    state(0xC,1);               // vertex alpha
    state(0xA,5);               // source alpha
    state(0xB,6);               // inverse source alpha
    state(0xE,0);               // no fog
    state(0x14,1);              // no culling
}
// The driver copies into a fixed dynamic buffer, so send small batches.
inline void triangles(const Vertex* list,unsigned count)
{
    constexpr unsigned batch=1500;
    for (unsigned i=0;i<count;i+=batch)
        reinterpret_cast<int(__cdecl*)(int,const Vertex*,int)>(vc::code::im2dPrimitive)(
            3,list+i,int((std::min)(batch,count-i)));
}
inline float nearest() { return reinterpret_cast<float(__cdecl*)()>(vc::code::im2dNear)(); }
inline float farthest() { return reinterpret_cast<float(__cdecl*)()>(vc::code::im2dFar)(); }

// CSprite::CalcScreenCoors: view matrix, then divide by depth. TheCamera's
// view matrix already includes the field of view and the screen centre.
struct Projection
{
    Position right{},forward{},up{},position{};
    float width{},height{},nearZ{},farZ{},screenNear{},screenFar{};
    bool valid{},depth{};
    Projection()
    {
        uintptr_t camera{};
        int w{},h{};
        valid=readAt(vc::data::viewMatrix,0,right) && readAt(vc::data::viewMatrix,0x10,forward) &&
            readAt(vc::data::viewMatrix,0x20,up) && readAt(vc::data::viewMatrix,0x30,position) &&
            readAt(vc::data::width,0,w) && readAt(vc::data::height,0,h) && w>0 && h>0;
        width=float(w);
        height=float(h);
        depth=valid && readAt(vc::data::sceneCamera,0,camera) && readAt(camera,0x80,nearZ) &&
            readAt(camera,0x84,farZ) && nearZ>0 && farZ>nearZ+1 && farZ<100000;
        if (depth) { screenNear=nearest(); screenFar=farthest(); }
    }
    bool point(Position world,Position& out,float& depthValue) const
    {
        const Position v=right*world.x+forward*world.y+up*world.z+position;
        if (!valid || !(v.z>.5f)) return false;
        out={v.x*width/v.z,v.y*height/v.z,v.z};
        depthValue=depth ? screenNear+(v.z-nearZ)*(screenFar-screenNear)*farZ/((farZ-nearZ)*v.z) : screenNear;
        return std::abs(out.x)<65536 && std::abs(out.y)<65536;
    }
};
}
