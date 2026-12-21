#pragma once
#include "Sample.h"
#include "core/replay/Timeline.h"

namespace ghost
{
struct VehicleMotion
{
    using Sample=ghost::Sample;
    using Space=BYTE;
    static void target(const Sample& actor,const Sample& vehicle,BYTE area,Sample& out)
    {
        if (!actor.riding && vehicle.riding && vehicle.area==area) out=vehicle;
    }
    static void blend(Sample& out,Sample* target,const Sample& pose,const Sample& vehicle,BYTE area,float f)
    {
        interpolate(out,pose,f);
        if (target && target->riding)
        {
            const Sample& next=pose.riding ? pose : vehicle;
            if (next.riding && next.area==area && next.mesh==target->mesh && next.mesh)
                interpolate(*target,next,f);
        }
    }

private:
    static void interpolate(Sample& out, const Sample& next, float f)
    {
        const auto d = next.position + out.position * -1.f;
        if (out.model==next.model && out.riding==next.riding &&
            d.x*d.x+d.y*d.y+d.z*d.z < 100.f)
        {
            if (out.mesh == next.mesh)
            {
                out.nextPalette = next.palette;
                out.blend = f;
            }
            auto mix = [f](Position x, Position y) { return x*(1-f) + y*f; };
            out.position = mix(out.position, next.position);
            out.right = mix(out.right, next.right);
            out.forward = mix(out.forward, next.forward);
            out.up = mix(out.up, next.up);
        }
    }
};
using Replay=Timeline<VehicleMotion>;
}
