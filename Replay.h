#pragma once
#include <array>
#include "Telemetry.h"

namespace ghost
{
inline Position operator+(Position a, Position b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Position operator*(Position a, float f) { return {a.x*f,a.y*f,a.z*f}; }

class Replay
{
    struct Frame { DWORD time; Sample pose, target; bool hold; };
    std::array<Frame, 20 * 60 * 30 + 1> frames{};
    size_t count{}, cursor{};
    DWORD start{}, nextCapture{};
public:
    enum Mode { Idle, Recording, Playing };
    Mode mode = Idle;
    template<class Write>
    bool exportFrames(Write write) const
    {
        if (mode==Recording || count<2 || !duration()) return false;
        for (size_t i=0;i<count;++i)
            if (!write(frames[i].time,frames[i].pose,frames[i].hold)) return false;
        return true;
    }
    DWORD duration() const { return count ? frames[count-1].time : 0; }
    DWORD elapsed(DWORD now) const { return mode == Idle ? duration() : now - start; }
    bool due(DWORD now) const { return mode == Recording && elapsed(now) >= nextCapture; }

    void record(DWORD now, const Sample& s, const Sample& target = {})
    {
        mode = Recording;
        count = 1;
        start = now;
        nextCapture = 50;
        frames[0] = {0, s, target, false};
    }
    void nativePlayback(DWORD now)
    {
        if (mode != Recording || frames[count-1].hold)
            return;
        // Keep the last live mesh and skeleton for the whole native replay.
        // The next live capture ends the hold without interpolating the jump.
        const auto last = frames[count-1];
        frames[count++] = {elapsed(now), last.pose, last.target, true};
        nextCapture = elapsed(now);
        if (count == frames.size())
            mode = Idle;
    }
    void capture(DWORD now, const Sample& s, const Sample& target = {})
    {
        if (!due(now))
            return;
        nextCapture = (elapsed(now)/50 + 1)*50;
        frames[count++] = {elapsed(now), s, target, false};
        if (count == frames.size())
            mode = Idle;
    }
    void play(DWORD now)
    {
        if (count < 2)
            return;
        cursor = 0;
        start = now;
        mode = Playing;
    }
    bool pose(DWORD now, BYTE area, Sample& out, Sample* target = nullptr)
    {
        if (target)
            *target = {};
        const auto t = elapsed(now);
        if (mode != Playing)
            return false;
        if (t > duration())
        {
            mode = Idle;
            return false;
        }
        while (cursor+1 < count && frames[cursor+1].time <= t)
            ++cursor;
        const auto& a = frames[cursor];
        if (a.pose.area != area || (!a.hold && t - a.time > 200))
            return false;
        out = a.pose;
        if (target && !out.riding && a.target.riding && a.target.area==area)
            *target = a.target;
        if (a.hold || cursor+1 == count)
            return true;
        const auto& b = frames[cursor+1];
        const auto gap = b.time - a.time;
        if (b.hold || gap>200 || area!=b.pose.area)
            return true;
        const float f = float(t - a.time) / float(gap);
        interpolate(out,b.pose,f);
        if (target && target->riding)
        {
            const Sample& next=b.pose.riding ? b.pose : b.target;
            if (next.riding && next.area==area && next.mesh==target->mesh && next.mesh)
                interpolate(*target,next,f);
        }
        return true;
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
}
