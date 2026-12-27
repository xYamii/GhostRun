#pragma once
#include "Names.h"
#include "core/WindowsApi.h"
#include <algorithm>

namespace ghost
{
template<unsigned MaxSteps>
struct RaceProgress
{
    DWORD split{};
    BYTE completed{}, active{};
    WORD failures{};
    BYTE manual{}, reserved[2]{}, dnf{};
    bool valid() const
    {
        return completed<=MaxSteps && active<=1 && split<=86400000 &&
            (completed || !split || manual) && manual<=1 && !(manual && active) &&
            !reserved[0] && !reserved[1] &&
            (!dnf || (dnf==1 && !completed && !active && !split && !manual && !failures));
    }
};

// Runners report only their latest split. Keep every split seen during one
// race epoch so the board can compare runners at the same step. A split
// missed between two updates stays unknown and shows no gap.
template<unsigned MaxSteps>
class SplitHistory
{
    using Progress=RaceProgress<MaxSteps>;
    static constexpr unsigned steps=MaxSteps;
    DWORD epoch{};
    DWORD times[8][steps]{};
    WORD attempts[8]{};
public:
    void record(DWORD id,int slot,Progress p,WORD attempt=0)
    {
        if (id!=epoch) { *this={}; epoch=id; }
        if (!id || unsigned(slot)>=8 || !p.valid()) return;
        // A retry can invalidate all splits for just this runner. The next
        // snapshot may already show progress in the new attempt.
        if (attempts[slot]!=attempt)
        {
            std::fill_n(times[slot],steps,0u);
            attempts[slot]=attempt;
        }
        if (!p.completed) return;
        auto& t=times[slot][p.completed-1];
        if (!t) t=p.split+1;
    }
    bool best(DWORD id,unsigned completed,DWORD& out) const
    {
        if (id!=epoch || !completed || completed>steps) return false;
        DWORD low=0;
        for (const auto& runner:times)
            if (runner[completed-1] && (!low || runner[completed-1]<low)) low=runner[completed-1];
        out=low-1;
        return low!=0;
    }
};

template<class Route,unsigned MaxSteps>
struct Standings
{
    using Progress=RaceProgress<MaxSteps>;
    using SplitLog=SplitHistory<MaxSteps>;
    RunnerNames names{};
    struct Row { int slot; Progress progress; bool offline; LONG gap=-1; };
    Row rows[8]{};
    unsigned count{};
    Route route{};
    int local{};
    char finish[48]{}, diagnostic[48]{};
    BYTE early{};

    void add(int slot,Progress p,bool offline)
    {
        if (count>=8 || !p.valid() || p.completed>route.count ||
            (p.manual && (p.completed!=route.count || !route.allowsManual()))) return;
        rows[count++]={slot,p,offline};
    }
    // Gap to the fastest known time at each row's latest split.
    void compare(const SplitLog& log,DWORD id)
    {
        for (unsigned i=0;i<count;++i)
        {
            auto& row=rows[i];
            DWORD best{};
            row.gap=!row.offline && log.best(id,row.progress.completed,best) &&
                row.progress.split>=best ? LONG(row.progress.split-best) : -1;
        }
    }
    void rank()
    {
        std::sort(rows,rows+count,[this](const Row& a,const Row& b) {
            if (a.progress.dnf!=b.progress.dnf) return !a.progress.dnf;
            if (a.offline!=b.offline) return !a.offline;
            if (a.progress.completed!=b.progress.completed)
                return a.progress.completed>b.progress.completed;
            if (a.progress.manual!=b.progress.manual && !route.autoFinish)
                return a.progress.manual>b.progress.manual;
            if (a.progress.split!=b.progress.split)
                return a.progress.split<b.progress.split;
            return a.slot<b.slot;
        });
        for (unsigned i=0;i<count;++i)
        {
            const auto& row=rows[i];
            if (row.slot==local && (route.autoFinish || row.progress.manual) && row.progress.completed==route.count)
            {
                const auto t=row.progress.split;
                sprintf_s(finish,"%s  %02lu:%02lu.%03lu",row.progress.manual ? "MANUAL" : "FINISH",
                    t/60000,t/1000%60,t%1000);
            }
        }
    }
};
}
