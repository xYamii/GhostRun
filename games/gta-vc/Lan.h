#pragma once
#include "core/network/Session.h"
#include "Models.h"
#include "games/gta-common/Pose.h"
#include "Missions.h"
#include "Start.h"
#include "Publication.h"

namespace ghost::lan
{
constexpr int maxBones=42;
// Distinct from the other games' protocols: they can share a relay.
constexpr BYTE protocol=129;

// FNV-1a identifies accidental setup differences. The SHA-256 of the save
// still authenticates what each runner loads.
inline SetupId setupId(const Segment& plan)
{
    if (!plan.first) return {};
    auto append=[](uint64_t& hash,const void* bytes,size_t length) {
        auto p=static_cast<const BYTE*>(bytes);
        for (size_t i=0;i<length;++i) hash=(hash^p[i])*1099511628211ULL;
    };
    static const uint64_t catalogue=[&] {
        uint64_t hash=14695981039346656037ULL;
        for (const auto& step:missions)
        {
            append(hash,&step.checkpoint,1);
            append(hash,step.thread,strlen(step.thread)+1);
            append(hash,&step.flag,sizeof(step.flag));
        }
        return hash;
    }();
    uint64_t hash=catalogue;
    append(hash,&plan,sizeof(plan));
    return {DWORD(hash),DWORD(hash>>32)};
}

// The wire format is little endian, IEEE binary32. State carries no pointers,
// paths, cache indices or geometry. Custom saves use a separate packet kind.
struct Bone { int16_t v[12]; };
using Control=RaceControl<Segment,share::Offer>;
// Announce the same command until the whole roster has loaded or the host stops.
enum class RunSignal : BYTE { None, Stop, NeedsLoad, Failed, Retrying };
struct State
{
    Pose actor, target;
    BYTE entering, count, holding;
    Presence presence;
    Bone bones[maxBones];
    Control control;
    Progress progress;
    WORD unused;         // always zero
    BYTE loadMask;       // fixed set of runners for this load epoch
    RunSignal signal;
    RunnerName name;    // sender's chosen name, NUL padded; empty for none
    bool hasTarget() const { return entering!=0; }
};
static_assert(sizeof(Header)==16 && sizeof(Pose)==52 && sizeof(State)==1356);

static_assert(sizeof(Datagram)==1400 && sizeof(SaveChunk)==sizeof(State));
static_assert(sizeof(SharedChunk)==sizeof(State));

inline bool validPose(const Pose& p)
{
    if (p.area>vc::maxInterior || p.vehicle>1 || (p.vehicle ? !vc::vehicleModel(p.model) : p.model!=0))
        return false;
    auto unit=[](Position a){ return std::abs(dot(a,a)-1.f)<.15f; };
    return bounded(p.position,20000) && unit(p.right) && unit(p.forward) && unit(p.up) &&
        std::abs(dot(p.right,p.forward))<.15f && std::abs(dot(p.right,p.up))<.15f &&
        std::abs(dot(p.up,p.forward))<.15f;
}
inline bool valid(const State& s)
{
    const auto& c=s.control;
    if (!validControl(c,s.presence)) return false;
    const bool organizer=s.presence==Presence::Organizer;
    if (s.signal>RunSignal::Retrying || (s.loadMask && (s.signal!=RunSignal::None ||
        !c.epoch || c.runners || !c.segment.first || bool(s.loadMask&1)==organizer)) ||
        (s.signal==RunSignal::Stop && (!c.epoch || c.runners)) ||
        (s.signal==RunSignal::Retrying && (!c.ready || !s.holding || !c.epoch || s.presence!=Presence::World)) ||
        (s.signal==RunSignal::Failed && c.ready) || s.unused ||
        !c.segment.valid() || c.request>saves::chunks ||
        (c.segment.source && c.segment.hash==SaveHash{}) ||
        (c.segment.newGame() && (c.files.length || c.request)) ||
        (c.segment.source==packSource && !c.files.length))
        return false;
    if (!s.progress.valid() || s.progress.dnf) return false;
    // A name is empty or cleanName text followed only by NUL padding.
    const size_t nameEnd=strnlen(s.name.data(),s.name.size());
    RunnerName clean{};
    if (nameEnd==s.name.size() || (nameEnd && !cleanName(s.name.data(),nameEnd,clean)))
        return false;
    for (size_t k=nameEnd;k<s.name.size();++k) if (s.name[k]) return false;
    if (s.presence!=Presence::World)
    {
        const Pose empty{};
        return s.holding==1 && !s.entering && !s.count && !c.countdownAck &&
            (!c.runners || organizer) && (!c.ready || s.presence==Presence::Title) &&
            !memcmp(&s.actor,&empty,sizeof(Pose)) && !memcmp(&s.target,&empty,sizeof(Pose));
    }
    if (!validPose(s.actor) || s.holding>1 || s.entering>1 ||
        s.count>maxBones || (s.actor.vehicle && (s.count || s.entering)))
        return false;
    if (s.entering && (!validPose(s.target) || !s.target.vehicle || s.actor.area!=s.target.area ||
        !bounded(s.actor.position+s.target.position*-1,80)))
        return false;
    return true;
}
inline bool packBone(const Transform& m, Bone& b)
{
    int i=0;
    for (auto v:{m.x,m.y,m.z,m.t})
        for (auto f:{v.x,v.y,v.z})
        {
            if (!(std::abs(f)<4.f))
                return false;
            b.v[i++]=int16_t(std::round(f*8191.f));
        }
    return true;
}
inline Transform unpackBone(const Bone& b)
{
    auto vec=[&](int i) {
        return Position{b.v[i]/8191.f,b.v[i+1]/8191.f,b.v[i+2]/8191.f};
    };
    return {vec(0),vec(3),vec(6),vec(9)};
}

struct Track : VehicleTrack<PeerHistory<State>>
{
    bool urgent(const State& next) const
    {
        return next.signal==RunSignal::Retrying && current.signal!=RunSignal::Retrying &&
            next.control.epoch==current.control.epoch && current.control.ready;
    }
    // GenericLoad blocks the main thread. During a verified race retry
    // reserve this runner's seat instead of immediately declaring a DNF.
    bool active(DWORD now) const
    {
        return stamp && now-arrived<(current.signal==RunSignal::Retrying ? 30000u : timeout);
    }
};

struct VcProtocol
{
    using State=lan::State;
    using Track=lan::Track;
    using Control=lan::Control;
    using Segment=ghost::Segment;
    using Transfer=saves::Transfer;
    using Publication=share::Publication;
    using Offer=share::Offer;
    static constexpr BYTE version=protocol;
    static constexpr auto valid=lan::valid;
    static constexpr auto setupId=lan::setupId;
    static constexpr auto selected=StartRules::selected;
    static bool hasSave(const Segment& plan) { return plan.source!=0; }
    static const SaveHash& saveHash(const Segment& plan) { return plan.hash; }
};
using Session=RoomSession<VcProtocol>;
}
