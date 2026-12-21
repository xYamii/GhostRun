#pragma once
#include "Replay.h"
#include "core/replay/Reference.h"
#include "core/packs/Publication.h"

namespace ghost::share
{
template<class Frame>
struct VehicleReference : ReferenceFrames<Frame>
{
    using ReferenceFrames<Frame>::frames;
    bool pose(DWORD elapsed,BYTE area,Sample& out) const
    {
        if (frames.empty() || elapsed>frames.back().time) return false;
        auto next=std::upper_bound(frames.begin(),frames.end(),elapsed,
            [](DWORD time,const Frame& f){return time<f.time;});
        const Frame& a=*(next-1);
        if (a.area!=area || (!(a.flags&2) && elapsed-a.time>200)) return false;
        out={};
        out.riding=(a.flags&1)!=0;
        out.model=a.model;
        out.area=area;
        out.position=a.position; out.right=a.right; out.forward=a.forward; out.up=a.up;
        if (next!=frames.end() && !(a.flags&2) && next->flags==a.flags &&
            next->model==a.model && next->area==area && next->time-a.time<=200)
        {
            const float f=float(elapsed-a.time)/float(next->time-a.time);
            auto d=next->position+a.position*-1.f;
            if (d.x*d.x+d.y*d.y+d.z*d.z<100.f)
            {
                out.position=a.position+d*f;
                out.right=a.right*(1-f)+next->right*f;
                out.forward=a.forward*(1-f)+next->forward*f;
                out.up=a.up*(1-f)+next->up*f;
            }
        }
        return true;
    }
};
template<class Frame>
bool encodeVehicleReplay(const Replay& replay,Bytes& bytes)
{
    bytes.assign(8,0);
    DWORD header[2]{magic,0};
    if (!replay.exportFrames([&](DWORD t,const Sample& s,bool hold) {
        Frame f{t,s.position,s.right,s.forward,s.up,WORD(s.riding ? s.model : 0),s.area,BYTE(s.riding+2*hold)};
        if (!f.valid() || ++header[1]>maxFrames) return false;
        const auto n=bytes.size();
        bytes.resize(n+sizeof(f));
        memcpy(bytes.data()+n,&f,sizeof(f));
        return true;
    })) return false;
    memcpy(bytes.data(),header,8);
    VehicleReference<Frame> check;
    return check.decode(bytes.data(),DWORD(bytes.size()));
}
}
