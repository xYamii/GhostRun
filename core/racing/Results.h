#pragma once
#include "core/WindowsApi.h"
#include <cstdio>
#include <cstring>
#include "Standings.h"

namespace ghost
{
inline const char* ordinal(unsigned place)
{
    static constexpr const char* names[]={"1st","2nd","3rd","4th","5th","6th","7th","8th"};
    return place>=1 && place<=8 ? names[place-1] : "-";
}
inline void formatTime(DWORD ms,char (&out)[16])
{
    sprintf_s(out,"%02lu:%02lu.%03lu",ms/60000,ms/1000%60,ms%1000);
}
inline void formatGap(DWORD ms,char (&out)[16])
{
    if (ms<60000) sprintf_s(out,"+%lu.%03lu",ms/1000,ms%1000);
    else sprintf_s(out,"+%lu:%02lu.%03lu",ms/60000,ms/1000%60,ms%1000);
}

// Finish notices and the final table, read from the live standings. One
// race is one clock epoch: a reset or a new countdown starts a new one.
template<class Board>
class ResultsFeed
{
    using Progress=typename Board::Progress;
public:
    static constexpr DWORD bannerMs=6000, toastMs=5000;
    struct Toast { char text[64]; DWORD at; };
    struct Line { int slot; unsigned place; DWORD time, gap; bool manual, dnf, local; char name[16]; };

    Toast toasts[3]{};
    // This runner's own finish.
    char bannerTime[16]{}, bannerPlace[32]{};
    DWORD bannerAt{};
    bool banner{};
    // The final table, kept after the race clock is reset.
    Line lines[8]{};
    unsigned lineCount{};
    char title[48]{};
    bool results{}, shown{};
    DWORD secondsLeft{};

    static bool finished(const Board& b,const typename Board::Row& row)
    {
        return !row.offline && !row.progress.dnf && row.progress.completed==b.route.count &&
            (b.route.autoFinish || row.progress.manual);
    }
    bool bannerVisible(DWORD now) const { return banner && now-bannerAt<bannerMs; }
    void toggle()
    {
        if (results) { shown=!shown; manualDisplay=true; secondsLeft=0; }
    }
    // Opt in from the game HUD. Start on the first visible frame so a
    // fade or a menu at the finish cannot consume the whole interval.
    void autoHide(DWORD now,DWORD duration)
    {
        if (!results || !shown || manualDisplay) return;
        if (!displayStarted) { displayedAt=now; displayStarted=true; }
        const DWORD elapsed=now-displayedAt;
        if (elapsed>=duration) shown=false;
        else secondsLeft=(duration-elapsed+999)/1000;
    }

    void begin(DWORD id)
    {
        if (epoch==id) return;
        *this=ResultsFeed{};
        epoch=id;
        fresh=true;
    }

    void update(DWORD now,Board& b,DWORD id,BYTE pending=0)
    {
        if (!b.count || !b.route.count) return;
        begin(id);
        // A runner can leave or reload after crossing the line. Keep the
        // first finish or explicit DNF for that seat, including its name.
        for (unsigned i=0;i<b.count;++i)
        {
            auto& row=b.rows[i];
            const int slot=row.slot;
            if (unsigned(slot)>=8) continue;
            if (seen&(1u<<slot))
            {
                row.progress=outcomes[slot];
                row.offline=false;
            }
            else if (!row.offline) roster[slot]=b.names[slot];
            if (roster[slot][0]) b.names[slot]=roster[slot];
        }
        b.rank();
        unsigned done=0, out=0;
        DWORD best=0;
        const auto previous=seen;
        for (unsigned i=0;i<b.count;++i)
        {
            const auto& row=b.rows[i];
            if (row.progress.dnf)
            {
                if (unsigned(row.slot)<8)
                {
                    seen|=1u<<row.slot;
                    outcomes[row.slot]=row.progress;
                }
                ++out;
                continue;
            }
            if (row.offline)
            {
                if (unsigned(row.slot)>=8 || !(pending&(1u<<row.slot))) ++out;
                continue;
            }
            if (!finished(b,row)) continue;
            if (!done || row.progress.split<best) best=row.progress.split;
            ++done;
            const int slot=row.slot;
            if (slot<0 || slot>=8) continue;
            if (slot==b.local && banner)
                sprintf_s(bannerPlace,"%s of %u%s",ordinal(done),b.count,row.progress.manual ? "   manual" : "");
            if (seen&(1u<<slot)) continue;
            seen|=1u<<slot;
            outcomes[slot]=row.progress;
            if (fresh) continue;
            char time[16]{};
            formatTime(row.progress.split,time);
            const unsigned place=done;
            if (slot==b.local)
            {
                banner=true;
                bannerAt=now;
                strcpy_s(bannerTime,time);
                sprintf_s(bannerPlace,"%s of %u%s",ordinal(place),b.count,row.progress.manual ? "   manual" : "");
            }
            else
            {
                char name[16]{};
                runnerLabel(b.names,slot,name);
                char gap[16]{};
                if (place>1) formatGap(row.progress.split-best,gap);
                push(now,name,place,place>1 ? gap : time);
            }
        }
        fresh=false;
        if (!seen || done+out!=b.count || (results && seen==previous)) return;
        // Everyone is done or out: keep the final table.
        lineCount=0;
        for (unsigned i=0;i<b.count && i<8;++i)
        {
            const auto& row=b.rows[i];
            auto& line=lines[lineCount++];
            line={};
            line.slot=row.slot;
            line.local=row.slot==b.local;
            runnerLabel(b.names,row.slot,line.name);
            line.dnf=!finished(b,row);
            line.manual=row.progress.manual!=0;
            if (!line.dnf)
            {
                line.place=i+1;
                line.time=row.progress.split;
                line.gap=row.progress.split-best;
            }
        }
        if (!b.route.showSplits()) sprintf_s(title,"%u runner%s",b.count,b.count==1 ? "" : "s");
        else sprintf_s(title,"%u split%s   %u runner%s",b.route.count,b.route.count==1 ? "" : "s",
            b.count,b.count==1 ? "" : "s");
        // A delayed finish may correct a provisional DNF. Do not reopen
        // the results if the player already dismissed them.
        if (!results) shown=true;
        results=true;
    }
private:
    DWORD epoch{},displayedAt{};
    bool displayStarted{},manualDisplay{};
    unsigned seen{};
    Progress outcomes[8]{};
    RunnerNames roster{};
    bool fresh{};
    void push(DWORD now,const char* name,unsigned place,const char* time)
    {
        for (int i=2;i>0;--i) toasts[i]=toasts[i-1];
        toasts[0].at=now;
        sprintf_s(toasts[0].text,"%s finished %s   %s",name,ordinal(place),time);
    }
};
}
