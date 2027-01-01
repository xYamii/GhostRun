#pragma once
#include "core/WindowsApi.h"
#include "core/replay/Position.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ghost::hl
{
struct Pose
{
    Position place{};
    float yaw{};
    BYTE body{};                    // animation number in player.mdl
};

// Submitted as a plain model, a player shows one animation. Use the legs while
// they move and the weapon stance otherwise. Jumps and swimming are whole body.
inline BYTE bodyAnimation(int sequence,int legs)
{
    const bool whole=sequence>=8 && sequence<=11;
    const bool moving=legs==3 || legs==4 || legs==6 || legs==8 || legs==9 || legs==12 || legs==13;
    return BYTE(!whole && moving ? legs : sequence);
}

// One run through any number of maps. Times are milliseconds on the run clock,
// which stops during loads and never goes back when a save is loaded.
//
// GHL1 file: "GHL1", then 32-byte records. A map record names the next map
// number before any sample uses it. A file cut short stays readable.
class Run
{
public:
    static constexpr DWORD interval=33, maxTime=12*60*60*1000;
    static constexpr DWORD magic=0x314C4847;
    static constexpr size_t mapLength=24;
#pragma pack(push,1)
    struct Record
    {
        BYTE kind;                  // 0 sample, 1 map name
        BYTE map, body, broken;     // broken: a load, level change or teleport led here
        DWORD time;
        union
        {
            struct { Position place; float yaw; BYTE unused[8]; } at;
            char name[mapLength];
        };
    };
#pragma pack(pop)
    static_assert(sizeof(Record)==32);
    struct Arrival { std::string map; DWORD time; };

    std::vector<Record> samples;
    std::vector<std::string> maps;
    std::vector<Arrival> arrivals;  // first time on each map

    bool empty() const { return samples.empty(); }
    DWORD duration() const { return empty() ? 0 : samples.back().time; }
    const std::string& mapOf(const Record& r) const { return maps[r.map]; }

    // Appends the records this frame produced, for writing to disk.
    void add(DWORD time,const char* map,const Pose& pose,bool broken,std::vector<Record>& written)
    {
        if (time>maxTime || (!empty() && time<duration())) return;
        if (!empty() && !broken && time<duration()+interval) return;
        const std::string name(map,strnlen(map,mapLength-1));
        auto known=std::find(maps.begin(),maps.end(),name);
        if (known==maps.end())
        {
            if (maps.size()>=255) return;
            Record entry{};
            entry.kind=1;
            entry.map=BYTE(maps.size());
            entry.time=time;
            memcpy(entry.name,name.data(),name.size());
            append(entry);
            written.push_back(entry);
            known=maps.end()-1;
        }
        Record sample{};
        sample.map=BYTE(known-maps.begin());
        sample.body=pose.body;
        sample.broken=broken;
        sample.time=time;
        sample.at.place=pose.place;
        sample.at.yaw=pose.yaw;
        append(sample);
        written.push_back(sample);
    }

    bool decode(const BYTE* data,size_t length)
    {
        *this={};
        DWORD head{};
        if (length<4) return false;
        memcpy(&head,data,4);
        if (head!=magic) return false;
        for (size_t at=4;at+sizeof(Record)<=length;at+=sizeof(Record))
        {
            Record r;
            memcpy(&r,data+at,sizeof(r));
            if (!append(r)) break;                              // keep what came before damage
        }
        return samples.size()>1;
    }

    // Where the runner was. False before the start and after the end.
    bool at(DWORD time,std::string& map,Pose& pose) const
    {
        const auto next=std::upper_bound(samples.begin(),samples.end(),time,
            [](DWORD t,const Record& r) { return t<r.time; });
        if (next==samples.begin() || (next==samples.end() && time>duration())) return false;
        const Record& a=*(next-1);
        map=mapOf(a);
        pose={a.at.place,a.at.yaw,a.body};
        if (next==samples.end() || next->broken || next->map!=a.map) return true;   // wait, then jump
        const float f=float(time-a.time)/float(next->time-a.time);
        pose.place=a.at.place+(next->at.place+a.at.place*-1)*f;
        pose.yaw=a.at.yaw+std::remainder(next->at.yaw-a.at.yaw,360.f)*f;
        return true;
    }

    bool arrival(const std::string& map,DWORD& time) const
    {
        for (const auto& a:arrivals) if (a.map==map) { time=a.time; return true; }
        return false;
    }

private:
    bool append(const Record& r)
    {
        if (r.time>maxTime || (!empty() && r.time<duration())) return false;
        if (r.kind==1)
        {
            if (r.map!=maps.size() || !r.name[0] || r.name[mapLength-1]) return false;
            maps.emplace_back(r.name);
            return true;
        }
        if (r.kind || r.map>=maps.size() || !std::isfinite(r.at.yaw) || !bounded(r.at.place,65536)) return false;
        DWORD seen{};
        if (!arrival(maps[r.map],seen)) arrivals.push_back({maps[r.map],r.time});
        samples.push_back(r);
        return true;
    }
};
}
