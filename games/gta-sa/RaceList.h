#pragma once
#include "Missions.h"
#include "core/lobby/Control.h"
#include <algorithm>
#include <iterator>

namespace ghost
{
// Race tournaments: the host's decision to
// advance a race list. Independent of ResultsFeed, which may finalize with
// offline runners. Every PC feeds it the same reports; only the host acts
// on decide(). Times survive the end of the list for the results.
class RaceListReferee
{
public:
    static constexpr int seats=lan::capacity;
    enum class Decision { None, Advance, Complete };
private:
    BYTE runners_{}, legs_{}, leg_{}, finished_{}, dnf_{};
    DWORD epoch_{};
    bool sealed_{}, decided_{};
    // Each runner's first accepted time per leg, + 1. Zero for none.
    DWORD times_[tournament::maxLegs][seats]{};
public:
    BYTE runners() const { return runners_; }
    BYTE legs() const { return legs_; }
    BYTE leg() const { return leg_; }
    BYTE finished() const { return finished_; }
    DWORD epoch() const { return epoch_; }
    bool sealed() const { return sealed_; }
    bool active() const { return leg_!=0; }
    int waiting() const
    {
        int n=0;
        for (int i=0;i<seats;++i) n+=(runners_ & ~(finished_|dnf_) & (1<<i))!=0;
        return n;
    }
    // Zero for none, else the accepted time in ms + 1.
    DWORD time(unsigned leg,int slot) const
    {
        return leg>=1 && leg<=legs_ && unsigned(slot)<unsigned(seats) ? times_[leg-1][slot] : 0;
    }
    // A runner's total over the legs it finished, and how many those were.
    DWORD total(int slot,unsigned& count) const
    {
        DWORD sum=0;
        count=0;
        for (unsigned l=1;l<=legs_;++l)
            if (const DWORD t=time(l,slot)) { sum+=t-1; ++count; }
        return sum;
    }

    void begin(BYTE runners,BYTE legs)
    {
        *this={};
        runners_=runners;
        legs_=BYTE((std::min)(unsigned(legs),unsigned(tournament::maxLegs)));
        leg_=legs_ && runners ? 1 : 0;
    }
    // The race clock of the current leg. A new epoch for the same leg is a
    // host Reset: that leg starts over for everyone. A runner's local retry
    // keeps the epoch, its clock and the others' finishes.
    void race(BYTE leg,DWORD epoch)
    {
        if (!active() || leg!=leg_ || !epoch || epoch==epoch_ || sealed_) return;
        epoch_=epoch;
        finished_=dnf_=0;
        std::fill(std::begin(times_[leg_-1]),std::end(times_[leg_-1]),0);
    }
    // A timed finish or explicit DNF from this leg's fixed roster.
    // Latched once per seat; duplicates and replays change nothing.
    bool accept(int slot,DWORD epoch,BYTE leg,const RaceProgress<maxProgress>& p,unsigned steps)
    {
        if (!active() || sealed_ || unsigned(slot)>=unsigned(seats) || !(runners_ & (1<<slot)) ||
            !epoch || epoch!=epoch_ || leg!=leg_ || !p.valid() || p.manual || !steps ||
            ((finished_|dnf_) & (1<<slot))) return false;
        if (p.dnf)
        {
            dnf_|=BYTE(1<<slot);
            return true;
        }
        if (p.completed<steps) return false;
        finished_|=BYTE(1<<slot);
        times_[leg_-1][slot]=p.split+1;
        return true;
    }
    // Once every runner has an outcome, seal the leg exactly once.
    Decision decide()
    {
        if (!active() || decided_ || !runners_ || waiting()) return Decision::None;
        sealed_=decided_=true;
        return leg_>=legs_ ? Decision::Complete : Decision::Advance;
    }
    // Move to the next leg after an Advance. Never wraps past the last.
    bool next()
    {
        if (!sealed_ || leg_>=legs_) return false;
        ++leg_;
        finished_=dnf_=0;
        epoch_=0;
        sealed_=decided_=false;
        return true;
    }
    // A guest follows the host's leg. It may have missed a final report.
    void follow(BYTE leg)
    {
        if (!active() || leg<=leg_ || leg>legs_) return;
        leg_=leg;
        finished_=dnf_=0;
        epoch_=0;
        sealed_=decided_=false;
    }
    // Stop keeps the times for the results but takes no further reports.
    void stop() { if (active()) sealed_=decided_=true; }
};
}
