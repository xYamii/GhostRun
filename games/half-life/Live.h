#pragma once
#include "core/network/Topics.h"
#include "Run.h"
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

// The other runners in a room, drawn as they are now. Two topics matter to a
// member: "presence", which says where everyone is, and the poses of the map it
// is on. A separate thread talks to the relay, so a game that is loading still
// counts as connected.
namespace ghost::hl
{
enum class Doing : BYTE { Idle, Running, Finished, Loading, Left };

// What the game thread knows about the player each frame.
struct Local
{
    std::string map;                // empty hides the player, for example in a demo
    uint32_t epoch{};               // changes with every load, level change and teleport
    Pose pose{};
    uint32_t run{};                 // number of the run, 0 before the first
    DWORD time{}, arrived{};        // run clock now, and when first on this map
    Doing doing=Doing::Idle;
};

#pragma pack(push,1)
struct PresenceWire
{
    uint64_t client;
    DWORD sent, epoch, run, time, arrived;
    BYTE doing, zero[3];
    char name[16], map[24];
};
struct PoseWire
{
    uint64_t client;
    DWORD sent, epoch;
    Position place;
    float yaw;
    BYTE body, zero[3];
};
#pragma pack(pop)
static_assert(sizeof(PresenceWire)==72 && sizeof(PoseWire)==36);

// Poses arrive unevenly. Show them slightly late and glide between them.
class Track
{
    struct Sample { int64_t sent; uint32_t epoch; Pose pose; };
    std::deque<Sample> samples;
    double offset{};                // our clock minus theirs, by the fastest packet
public:
    static constexpr int64_t delay=100, longestGlide=250;
    static constexpr size_t kept=40;

    bool empty() const { return samples.empty(); }
    uint32_t epoch() const { return empty() ? 0 : samples.back().epoch; }
    void clear() { samples.clear(); }
    void add(int64_t received,int64_t sent,uint32_t epoch,const Pose& pose)
    {
        if (!empty() && (sent<=samples.back().sent || epoch<samples.back().epoch)) return;
        const double apart=double(received-sent);
        // Follow slow drift between two PC clocks, but not a burst of late packets.
        if (empty() || apart<offset) offset=apart;
        else offset+=(std::min)(apart-offset,1000.)*.01;
        samples.push_back({sent,epoch,pose});
        if (samples.size()>kept) samples.pop_front();
    }
    bool at(int64_t now,Pose& pose,uint32_t& epoch) const
    {
        if (empty()) return false;
        const double time=double(now)-offset-delay;
        size_t next=0;
        while (next<samples.size() && double(samples[next].sent)<=time) ++next;
        const Sample& a=samples[next ? next-1 : 0];
        pose=a.pose;
        epoch=a.epoch;
        if (!next || next==samples.size()) return true;
        const Sample& b=samples[next];
        if (a.epoch!=b.epoch || b.sent-a.sent>longestGlide) return true;       // wait, then jump
        const float f=float((time-double(a.sent))/double(b.sent-a.sent));
        pose.place=a.pose.place+(b.pose.place+a.pose.place*-1)*f;
        pose.yaw=a.pose.yaw+std::remainder(b.pose.yaw-a.pose.yaw,360.f)*f;
        return true;
    }
};

struct Runner
{
    std::string name, map;
    Doing doing=Doing::Idle;
    bool lost{};                    // nothing heard for a while
    DWORD time{};
    std::map<std::string,DWORD> arrivals;   // first time on each map of this run
    bool visible{};
    Pose pose{};
};

class Room
{
public:
    static constexpr int64_t poseEvery=50, repeat=1000, stalled=750, lostAfter=5000, forgetAfter=60000;
    enum Stream : BYTE { presenceStream, poseStream };

    Room(const topics::Code& code,const RunnerName& name,topics::Transport transport)
        : shared(std::make_shared<Shared>())
    {
        // The thread owns what it uses. Leaving never waits for it, because a
        // name lookup can block for seconds.
        std::thread(work,shared,code,name,transport).detach();
    }
    ~Room() { shared->quit=true; }
    Room(const Room&)=delete;
    Room& operator=(const Room&)=delete;

    void update(const Local& local)
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        shared->local=local;
        shared->drawn=clock();
    }
    std::vector<Runner> runners() const
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        const int64_t now=clock();
        std::vector<Runner> out;
        for (const auto& peer:shared->peers)
        {
            Runner r=peer.shown;
            r.lost=now-peer.heard>=lostAfter;
            if (r.doing==Doing::Running) r.time+=DWORD((std::min)(now-peer.heard,repeat));  // told once a second
            uint32_t epoch{};
            // Poses of an older epoch, or of a map they left, are not where they are.
            r.visible=!r.lost && !r.map.empty() && r.map==shared->local.map && peer.track.at(now,r.pose,epoch) &&
                epoch>=peer.epoch;
            out.push_back(std::move(r));
        }
        return out;
    }
    topics::Client::State state() const { return shared->state; }
    bool tcp() const { return shared->tcp; }

    static int64_t clock()
    {
        LARGE_INTEGER now{},frequency{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        return int64_t(double(now.QuadPart)*1000/double(frequency.QuadPart));
    }

private:
    struct Peer
    {
        uint64_t client{};
        int64_t heard{};
        DWORD presenceSequence{}, poseSequence{};
        uint32_t epoch{}, run{};
        Runner shown;
        Track track;
        uint64_t trackTopic{};
    };
    struct Shared
    {
        std::mutex mutex;
        Local local;
        int64_t drawn{};
        std::vector<Peer> peers;    // in the order they appeared
        std::atomic<topics::Client::State> state{topics::Client::State::Connecting};
        std::atomic<bool> quit{}, tcp{};
    };
    std::shared_ptr<Shared> shared;

    static bool cleanMap(const char (&map)[24])
    {
        const size_t length=strnlen(map,sizeof(map));
        for (size_t i=0;i<length;++i) if (!isalnum(BYTE(map[i])) && !strchr("_-",map[i])) return false;
        return length<sizeof(map);
    }
    static void hearPresence(Shared& shared,const PresenceWire& w,DWORD sequence,int64_t now)
    {
        RunnerName name{};
        if (!cleanMap(w.map) || w.doing>BYTE(Doing::Left) || w.name[15] || !cleanName(w.name,strlen(w.name),name)) return;
        std::lock_guard<std::mutex> lock(shared.mutex);
        auto& peers=shared.peers;
        auto p=std::find_if(peers.begin(),peers.end(),[&](const Peer& x) { return x.client==w.client; });
        if (w.doing==BYTE(Doing::Left)) { if (p!=peers.end()) peers.erase(p); return; }
        if (p==peers.end())
        {
            // A runner whose game crashed comes back as a new member.
            const auto old=std::find_if(peers.begin(),peers.end(),[&](const Peer& x) {
                return x.shown.name==name.data() && now-x.heard>=lostAfter; });
            if (old!=peers.end()) peers.erase(old);
            if (peers.size()>=lan::capacity) return;
            peers.push_back({});
            p=peers.end()-1;
            p->client=w.client;
        }
        else if (sequence<=p->presenceSequence) return;
        p->presenceSequence=sequence;
        p->heard=now;
        if (w.run!=p->run) p->shown.arrivals.clear();
        p->run=w.run;
        p->epoch=w.epoch;
        p->shown.name=name.data();
        p->shown.map=w.map;
        p->shown.doing=Doing(w.doing);
        p->shown.time=w.time;
        if (w.run && w.map[0] && p->shown.arrivals.size()<256) p->shown.arrivals.emplace(w.map,w.arrived);
    }
    static void hearPose(Shared& shared,const PoseWire& w,uint64_t topic,DWORD sequence,int64_t now)
    {
        if (!std::isfinite(w.yaw) || !bounded(w.place,65536)) return;
        std::lock_guard<std::mutex> lock(shared.mutex);
        for (auto& p:shared.peers)
        {
            if (p.client!=w.client || sequence<=p.poseSequence) continue;
            p.poseSequence=sequence;
            if (topic!=p.trackTopic) p.track.clear();
            p.trackTopic=topic;
            p.track.add(now,w.sent,w.epoch,{w.place,w.yaw,w.body});
        }
    }

    static void work(std::shared_ptr<Shared> shared,topics::Code code,RunnerName name,topics::Transport transport)
    {
        topics::Client client(code,transport);
        SecureZeroMemory(&code.secret,sizeof(code.secret));
        const uint64_t presenceTopic=client.keys.topic("presence");
        uint64_t poseTopic{};
        std::string poseMap;
        PresenceWire told{};
        const int64_t began=clock();
        int64_t presenceSent{}, poseSent{}, drawnSent{};
        bool wasOnline=false;
        while (!shared->quit)
        {
            client.poll(clock(),10,[&](const topics::UpdateHeader& header,const std::vector<BYTE>& packet) {
                PresenceWire presence;
                PoseWire pose;
                if (header.topic==presenceTopic && header.stream==presenceStream && client.open(packet,presence))
                    hearPresence(*shared,presence,header.sequence,clock());
                else if (header.topic==poseTopic && header.stream==poseStream && client.open(packet,pose))
                    hearPose(*shared,pose,header.topic,header.sequence,clock());
            });
            shared->state=client.state();
            shared->tcp=client.tcp();
            const int64_t now=clock();
            Local local;
            int64_t drawn;
            {
                std::lock_guard<std::mutex> lock(shared->mutex);
                local=shared->local;
                drawn=shared->drawn;
                auto& peers=shared->peers;
                peers.erase(std::remove_if(peers.begin(),peers.end(),
                    [&](const Peer& p) { return now-p.heard>=forgetAfter; }),peers.end());
            }
            if (local.map!=poseMap)
            {
                poseMap=local.map;
                poseTopic=client.keys.topic("pose "+poseMap);
            }
            std::vector<uint64_t> wanted{presenceTopic};
            if (!poseMap.empty()) wanted.push_back(poseTopic);
            client.subscribe(std::move(wanted));

            const bool online=client.state()==topics::Client::State::Online;
            if (online && !wasOnline) presenceSent=poseSent=drawnSent=0;
            wasOnline=online;
            if (!online) continue;

            PresenceWire say{};
            say.client=client.client();
            say.epoch=local.epoch;
            say.run=local.run;
            say.arrived=local.arrived;
            say.doing=BYTE(drawn && now-drawn>=stalled && local.doing!=Doing::Finished ? Doing::Loading : local.doing);
            memcpy(say.name,name.data(),sizeof(say.name));
            strncpy_s(say.map,local.map.c_str(),_TRUNCATE);
            if (!presenceSent || memcmp(&say,&told,sizeof(say)) || now-presenceSent>=repeat)
            {
                told=say;
                say.sent=DWORD(now-began);
                say.time=local.time;
                client.publish(presenceStream,presenceTopic,say);
                presenceSent=now;
            }
            // While the game is stalled, repeat the last pose now and then.
            if (!local.map.empty() && ((drawn!=drawnSent && now-poseSent>=poseEvery) || now-poseSent>=repeat))
            {
                const int64_t seen=drawn!=drawnSent && drawn>began ? drawn : now;
                const PoseWire pose{client.client(),DWORD(seen-began),local.epoch,local.pose.place,local.pose.yaw,local.pose.body,{}};
                client.publish(poseStream,poseTopic,pose);
                poseSent=now;
                drawnSent=drawn;
            }
        }
        PresenceWire bye=told;
        bye.doing=BYTE(Doing::Left);
        for (int i=0;i<3;++i) client.publish(presenceStream,presenceTopic,bye);
        client.leave();
    }
};
}
