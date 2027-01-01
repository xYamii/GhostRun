#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

// Agrees on one start for everyone who is ready. There is no host. The ready
// runner with the lowest ID announces when all games load the start. They hold
// still there, and once all have loaded, the lowest ID announces the real start.
// Moments are on the relay's clock. Pure logic, times in milliseconds.
namespace ghost::hl
{
// How far a runner is in one race.
enum class Racing : uint8_t { None, Loading, Loaded, Running, Finished, Out, Count };

#pragma pack(push,1)
struct GoWire
{
    uint64_t client;
    int64_t race;                   // names the race: the moment its games load the start
    int64_t start;                  // the same, or later the end of the countdown
    uint64_t segment;
    uint8_t cancelled, count, zero[6];
    uint64_t racers[8];
};
#pragma pack(pop)
static_assert(sizeof(GoWire)==104);

class RaceStart
{
public:
    // unreadyLocked: backing out this late might not reach the others in time.
    // patience: how long a game that does not load can hold up the rest.
    static constexpr int64_t lead=2000, countdown=5000, unreadyLocked=1000, patience=30000;
    enum class Signal { None, Load, Go };
    struct Other { uint64_t client; bool ready; int64_t race; Racing state; };      // only runners who are still connected

    bool ready() const { return isReady; }
    // From the first announcement until the countdown ends.
    bool busy() const { return go.has_value(); }
    int64_t race() const { return go ? go->race : 0; }
    // All games load or have loaded, and the countdown has not begun.
    bool waiting() const { return go && !go->start; }
    bool racer(uint64_t who) const { return go && races(*go,who); }
    void setReady(bool on,int64_t now)
    {
        if (on ? isReady || go : !isReady && !go) return;
        if (!on && go)
        {
            if (final(*go) && go->start-now<unreadyLocked) { message="too late to back out"; return; }
            dropped=go->race;
            tellUntil=now+countdown;
            go.reset();
            message="start cancelled";
        }
        isReady=on;
    }
    // What the race is about. Changing it takes back "ready". Not during a start.
    bool setSegment(uint64_t id)
    {
        if (id==segment) return true;
        if (go) return false;
        segment=id;
        if (isReady) message="the run changed, get ready again";
        isReady=false;
        return true;
    }
    // Goes on with whoever is ready, or has loaded, instead of waiting for the rest.
    void force() { forced=true; }

    // Call often. Gives each signal once. mine: how far we are in race().
    Signal tick(int64_t now,uint64_t self,const std::vector<Other>& others,Racing mine=Racing::None)
    {
        const bool asked=forced;
        forced=false;
        if (waiting())
        {
            if (mine!=Racing::Loaded) return Signal::None;
            uint64_t leader=self;
            bool all=true;
            for (const auto& o:others)
            {
                if (!races(*go,o.client)) continue;
                const Racing state=o.race==go->race ? o.state : Racing::None;
                if (state==Racing::Loaded) leader=(std::min)(leader,o.client);
                else if (state!=Racing::Out) all=false;
            }
            if (!asked && (leader!=self || (!all && now-go->race<patience))) return Signal::None;
            go->start=now+countdown;
            go->leader=self;
            return Signal::None;
        }
        if (go)
        {
            if (now<go->start) return Signal::None;
            if (final(*go)) { go.reset(); return Signal::Go; }
            go->start=0;
            isReady=false;
            return Signal::Load;
        }
        if (!isReady) { if (asked) message="get ready first"; return Signal::None; }
        std::vector<uint64_t> racers{self};
        bool all=true;
        for (const auto& o:others)
            if (o.ready) racers.push_back(o.client);
            else all=false;
        if (racers.size()<2) { if (asked) message="nobody else is ready"; return Signal::None; }
        if (!asked && (!all || *std::min_element(racers.begin(),racers.end())!=self)) return Signal::None;
        if (racers.size()>8) racers.resize(8);
        go=Start{now+lead,now+lead,self,std::move(racers)};
        return Signal::None;
    }

    // True when the sender backed out and is no longer ready.
    bool hear(const GoWire& w,int64_t now,uint64_t self)
    {
        if (w.count>8 || w.cancelled>1 || w.race<=0) return false;
        if (w.cancelled)
        {
            if (race()!=w.race || !races(*go,w.client)) return false;
            heardDropped=w.race;
            go.reset();
            message="start cancelled";
            return true;
        }
        Start next{w.race,w.start,w.client,{w.racers,w.racers+w.count}};
        if (w.segment!=segment || w.start<=now || w.start>now+2*countdown || w.race==dropped || w.race==heardDropped ||
            !races(next,self) || !races(next,w.client)) return false;
        // Two can announce at once. Everyone keeps the one from the lower ID.
        const bool better=!go || waiting() || w.client<go->leader;
        if (final(next) ? go && go->race==w.race && (!final(*go) || better) : isReady && (!go || (!waiting() && !final(*go) && better)))
            go=std::move(next);
        return false;
    }

    // What to keep telling the room, if anything.
    bool announce(int64_t now,uint64_t self,GoWire& w) const
    {
        w={};
        w.client=self;
        w.segment=segment;
        if (go && go->start && go->leader==self)
        {
            w.race=go->race;
            w.start=go->start;
            w.count=uint8_t(go->racers.size());
            std::copy(go->racers.begin(),go->racers.end(),w.racers);
            return true;
        }
        w.race=dropped;
        w.cancelled=1;
        return !go && now<tellUntil;
    }
    // When the countdown that everyone sees ends.
    std::optional<int64_t> startsAt() const { return go && final(*go) ? std::optional<int64_t>(go->start) : std::nullopt; }
    std::string news() { std::string out; out.swap(message); return out; }

private:
    struct Start { int64_t race, start; uint64_t leader; std::vector<uint64_t> racers; };     // start 0: not known yet
    static bool final(const Start& s) { return s.start && s.start!=s.race; }
    static bool races(const Start& s,uint64_t who) { return std::find(s.racers.begin(),s.racers.end(),who)!=s.racers.end(); }
    std::optional<Start> go;
    bool isReady{}, forced{};
    uint64_t segment{};
    int64_t dropped{}, tellUntil{}, heardDropped{};
    std::string message;
};

// Holds one game still at the start, by pausing it, until the countdown ends.
class Gate
{
    enum class State { Off, Loading, Held, Leaving } state=State::Off;
    float last{}, moved{}, entered=-1;
    int64_t asked{}, began{};
public:
    enum class Do { Nothing, Pause, Unpause, Reload };
    static constexpr float falseStart=.5f;      // seconds of play before the pause is obeyed
    static constexpr float settle=.1f;          // the first frames come before the game is ready to be paused

    bool on() const { return state==State::Loading || state==State::Held; }
    bool held() const { return state==State::Held; }
    void load() { state=State::Loading; entered=-1; }
    void cancel() { state=state==State::Held ? State::Leaving : State::Off; asked=began=0; }
    // Once per drawn frame. started: the run has begun on its map. broke: a map or
    // save was loaded just now. placed: the player is on the map. open: the
    // countdown is over.
    Do update(bool started,bool broke,bool placed,float clock,int64_t now,bool open)
    {
        if (state==State::Off) return Do::Nothing;
        if (state==State::Loading)
        {
            if (!started) return Do::Nothing;
            if (broke || !placed || entered<0) entered=placed ? clock : -1;
            if (!placed) return Do::Nothing;
            if (open) { state=State::Off; return Do::Nothing; }     // late, so straight on
            if (clock-entered<settle) return Do::Nothing;
            state=State::Held;
            last=clock;
            moved=0;
            return Do::Pause;
        }
        const float passed=clock-last;
        last=clock;
        if (state==State::Held && !open)
        {
            if (passed>0) moved+=passed;
            if (broke || moved>falseStart) { load(); return Do::Reload; }
            return passed>0 ? Do::Pause : Do::Nothing;
        }
        if (state==State::Held) cancel();
        if (!began) began=now;
        if ((asked && passed>0) || now-began>3000) { state=State::Off; return Do::Nothing; }
        if (asked && now-asked<100) return Do::Nothing;
        asked=now;
        return Do::Unpause;
    }
};
}
