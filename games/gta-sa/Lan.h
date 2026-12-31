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
constexpr BYTE protocol=37;

// FNV-1a identifies accidental setup differences. The local SHA-256 checks
// still authenticate each checkpoint against the compiled catalogue.
inline SetupId setupId(const Segment& plan)
{
    if (!plan.first) return {};
    auto append=[](uint64_t& hash,const void* bytes,size_t length) {
        auto p=static_cast<const BYTE*>(bytes);
        for (size_t i=0;i<length;++i) hash=(hash^p[i])*1099511628211ULL;
    };
    static const uint64_t catalogue=[&] {
        uint64_t hash=14695981039346656037ULL;
        // Older clients reject the explicit DNF byte. Require matching
        // scoring rules before a segment can start.
        constexpr BYTE cheatDnf=1;
        append(hash,&cheatDnf,1);
        for (const auto& cp:checkpoints)
        {
            const BYTE key[]={BYTE(cp.satchel),BYTE(cp.number),BYTE(canonical(cp.number))};
            append(hash,key,sizeof(key));
            append(hash,cp.sha256,64);
            if (const auto* rep=v1Replay(cp.number)) append(hash,rep->sha256,64);
        }
        for (const auto& start:schools)
        {
            append(hash,&start.flag,sizeof(start.flag));
            append(hash,&start.save.number,sizeof(start.save.number));
            append(hash,&start.unlocked,sizeof(start.unlocked));
            append(hash,&start.selected,sizeof(start.selected));
            for (const auto& test:start.tests) append(hash,&test.id,1);
            append(hash,start.save.sha256,64);
        }
        for (const auto& save:practiceSaves) append(hash,save.sha256,64);
        for (const auto& step:missions)
        {
            append(hash,&step.checkpoint,1);
            append(hash,step.thread,strlen(step.thread)+1);
            append(hash,step.pass,strlen(step.pass)+1);
            append(hash,&step.flag,sizeof(step.flag));
        }
        for (unsigned i=1;i<std::size(activities);++i)
        {
            append(hash,activities[i].thread,strlen(activities[i].thread)+1);
            append(hash,&goals[i].maximum,1);
        }
        for (const auto& event:challenge::events)
        {
            append(hash,event.thread,strlen(event.thread)+1);
            append(hash,&event.flag,sizeof(event.flag));
            append(hash,&event.target,1);
        }
        for (const auto& course:challenge::courses) append(hash,course.title,strlen(course.title)+1);
        // Race lists name native course IDs: a changed catalogue must not
        // match an older build's list.
        append(hash,&tournament::catalogueVersion,1);
        for (const auto& c:tournament::courses)
        {
            const BYTE key[]={c.id,BYTE(c.venue)};
            append(hash,key,sizeof(key));
            append(hash,c.name,strlen(c.name)+1);
        }
        return hash;
    }();
    uint64_t hash=catalogue;
    append(hash,&plan,sizeof(plan));
    // A client that would start the timer at the airstrip cannot join
    // a named race that waits for the native grid.
    if (const int course=plan.namedCourse(); course>=0) append(hash,&course,sizeof(course));
    return {DWORD(hash),DWORD(hash>>32)};
}

// The wire format is little endian, IEEE binary32. State carries no pointers,
// paths, cache indices or geometry. Custom saves use a separate packet kind.
struct Bone { int16_t v[12]; };
using Control=RaceControl<Segment,share::Offer>;
// The game allocates 400 entry/exit slots; allow headroom for limit mods.
constexpr WORD maxDoor=1024;
// CPed::m_pEnex (+0x78C) is set to the entry/exit used when an interior
// loads and cleared outside (0x4406DE). As the save code does (0x5D444C),
// use the linked marker (+0x38) and its index in the pool at 0x96A7D8.
// Two runners in copies of one shared interior then differ by entrance.
inline WORD doorOf(uintptr_t ped)
{
    struct Pool { uintptr_t objects, flags; int size; };
    uintptr_t enex{}, link{}, pool{};
    Pool p{};
    if (!ped || !readAt(ped,0x78C,enex) || !enex) return 0;
    if (readAt(enex,0x38,link) && link) enex=link;
    if (!readAt(0x96A7D8,0,pool) || !pool || !readAt(pool,0,p) || p.size<1 || p.size>maxDoor ||
        enex<p.objects) return 0;
    const uintptr_t offset=enex-p.objects;
    if (offset%0x3C || offset/0x3C>=uintptr_t(p.size)) return 0;
    return WORD(offset/0x3C+1);
}
// Peers are drawn only in the viewer's area, and inside a shared interior
// only when both came in through the same door (or either is unknown).
inline bool sameRoom(BYTE area,WORD door,BYTE peerArea,WORD peerDoor)
{
    return area==peerArea && (!door || !peerDoor || door==peerDoor);
}

// Announce the same command until the whole roster has loaded or the host stops.
enum class RunSignal : BYTE { None, Stop, NeedsLoad, Failed, Retrying };
struct State
{
    Pose actor, target;
    // 42 bones fit in six bits. Keep the datagram size unchanged.
    BYTE entering:1, holding:1, count:6;
    SubProgress sub;
    Presence presence;
    Bone bones[maxBones];
    Control control;
    Progress progress;
    // The entry/exit the runner came in through, as a pool index + 1,
    // or 0 outside and after a scripted teleport. Same index on every PC.
    WORD door;
    BYTE loadMask;       // fixed set of runners for this load epoch
    RunSignal signal;
    RunnerName name;    // sender's chosen name, NUL padded; empty for none

    // Older peers ignore the unused target when entering is clear.
    bool hasTarget() const { return entering || target.model==jetpackModel; }
};
static_assert(maxBones<64 && sizeof(Header)==16 && sizeof(Pose)==52 && sizeof(State)==1356);

// Race tournaments: the one-based leg rides in the first reserved progress
// byte. The host sends the leg it is preparing or racing; a runner echoes
// it once its native grid for that leg is verified, and with its finishes.
// Zero outside a race list. lan::Track strips it before core sees progress.
inline BYTE wireLeg(const State& s) { return s.progress.reserved[0]; }
inline void setWireLeg(State& s,BYTE leg) { s.progress.reserved[0]=leg; }
// A one-based school test is display-only, independent of earned splits.
inline BYTE wireTest(const State& s) { return s.progress.reserved[1]; }
inline void setWireTest(State& s,BYTE test) { s.progress.reserved[1]=test; }
// The runner's chosen ghost colour rides behind the name's terminator as RGB.
// Zero means the seat colour. The lowest blue bit instead marks a gesture
// tagged Nsfw, so that viewers can hide it. lan::Track strips it before names are compared.
constexpr size_t wireColorAt=nameLength+1;
static_assert(wireColorAt+3==std::tuple_size<RunnerName>::value);
inline DWORD wireColor(const State& s)
{
    DWORD rgb=0;
    for (size_t i=wireColorAt;i<s.name.size();++i) rgb=rgb<<8 | BYTE(s.name[i]);
    rgb&=~1u;
    return rgb ? rgb|0xFF000000 : 0;
}
inline bool wireNsfw(const State& s) { return s.name.back()&1; }
inline void setWireColor(State& s,DWORD color,bool nsfw=false)
{
    color=(color&~1u) | DWORD(nsfw);
    for (size_t i=s.name.size();i-->wireColorAt;color>>=8) s.name[i]=char(color&255);
}
// The chosen character uses the five bits a door index never needs. Like
// the colour it stays out of the track, where doors are compared directly.
constexpr int doorBits=11;
static_assert(maxDoor<(1<<doorBits));
inline int wireCharacter(const State& s) { return s.door>>doorBits; }
inline void setWireCharacter(State& s,int character)
{
    s.door=WORD((s.door&((1<<doorBits)-1)) | character<<doorBits);
}
static_assert(sizeof(Datagram)==1400 && sizeof(SaveChunk)==sizeof(State));
static_assert(sizeof(SharedChunk)==sizeof(State));

inline bool validPose(const Pose& p)
{
    if (p.area>18 || p.vehicle>1 || (p.vehicle ? p.model<400 || p.model>611 : p.model!=0))
        return false;
    return bounded(p.position,20000) && validBasis(p.right,p.forward,p.up);
}
inline bool valid(const State& s)
{
    const auto& c=s.control;
    const int door=s.door&((1<<doorBits)-1);
    if (!validControl(c,s.presence)) return false;
    const bool organizer=s.presence==Presence::Organizer;
    if (s.signal>RunSignal::Retrying || (s.loadMask && (s.signal!=RunSignal::None ||
        !c.epoch || c.runners || !c.segment.first || bool(s.loadMask&1)==organizer)) ||
        (s.signal==RunSignal::Stop && (!c.epoch || c.runners)) ||
        (s.signal==RunSignal::Retrying && (!c.ready || !s.holding || !c.epoch || s.presence!=Presence::World)) ||
        (s.signal==RunSignal::Failed && c.ready) || door>maxDoor || (door && !s.actor.area) ||
        !c.segment.valid() || c.request>saves::chunks ||
        (c.segment.source && c.segment.hash==SaveHash{}) ||
        (c.segment.newGame() && (c.files.length || c.request)) ||
        (c.segment.source==packSource && !c.files.length))
        return false;
    // Only the host sends a segment, so only its leg is checked against the list.
    auto progress=s.progress;
    const BYTE leg=wireLeg(s);
    const BYTE test=wireTest(s);
    if (s.sub.done>s.sub.total || (s.sub.total && (test || !progress.active || !c.epoch ||
        !c.ready || s.presence!=Presence::World || s.signal==RunSignal::Retrying))) return false;
    if (test)
    {
        if (leg || !c.epoch || !progress.active || test>SchoolStart::maxTests) return false;
        const auto* school=c.segment.school();
        if (c.segment.first && (!school || test>school->count())) return false;
    }
    progress.reserved[0]=progress.reserved[1]=0;
    if (!progress.valid() || (progress.dnf && (!c.epoch || !c.ready || s.presence!=Presence::World)) ||
        leg>tournament::maxLegs || (leg && !c.epoch) ||
        (c.segment.first && leg>c.segment.legs()))
        return false;
    // A name is empty or cleanName text, NUL padded up to the colour.
    const size_t nameEnd=strnlen(s.name.data(),wireColorAt);
    RunnerName clean{};
    if (nameEnd==wireColorAt || (nameEnd && !cleanName(s.name.data(),nameEnd,clean)))
        return false;
    for (size_t k=nameEnd;k<wireColorAt;++k) if (s.name[k]) return false;
    if (s.presence!=Presence::World)
    {
        const Pose empty{};
        return s.holding==1 && !s.entering && !s.count && !door && !c.countdownAck &&
            (!c.runners || organizer) && (!c.ready || s.presence==Presence::Title) &&
            !memcmp(&s.actor,&empty,sizeof(Pose)) && !memcmp(&s.target,&empty,sizeof(Pose));
    }
    if (!validPose(s.actor) || s.count>maxBones || (s.actor.vehicle && (s.count || s.hasTarget())))
        return false;
    if (s.target.model==jetpackModel)
        return !s.entering && s.target.vehicle==1 && s.actor.area==s.target.area &&
            bounded(s.actor.position+s.target.position*-1,3) &&
            validBasis(s.target.right,s.target.forward,s.target.up);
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

inline void capturePose(Models& cache,State& outgoing,uintptr_t entity,Sample actor,uintptr_t slot=0xB7CD98)
{
    outgoing={};
    Sample target{};
    const auto part=companion(entity,actor,target,slot);
    if (part)
    {
        // The wire palette belongs to the pedestrian. Keep it on the actor
        // and send the ridden bike in the same slot used while mounting.
        if (actor.riding)
        {
            std::swap(actor,target);
            entity=part;
        }
        if (target.model==jetpackModel) cache.captureModel(part,jetpackModel);
        else outgoing.entering=1;
        outgoing.target=encode(target);
    }
    outgoing.actor=encode(actor);
    if (actor.riding) return;
    if (actor.area) outgoing.door=doorOf(entity);
    cache.capture(entity,actor);
    const Transform *a{}, *b{};
    const auto* mesh=cache.resolve(actor,a,b);
    if (mesh && a && mesh->bind.size()<=maxBones)
    {
        outgoing.count=BYTE(mesh->bind.size());
        for (unsigned i=0;i<outgoing.count;++i)
            if (!packBone(a[i],outgoing.bones[i])) outgoing.count=0;
    }
}

struct Track : VehicleTrack<PeerHistory<State>>
{
    BYTE schoolTest{};
    DWORD color{};  // chosen ghost colour, or 0 for the seat colour
    DWORD nsfwAt{};     // last snapshot marked Nsfw, or 0
    int character{};    // index into characters, 0 for CJ
    BYTE leg{};     // wireLeg of the latest accepted snapshot
    void update(State s,uint64_t time,DWORD now)
    {
        leg=wireLeg(s);
        setWireLeg(s,0);
        schoolTest=wireTest(s);
        setWireTest(s,0);
        color=wireColor(s);
        if (wireNsfw(s)) nsfwAt=now|1;
        setWireColor(s,0);
        character=wireCharacter(s);
        setWireCharacter(s,0);
        VehicleTrack::update(s,time,now);
    }
    // Outlast the fade-out and the blend from the last marked pose.
    bool nsfw(DWORD now) const { return nsfwAt && LONG(now-nsfwAt)<500; }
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

struct SaProtocol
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
    static void offsetDemo(State& reply)
    {
        reply.signal=RunSignal::None;
        reply.loadMask=0;
        reply.actor.position.x+=4;
        if (reply.hasTarget()) reply.target.position.x+=4;
    }
};
using Session=RoomSession<SaProtocol>;
using Mirror=LoopbackRoom<SaProtocol>;
}
