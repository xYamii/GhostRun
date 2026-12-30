#pragma once
#include "Control.h"
#include "Start.h"
#include "core/racing/Time.h"
#include <cstdio>
#include <cstring>

namespace ghost::lan
{
// The host advertises time relative to GO, never a wall-clock deadline.
// Receivers advance it with their local monotonic tick between updates.
template<class Rules>
class RaceLobby
{
    using Track=typename Rules::Track;
    using Control=typename Rules::Control;
    using Segment=typename Rules::Segment;
    using Offer=typename Rules::Offer;
    static constexpr DWORD readyTimeout=500;
    DWORD epoch{}, start{};
    DWORD revision{};
    SetupId published{};
    BYTE runners{}, lastPresent{};
    bool ready{},running{},canStart{};
    char line[48]{};

    void reset(DWORD id)
    {
        epoch=id ? id : 1;
        start=0;
        runners=0;
        ready=running=false;
    }
public:
    LONG elapsedAt(DWORD now) const
    {
        const LONG ms=LONG(now-start);
        // A guest can predict the countdown, but only the host commits GO.
        return runners && !running && ms>=0 ? -1 : ms;
    }
    // Values 3..1 are whole seconds remaining. Zero marks a confirmed GO.
    int countdown(DWORD now,int slot) const
    {
        if (!ready || unsigned(slot)>=capacity || !(runners & (1<<slot))) return -1;
        const LONG ms=elapsedAt(now);
        if (!running) return ms<-2000 ? 3 : ms<-1000 ? 2 : 1;
        return ms>=0 && ms<1000 ? 0 : -1;
    }
    BYTE participants() const { return runners; }
    DWORD round() const { return epoch; }
    DWORD selection() const { return revision; }
    bool inRace() const { return running; }
    bool isReady() const { return ready; }
    // The host could start the countdown now.
    bool startable() const { return canStart; }
    bool active() const { return runners!=0; }
    void withdraw(int slot)
    {
        ready=false;
        if (!slot && active() && !running) reset(epoch+1);
    }
    // Only the adapter that verified the save can restore a runner after
    // a local load. Never grant a seat in a new round or to a spectator.
    bool resumeRunner(DWORD id,int slot)
    {
        if (!running || epoch!=id || unsigned(slot)>=capacity || !(runners & (1<<slot))) return false;
        ready=true;
        return true;
    }
    const char* label() const { return line; }
    // A nonzero roster fixes the host's runners for a series of starts.
    // Other connected players are watchers: they never vote, block or
    // cancel a start, and never receive a starting place.
    Control update(DWORD now, int slot, const Track (&tracks)[capacity],
                   bool toggleReady, bool startKey, bool resetKey, bool eligible=true,
                   Segment selected={},Presence presence=Presence::World,bool republish=false,Offer files={},
                   bool preparing=false,BYTE roster=0)
    {
        const auto& host=tracks[0];
        const auto setup=Rules::setupId(selected);
        const auto& clock=host.current.control;
        const bool organizer=!slot && presence==Presence::Organizer;
        const bool returning=!slot && resetKey && active();
        if (presence==Presence::Loading || files.request) eligible=false;
        if (slot==0)
        {
            if (!revision || published!=setup || republish)
            {
                if (revision) resetKey=true;
                published=setup;
                if (!++revision) ++revision;
            }
            if (!epoch) reset(now);
            if (resetKey) reset(epoch+1);
        }
        else
        {
            if ((!host.active(now) && !running) || !clock.epoch)
            {
                *this=RaceLobby{};
                strcpy_s(line,"WAITING FOR HOST");
                return {};
            }
            if (clock.epoch!=epoch || clock.revision!=revision)
            {
                reset(clock.epoch);
                revision=clock.revision;
            }
            if (clock.setup!=setup || !(clock.segment==selected) || !files.same(clock.files)) eligible=false;
            if (clock.runners)
            {
                // Keep the least delayed observation so jitter cannot rewind the timer.
                const DWORD candidate=host.arrived-DWORD(clock.elapsed);
                if (!runners || LONG(candidate-start)<0) start=candidate;
                if (!running && clock.elapsed>=0 && (!runners || LONG(now-start)>startGraceMs))
                    ready=false;
                if (!(clock.runners & (1<<slot))) ready=false;
            }
            runners=clock.runners;
        }
        const LONG elapsed=LONG(now-start);
        if (organizer || (!running && !eligible)) ready=false;
        if (!organizer && eligible && toggleReady && !running && (!runners || (ready && elapsed<0)) &&
            (slot || !resetKey))
            ready=!ready;
        // The organizer occupies slot zero but has no vote or starting place.
        int connected=organizer ? 0 : 1, confirmed=ready ? 1 : 0;
        BYTE present=organizer ? 0 : BYTE(1<<slot);
        int mismatch=-1;
        bool acknowledged=true,allLoaded=organizer ? eligible : presence==Presence::World;
        for (int i=0;i<capacity;++i)
        {
            if (i==slot || !tracks[i].active(now)) continue;
            if (!i && tracks[i].current.presence==Presence::Organizer) continue;
            if (!slot && roster && !(roster & (1<<i))) continue;
            present|=BYTE(1<<i);
            ++connected;
            auto& peer=tracks[i].current.control;
            if (tracks[i].current.presence!=Presence::World) allLoaded=false;
            if (peer.epoch!=epoch || peer.revision!=revision) continue;
            if (!peer.files.same(files) || peer.files.request) continue;
            if (peer.setup!=setup) { mismatch=i; continue; }
            if (peer.ready && now-tracks[i].arrived<readyTimeout) ++confirmed;
            if (!peer.countdownAck) acknowledged=false;
        }
        const bool lostPeer=(lastPresent & ~present & ~1 & (slot || !roster ? 0xFF : roster))!=0;
        lastPresent=present;
        // A lone runner can start with F10. Never turn a disconnect, a
        // title-screen vote or an empty organizer room into a solo start.
        const bool solo=!slot && present==1 && !lostPeer && eligible && allLoaded;
        if (solo && !runners && startKey && !resetKey)
        {
            ready=true;
            confirmed=1;
        }
        const bool all=connected>0 && confirmed==connected && allLoaded;
        // Check the final transition too, even if a slow frame crossed GO.
        const bool missedAck=elapsed>=-500 && !acknowledged;
        const bool cancel=runners ? present!=runners || !all || missedAck || elapsed>startGraceMs :
            !preparing && lostPeer && (ready || organizer);
        if (!slot && !running && cancel)
        {
            reset(epoch+1);
            confirmed=0;
        }
        else if (!slot && !runners && startKey && !resetKey && all)
        {
            runners=present;
            start=now+3000;
        }
        canStart=!slot && !runners && (solo || (all && confirmed==connected));
        const LONG ms=runners ? LONG(now-start) : 0;
        running=runners && ms>=0 && (!slot || clock.elapsed>=0);
        if (!runners && mismatch>=0 && !slot)
            sprintf_s(line,"P%d setup mismatch. Check build and pack.",mismatch+1);
        else if (!runners && organizer && !connected)
            strcpy_s(line,"WAITING FOR RUNNERS");
        else if (!runners && solo && !ready)
            strcpy_s(line,"SOLO   F10 START");
        else if (!runners)
            sprintf_s(line,"%d/%d READY%s",confirmed,connected,
                canStart ? "  F10 START" : organizer ? "" : ready ? "  F9 UNREADY" : "  F9 READY");
        else if (!running && ms>=0)
            strcpy_s(line,"WAITING FOR GO");
        else if (ms<0)
            sprintf_s(line,"START IN %ld%s",(-ms+999)/1000,organizer ? "" : "  F9 CANCEL");
        else
        {
            const bool spectator=!ready || (runners & (1<<slot))==0;
            char time[16]{};
            formatTime(DWORD(ms),time);
            sprintf_s(line,"%s  %s",spectator ? "WATCH" : ms<1000 ? "GO" : "RACE",time);
        }
        const Phase phase=slot ? Phase::Lobby : running ? Phase::Racing :
            runners ? Phase::Countdown : returning ? Phase::Returning :
            presence==Presence::Loading ? Phase::Loading : Phase::Lobby;
        return {epoch,slot ? 0 : ms,BYTE(ready),BYTE(slot ? 0 : runners),
            BYTE(slot && runners && !running && ready),0,slot ? Segment{} : selected,setup,revision,phase,files};
    }
};
}
