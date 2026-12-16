#pragma once
#include "Lan.h"
#include <cstdio>

namespace ghost::lan
{
// The host advertises time relative to GO, never a wall-clock deadline.
// Receivers advance it with their local monotonic tick between updates.
class Lobby
{
    DWORD epoch{}, start{};
    BYTE runners{};
    bool ready{},running{};
    char line[48]{};

    void reset(DWORD id)
    {
        epoch=id ? id : 1;
        start=0;
        runners=0;
        ready=running=false;
    }
public:
    LONG elapsedAt(DWORD now) const { return LONG(now-start); }
    BYTE participants() const { return runners; }
    bool inRace() const { return running; }
    bool active() const { return runners!=0; }
    const char* label() const { return line; }
    Control update(DWORD now, int slot, const Track (&tracks)[capacity],
                   bool toggleReady, bool startKey, bool resetKey, bool eligible=true)
    {
        const auto& host=tracks[0];
        if (slot==0)
        {
            if (!epoch) reset(now);
            if (resetKey) reset(epoch+1);
        }
        else
        {
            if ((!host.active(now) && !running) || !host.current.control.epoch)
            {
                *this=Lobby{};
                strcpy_s(line,"WAITING FOR HOST");
                return {};
            }
            const auto& clock=host.current.control;
            if (clock.epoch!=epoch) reset(clock.epoch);
            if (clock.runners)
            {
                // Keep the least delayed observation so jitter cannot rewind the timer.
                const DWORD candidate=host.arrived-DWORD(clock.elapsed);
                if (!runners || LONG(candidate-start)<0) start=candidate;
            }
            runners=clock.runners;
        }
        const LONG elapsed=LONG(now-start);
        if (!eligible && (!runners || elapsed<0)) ready=false;
        if (eligible && toggleReady && (!runners || elapsed<0)) ready=!ready;
        int connected=1, confirmed=ready ? 1 : 0;
        BYTE present=BYTE(1<<slot);
        for (int i=0;i<capacity;++i)
        {
            if (i==slot || !tracks[i].active(now)) continue;
            present|=BYTE(1<<i);
            ++connected;
            auto& peer=tracks[i].current.control;
            if (peer.ready && peer.epoch==epoch) ++confirmed;
        }
        const bool all=connected>=2 && confirmed==connected;
        if (!slot && runners && elapsed<0 && (present!=runners || !all))
        {
            reset(epoch+1);
            confirmed=0;
        }
        else if (!slot && !runners && startKey && !resetKey && all)
        {
            runners=present;
            start=now+3000;
        }
        const LONG ms=runners ? LONG(now-start) : 0;
        running=runners && ms>=0;
        if (!runners)
            sprintf_s(line,"F9 %s    %d/%d READY%s",ready ? "UNREADY" : "READY",confirmed,connected,
                !slot && confirmed==connected && connected>1 ? "  F10 START" : "");
        else if (ms<0)
            sprintf_s(line,"START IN %ld  F9 CANCEL",(-ms+999)/1000);
        else
        {
            const bool spectator=(runners & (1<<slot))==0;
            sprintf_s(line,"%s  %02ld:%02ld.%03ld%s",spectator ? "WATCH" : ms<1000 ? "GO" : "RACE",
                ms/60000,ms/1000%60,ms%1000,slot ? "" : "  CTRL+F10 RESET");
        }
        return {epoch,slot ? 0 : ms,BYTE(ready),BYTE(slot ? 0 : runners),0};
    }
};
}
