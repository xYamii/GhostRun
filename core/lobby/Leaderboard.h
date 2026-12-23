#pragma once
#include "Control.h"
#include "core/racing/Results.h"

namespace ghost::lan
{
// Combine the local observation with fresh runner snapshots for the same race.
template<class Board,class Control,class Session>
void updateBoard(Board& standings,typename Board::SplitLog& splits,ResultsFeed<Board>& feed,
                 DWORD now,const Control& control,const Session& net,BYTE participants,
                 typename Board::Progress local,bool participating,bool resetSplitsOnFailure=false)
{
    using Progress=typename Board::Progress;
    for (int i=0;i<capacity;++i)
    {
        if (!(participants & (1<<i))) continue;
        const auto& track=net.tracks[i];
        const bool missing=i==net.slot ? !participating :
            !track.active(now) || !track.current.control.ready ||
            track.current.control.setup!=control.setup || track.current.control.epoch!=control.epoch;
        const auto progress=i==net.slot ? local : missing ? Progress{} : track.current.progress;
        if (!missing) splits.record(control.epoch,i,progress,resetSplitsOnFailure ? progress.failures : 0);
        standings.add(i,progress,missing);
    }
    feed.update(now,standings,control.epoch);
    standings.compare(splits,control.epoch);
}
}
