#pragma once
#include "core/network/Lobbies.h"
#include "Fair.h"
#include "Run.h"
#include "Results.h"
#include "Segments.h"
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
    Foul foul=Foul::None;
    bool racing{};                  // in the run everyone started together
    int64_t race{};                 // the last race we took part in, and how it went
    Racing state=Racing::None;
    DWORD raceTime{};               // once finished
    Foul raceFoul=Foul::None;       // once out
};

#pragma pack(push,1)
struct PresenceWire
{
    uint64_t client;
    DWORD sent, epoch, run, time, arrived;
    BYTE doing, ready, foul, ownRun;
    char name[16], map[24];
    int64_t race;
    DWORD raceTime;
    BYTE state, raceFoul, zero[2];
};
struct PoseWire
{
    uint64_t client;
    DWORD sent, epoch;
    Position place;
    float yaw;
    BYTE body, zero[3];
};
// The room's segment. The newest revision counts, and every member repeats it, so
// it outlives the one who chose it.
struct SetupWire
{
    uint64_t client, owner, hash;
    DWORD revision;
    BYTE zero[4];
    char route[32], save[16], map[24], finish[24];
};
#pragma pack(pop)
static_assert(sizeof(PresenceWire)==88 && sizeof(PoseWire)==36 && sizeof(SetupWire)==128);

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

// A public lobby. Without a password anyone who can reach the relay may join.
struct Advert { std::string name, password; };
constexpr BYTE listedGame=2;        // Half-Life, WON. 1 was for builds that start races differently

struct Runner
{
    std::string name, map;
    Doing doing=Doing::Idle;
    bool ready{};
    Foul foul=Foul::None;
    bool ownRun{};                  // not the run started together
    bool lost{};                    // nothing heard for a while
    bool awaited{}, loaded{};       // in a race that is about to start
    DWORD time{};
    std::map<std::string,DWORD> arrivals;   // first time on each map of this run
    bool visible{};
    Pose pose{};
};

class Room
{
public:
    static constexpr int64_t poseEvery=50, repeat=1000, stalled=750, lostAfter=5000, forgetAfter=60000;
    enum Stream : BYTE { presenceStream, poseStream, raceStream, setupStream };
    static constexpr int64_t announceEvery=250, startLate=10000,
        setupEvery=3000, advertEvery=5000;

    // Someone creating a room gives the segment. Others learn it from the room.
    Room(const topics::Code& code,const RunnerName& name,topics::Transport transport,
         const Segment* first=nullptr,const Advert& advert={})
        : shared(std::make_shared<Shared>())
    {
        if (first) { shared->setup=*first; shared->revision=1; shared->mine=true; }
        shared->race.setSegment(shared->setup.id());
        // The thread owns what it uses. Leaving never waits for it, because a
        // name lookup can block for seconds.
        std::thread(work,shared,code,name,transport,advert).detach();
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
            if (shared->race.racer(peer.client) && shared->raceId==shared->race.race())
            {
                const bool here=peer.race==shared->raceId;
                r.loaded=here && peer.state==Racing::Loaded;
                r.awaited=!r.loaded && shared->race.waiting() && !(here && peer.state==Racing::Out);
            }
            if (r.doing==Doing::Running) r.time+=DWORD((std::min)(now-peer.heard,repeat));  // told once a second
            uint32_t epoch{};
            // Poses of an older epoch, or of a map they left, are not where they are.
            r.visible=!r.lost && !r.map.empty() && r.map==shared->local.map && peer.track.at(now,r.pose,epoch) &&
                epoch>=peer.epoch;
            out.push_back(std::move(r));
        }
        return out;
    }
    Segment segment() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->setup; }
    // The one who chose the segment may change it. Anyone may once they are gone.
    bool mayChoose() const { std::lock_guard<std::mutex> lock(shared->mutex); return mayChoose(*shared); }
    bool choose(const Segment& s)
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        if (!mayChoose(*shared) || !shared->race.setSegment(s.id())) return false;
        shared->setup=s;
        shared->mine=true;
        ++shared->revision;
        return true;
    }
    // False when the relay's clock is not known, so no countdown can start yet.
    bool ready(bool on)
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        shared->race.setReady(on,clock()+shared->ahead);
        settle(*shared);
        return shared->clockKnown;
    }
    // Also true from the moment everyone is ready until the countdown ends.
    bool ready() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->race.ready() || shared->race.busy(); }
    bool starting() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->race.busy(); }
    void startNow() { std::lock_guard<std::mutex> lock(shared->mutex); shared->race.force(); }
    // Milliseconds until the real start, or -1 without a countdown.
    int64_t countdown() const
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        const auto at=shared->race.startsAt();
        return at ? (std::max)(int64_t(0),*at-shared->ahead-clock()) : -1;
    }
    // The race that is starting or has started. 0 without one, or when it was called off.
    int64_t race() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->raceId; }
    // True once, when it is time to load the start. A game that was paused or
    // loading does so late. After too long the others are told that we are out.
    bool takeLoad()
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        const bool due=shared->due!=0;
        shared->due=0;
        return due;
    }
    // Milliseconds since the countdown of race() ended, or -1 before.
    int64_t sinceGo() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->goAt ? clock()-shared->goAt : -1; }
    Results results() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->results; }
    // What the others did in the race, each told once.
    std::vector<std::string> raceNews() { std::lock_guard<std::mutex> lock(shared->mutex); return shared->results.take(); }
    std::string news()
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        return shared->race.news();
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
        int64_t race{};
        Racing state=Racing::None;
        DWORD raceTime{};
        Foul raceFoul=Foul::None;
    };
    struct Shared
    {
        std::mutex mutex;
        Local local;
        int64_t drawn{};
        RaceStart race;
        Segment setup;              // the full game until we hear otherwise
        DWORD revision{};
        uint64_t owner{};           // who chose it, unless it was us
        bool mine{};
        bool clockKnown{};
        int64_t ahead{};            // relay clock minus ours
        int64_t raceId{}, due{}, goAt{}, missed{};      // when to load and when it began, on our clock
        Results results;
        std::vector<Peer> peers;    // in the order they appeared
        std::atomic<topics::Client::State> state{topics::Client::State::Connecting};
        std::atomic<bool> quit{}, tcp{};
    };
    std::shared_ptr<Shared> shared;

    // A start that was called off leaves no race behind.
    static void settle(Shared& s) { if (s.raceId && !s.goAt && s.race.race()!=s.raceId) s.raceId=s.due=0; }
    static void hearResult(Shared& s,const Peer& p)
    {
        s.results.hear(p.client,p.shown.name,p.race,p.state,p.raceTime,p.raceFoul);
        if (p.race!=s.results.race) s.results.gone(p.client);      // already in another race
    }
    static bool mayChoose(const Shared& s)
    {
        return s.mine || !s.revision || std::none_of(s.peers.begin(),s.peers.end(),
            [&](const Peer& p) { return p.client==s.owner && clock()-p.heard<lostAfter; });
    }
    static void hearSetup(Shared& shared,const SetupWire& w,uint64_t self)
    {
        Segment s;
        const auto text=[](const auto& field,std::string& out) {
            const size_t length=strnlen(field,sizeof(field));
            out.assign(field,length);
            return length<sizeof(field) && (!length || plainName(out,sizeof(field)-1));
        };
        if (!text(w.route,s.route) || !text(w.save,s.save) || !text(w.map,s.map) || !text(w.finish,s.finish) ||
            s.route.empty()!=s.save.empty() || !w.revision || !w.owner) return;
        s.hash=w.hash;
        std::lock_guard<std::mutex> lock(shared.mutex);
        const uint64_t ours=shared.mine ? self : shared.owner;
        // Two choices at once: everyone keeps the one from the lower ID.
        if (w.revision<shared.revision || (w.revision==shared.revision && w.owner>=ours)) return;
        if (!shared.race.setSegment(s.id())) return;        // counting down; it is repeated
        shared.setup=std::move(s);
        shared.revision=w.revision;
        shared.owner=w.owner;
        shared.mine=w.owner==self;
    }
    static bool cleanMap(const char (&map)[24])
    {
        const size_t length=strnlen(map,sizeof(map));
        for (size_t i=0;i<length;++i) if (!isalnum(BYTE(map[i])) && !strchr("_-",map[i])) return false;
        return length<sizeof(map);
    }
    static void hearPresence(Shared& shared,const PresenceWire& w,DWORD sequence,int64_t now)
    {
        RunnerName name{};
        if (!cleanMap(w.map) || w.doing>BYTE(Doing::Left) || w.foul>=BYTE(Foul::Count) || w.state>=BYTE(Racing::Count) ||
            w.raceFoul>=BYTE(Foul::Count) || w.name[15] || !cleanName(w.name,strlen(w.name),name)) return;
        std::lock_guard<std::mutex> lock(shared.mutex);
        auto& peers=shared.peers;
        auto p=std::find_if(peers.begin(),peers.end(),[&](const Peer& x) { return x.client==w.client; });
        if (w.doing==BYTE(Doing::Left)) { if (p!=peers.end()) { shared.results.gone(p->client); peers.erase(p); } return; }
        if (p==peers.end())
        {
            // A runner whose game crashed comes back as a new member.
            const auto old=std::find_if(peers.begin(),peers.end(),[&](const Peer& x) {
                return x.shown.name==name.data() && now-x.heard>=lostAfter; });
            if (old!=peers.end()) { shared.results.gone(old->client); peers.erase(old); }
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
        p->shown.ready=w.ready!=0;
        p->shown.foul=Foul(w.foul);
        p->shown.ownRun=w.ownRun!=0;
        if (w.run && w.map[0] && p->shown.arrivals.size()<256) p->shown.arrivals.emplace(w.map,w.arrived);
        p->race=w.race;
        p->state=Racing(w.state);
        p->raceTime=p->state==Racing::Finished ? w.raceTime : w.time;
        p->raceFoul=Foul(w.raceFoul);
        hearResult(shared,*p);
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

    static void hearGo(Shared& shared,const GoWire& w,DWORD sequence,int64_t now,uint64_t self)
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        if (!shared.clockKnown || !shared.race.hear(w,now+shared.ahead,self)) return;
        settle(shared);
        // Ignore an older "ready" that is still on its way.
        for (auto& p:shared.peers)
            if (p.client==w.client && sequence>p.presenceSequence) { p.presenceSequence=sequence; p.shown.ready=false; }
    }

    static void work(std::shared_ptr<Shared> shared,topics::Code code,RunnerName name,topics::Transport transport,Advert advert)
    {
        topics::Client client(code,transport);
        topics::Listing listing{};
        bool listed=false;
        if (!advert.name.empty())
        {
            listing.header.room=client.keys.room;
            strncpy_s(listing.header.name,advert.name.c_str(),_TRUNCATE);
            listing.header.game=listedGame;
            listing.header.locked=!advert.password.empty();
            listed=topics::protect(listing,code.secret,advert.password,true);
            SecureZeroMemory(advert.password.data(),advert.password.size());
        }
        SecureZeroMemory(&code.secret,sizeof(code.secret));
        const uint64_t setupTopic=client.keys.topic("setup");
        int64_t setupSent{}, advertSent{};
        SetupWire setupTold{};
        const uint64_t presenceTopic=client.keys.topic("presence");
        const uint64_t raceTopic=client.keys.topic("race");
        uint64_t poseTopic{};
        int64_t goSent{};
        GoWire goTold{};
        std::string poseMap;
        PresenceWire told{};
        const int64_t began=clock();
        int64_t presenceSent{}, poseSent{}, drawnSent{};
        bool wasOnline=false;
        while (!shared->quit)
        {
            client.poll(clock,10,[&](const topics::UpdateHeader& header,const std::vector<BYTE>& packet) {
                PresenceWire presence;
                PoseWire pose;
                GoWire go;
                SetupWire setup;
                if (header.topic==presenceTopic && header.stream==presenceStream && client.open(packet,presence))
                    hearPresence(*shared,presence,header.sequence,clock());
                else if (header.topic==poseTopic && header.stream==poseStream && client.open(packet,pose))
                    hearPose(*shared,pose,header.topic,header.sequence,clock());
                else if (header.topic==raceTopic && header.stream==raceStream && client.open(packet,go))
                    hearGo(*shared,go,header.sequence,clock(),client.client());
                else if (header.topic==setupTopic && header.stream==setupStream && client.open(packet,setup))
                    hearSetup(*shared,setup,client.client());
            });
            shared->state=client.state();
            shared->tcp=client.tcp();
            const int64_t now=clock();
            Local local;
            int64_t drawn;
            GoWire go;
            SetupWire setup{};
            std::string title;
            bool announcing=false, ready;
            int64_t relayNow{};
            const bool online=client.state()==topics::Client::State::Online;
            {
                std::lock_guard<std::mutex> lock(shared->mutex);
                local=shared->local;
                drawn=shared->drawn;
                auto& peers=shared->peers;
                for (const auto& p:peers) if (now-p.heard>=forgetAfter) shared->results.gone(p.client);
                peers.erase(std::remove_if(peers.begin(),peers.end(),
                    [&](const Peer& p) { return now-p.heard>=forgetAfter; }),peers.end());
                shared->clockKnown=client.relayTime(now,relayNow);
                shared->ahead=relayNow-now;
                // A start that has begun goes on even if the connection drops.
                if (shared->clockKnown && (online || shared->race.busy()))
                {
                    std::vector<RaceStart::Other> others;
                    for (const auto& p:peers) if (now-p.heard<lostAfter) others.push_back({p.client,p.shown.ready,p.race,p.state});
                    const int64_t id=shared->race.race();
                    const Racing mine=id && local.race==id ? local.state : id && shared->missed==id ? Racing::Out : Racing::None;
                    switch (shared->race.tick(relayNow,client.client(),others,mine))
                    {
                        case RaceStart::Signal::Load:
                            shared->raceId=shared->race.race();
                            shared->due=now;
                            shared->goAt=0;
                            break;
                        case RaceStart::Signal::Go:
                            shared->goAt=now;
                            shared->results.begin(id,shared->setup.title());
                            for (const auto& p:peers) hearResult(*shared,p);
                            break;
                        default: break;
                    }
                    announcing=shared->race.announce(relayNow,client.client(),go);
                }
                if (shared->due && now-shared->due>=startLate) { shared->due=0; shared->missed=shared->raceId; }
                if (shared->missed && shared->missed==shared->raceId)
                {
                    local.race=shared->missed;
                    local.state=Racing::Out;
                    local.raceFoul=Foul::None;
                }
                shared->results.hear(Results::self,name.data(),local.race,local.state,
                    local.state==Racing::Finished ? local.raceTime : local.time,local.raceFoul);
                ready=shared->race.ready();
                setup.client=client.client();
                setup.owner=shared->mine ? client.client() : shared->owner;
                setup.hash=shared->setup.hash;
                setup.revision=shared->revision;
                strncpy_s(setup.route,shared->setup.route.c_str(),_TRUNCATE);
                strncpy_s(setup.save,shared->setup.save.c_str(),_TRUNCATE);
                strncpy_s(setup.map,shared->setup.map.c_str(),_TRUNCATE);
                strncpy_s(setup.finish,shared->setup.finish.c_str(),_TRUNCATE);
                title=shared->setup.shortTitle(31);
            }
            if (local.map!=poseMap)
            {
                poseMap=local.map;
                poseTopic=client.keys.topic("pose "+poseMap);
            }
            std::vector<uint64_t> wanted{presenceTopic,raceTopic,setupTopic};
            if (!poseMap.empty()) wanted.push_back(poseTopic);
            client.subscribe(std::move(wanted));

            if (online && !wasOnline) presenceSent=poseSent=drawnSent=goSent=setupSent=advertSent=0;
            wasOnline=online;
            if (!online) continue;

            PresenceWire say{};
            say.client=client.client();
            say.epoch=local.epoch;
            say.run=local.run;
            say.ready=ready;
            say.foul=BYTE(local.foul);
            say.ownRun=!local.racing;
            say.arrived=local.arrived;
            say.doing=BYTE(drawn && now-drawn>=stalled && local.doing!=Doing::Finished ? Doing::Loading : local.doing);
            say.race=local.race;
            say.state=BYTE(local.state);
            say.raceTime=local.raceTime;
            say.raceFoul=BYTE(local.raceFoul);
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
            if (announcing && (!goSent || memcmp(&go,&goTold,sizeof(go)) || now-goSent>=announceEvery))
            {
                client.publish(raceStream,raceTopic,go);
                goTold=go;
                goSent=now;
            }
            const bool newSetup=memcmp(&setup,&setupTold,sizeof(setup))!=0;
            if (setup.revision && (!setupSent || newSetup || now-setupSent>=setupEvery))
            {
                client.publish(setupStream,setupTopic,setup);
                setupTold=setup;
                setupSent=now;
            }
            if (listed && (!advertSent || newSetup || now-advertSent>=advertEvery))
            {
                memset(listing.segment,0,sizeof(listing.segment));
                strncpy_s(listing.segment,title.c_str(),_TRUNCATE);
                // Cutting a long title can leave a space at its end.
                for (size_t n=strlen(listing.segment);n && listing.segment[n-1]==' ';) listing.segment[--n]=0;
                client.tellRelay(topics::listKind,listing);
                advertSent=now;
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
        bye.ready=0;
        for (int i=0;i<3;++i) client.publish(presenceStream,presenceTopic,bye);
        client.leave();
    }
};
}
