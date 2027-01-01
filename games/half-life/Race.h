#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

// Agrees on one start for everyone who is ready. There is no host: the ready
// runner with the lowest ID announces a moment on the relay's clock, and every
// game counts down to it alone. Pure logic, times in milliseconds.
namespace ghost::hl
{
#pragma pack(push,1)
struct GoWire
{
    uint64_t client;
    int64_t start;                  // on the relay's clock
    uint64_t segment;
    uint8_t cancelled, count, zero[6];
    uint64_t racers[8];
};
#pragma pack(pop)
static_assert(sizeof(GoWire)==96);

class RaceStart
{
public:
    // unreadyLocked: backing out this late might not reach the others in time.
    static constexpr int64_t countdown=5000, unreadyLocked=1000;
    struct Other { uint64_t client; bool ready; };      // only runners who are still connected

    bool ready() const { return isReady; }
    void setReady(bool on,int64_t now)
    {
        if (on==isReady) return;
        if (!on && go)
        {
            if (go->start-now<unreadyLocked) { message="too late to back out"; return; }
            dropped=go->start;
            go.reset();
            message="countdown cancelled";
        }
        isReady=on;
    }
    // What the race is about. Changing it takes back "ready". Not during a countdown.
    bool setSegment(uint64_t id)
    {
        if (id==segment) return true;
        if (go) return false;
        segment=id;
        if (isReady) message="the segment changed, get ready again";
        isReady=false;
        return true;
    }
    // Starts with whoever is ready instead of waiting for the rest.
    void force() { forced=true; }

    // Call often. True once, when the countdown reaches zero.
    bool tick(int64_t now,uint64_t self,const std::vector<Other>& others)
    {
        const bool asked=forced;
        forced=false;
        if (go)
        {
            if (now<go->start) return false;
            go.reset();
            isReady=false;
            return true;
        }
        if (!isReady) { if (asked) message="use gr_ready first"; return false; }
        std::vector<uint64_t> racers{self};
        bool all=true;
        for (const auto& o:others)
            if (o.ready) racers.push_back(o.client);
            else all=false;
        if (racers.size()<2) { if (asked) message="nobody else is ready"; return false; }
        if (!asked && (!all || *std::min_element(racers.begin(),racers.end())!=self)) return false;
        if (racers.size()>8) racers.resize(8);
        go=Go{now+countdown,self,std::move(racers)};
        return false;
    }

    // True when the sender backed out and is no longer ready.
    bool hear(const GoWire& w,int64_t now,uint64_t self)
    {
        if (w.count>8 || w.cancelled>1) return false;
        if (w.cancelled)
        {
            if (!go || go->start!=w.start || !races(*go,w.client)) return false;
            heardDropped=w.start;
            go.reset();
            message="countdown cancelled";
            return true;
        }
        Go next{w.start,w.client,{w.racers,w.racers+w.count}};
        if (!isReady || w.segment!=segment || w.start<=now || w.start>now+2*countdown || w.start==dropped || w.start==heardDropped ||
            !races(next,self) || !races(next,w.client)) return false;
        // Two can announce at once. Everyone keeps the one from the lower ID.
        if (!go || w.client<go->leader) go=std::move(next);
        return false;
    }

    // What to keep telling the room, if anything.
    bool announce(int64_t now,uint64_t self,GoWire& w) const
    {
        w={};
        w.client=self;
        w.segment=segment;
        if (go && go->leader==self)
        {
            w.start=go->start;
            w.count=uint8_t(go->racers.size());
            std::copy(go->racers.begin(),go->racers.end(),w.racers);
            return true;
        }
        w.start=dropped;
        w.cancelled=1;
        return !go && dropped>now;
    }
    std::optional<int64_t> startsAt() const { return go ? std::optional<int64_t>(go->start) : std::nullopt; }
    std::string news() { std::string out; out.swap(message); return out; }

private:
    struct Go { int64_t start; uint64_t leader; std::vector<uint64_t> racers; };
    static bool races(const Go& g,uint64_t who) { return std::find(g.racers.begin(),g.racers.end(),who)!=g.racers.end(); }
    std::optional<Go> go;
    bool isReady{}, forced{};
    uint64_t segment{};
    int64_t dropped{}, heardDropped{};
    std::string message;
};
}
