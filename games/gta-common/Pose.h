#pragma once
#include "Sample.h"

namespace ghost::lan
{
struct Pose
{
    Position position, right, forward, up;
    WORD model;
    BYTE area, vehicle;
};
inline Pose encode(const Sample& s)
{
    return {s.position,s.right,s.forward,s.up,s.model,s.area,BYTE(s.riding)};
}
inline Sample decode(const Pose& p)
{
    Sample s{};
    s.position=p.position;
    s.right=p.right;
    s.forward=p.forward;
    s.up=p.up;
    s.model=p.model;
    s.area=p.area;
    s.riding=p.vehicle!=0;
    return s;
}

template<class History>
struct VehicleTrack : History
{
    using History::current;
    using History::previous;
    using History::fraction;
    Sample pose(DWORD now, bool target=false) const
    {
        const auto& p=target ? previous.target : previous.actor;
        const auto& q=target ? current.target : current.actor;
        auto out=decode(q);
        const float f=fraction(now);
        if (f<1 && (!target || previous.hasTarget()) && p.model==q.model && p.area==q.area &&
            bounded(p.position+q.position*-1,10))
        {
            out.position=p.position*(1-f)+q.position*f;
            out.right=p.right*(1-f)+q.right*f;
            out.forward=p.forward*(1-f)+q.forward*f;
            out.up=p.up*(1-f)+q.up*f;
        }
        return out;
    }
};
}
