#pragma once
#include "Control.h"
#include "core/racing/Results.h"

namespace ghost::lan
{
// Combine the local observation with fresh runner snapshots for the same race.
template<class Board,class Control,class Session>
void updateBoard(Board& standings,typename Board::SplitLog& splits,ResultsFeed<Board>& feed,
                 DWORD now,const Control& control,const Session& net,BYTE participants,
                 typename Board::Progress local,bool participating,bool resetSplitsOnFailure=false,
                 DWORD disconnectTimeout=0)
{
    using Progress=typename Board::Progress;
    BYTE pending=0;
    for (int i=0;i<capacity;++i)
    {
        if (!(participants & (1<<i))) continue;
        const auto& track=net.tracks[i];
        const auto& peer=track.current.control;
        const bool sameRace=peer.ready && peer.setup==control.setup && peer.epoch==control.epoch &&
            peer.revision==control.revision;
        const bool missing=i==net.slot ? !participating : !track.active(now) || !sameRace;
        // A stale pose can disappear immediately. Keep its runner in the
        // race longer, unless they explicitly withdrew or changed rounds.
        if (i!=net.slot && missing && sameRace && track.stamp && now-track.arrived<disconnectTimeout)
            pending|=BYTE(1<<i);
        const auto progress=i==net.slot ? local : missing ? Progress{} : track.current.progress;
        if (!missing) splits.record(control.epoch,i,progress,resetSplitsOnFailure ? progress.failures : 0);
        standings.add(i,progress,missing);
    }
    feed.update(now,standings,control.epoch,pending);
    standings.compare(splits,control.epoch);
}
}
