#pragma once
#include "Telemetry.h"
#include "Pack.h"
#include "games/gta-common/Replay.h"
#include "core/lobby/Leaderboard.h"
#include "core/lobby/Lobby.h"
#include "core/network/Rooms.h"
#include "core/network/Session.h"

namespace ghost::iii
{
struct Route
{
    unsigned count=1;
    bool autoFinish=true;
    bool allowsManual() const { return true; }
    bool showSplits() const { return false; }
};
using Board=Standings<Route,1>;

struct Protocol
{
    static constexpr BYTE version=130;
    using Segment=DWORD; // Size of the installed script globals
    using Transfer=saves::BlockTransfer<Format::Block,Format::validSave>;
    using Publication=iii::Publication;
    using Offer=Publication::Offer;
    using Control=lan::RaceControl<Segment,Offer>;
    struct Data
    {
        Control control;
        Board::Progress progress;
        RunnerName name;
        lan::Pose actor;
        lan::Presence presence;
        BYTE holding;
        WORD reserved;
    };
    struct State : Data { BYTE padding[lan::payloadBytes-sizeof(Data)]; };
    struct Track : lan::PeerHistory<State>
    {
        Sample pose(DWORD now) const
        {
            auto s=lan::decode(previous.actor);
            const auto next=lan::decode(current.actor);
            if (fraction(now)>=1 || s.model!=next.model || !bounded(s.position+next.position*-1,10))
                return next;
            VehicleMotion::blend(s,nullptr,next,{},0,fraction(now));
            return s;
        }
    };
    static bool selected(Segment s) { return s!=0; }
    static lan::SetupId setupId(Segment s) { return {s,1}; }
    static bool hasSave(Segment) { return false; }
    static SaveHash saveHash(Segment) { return {}; }
    static bool valid(const State& s)
    {
        const auto& c=s.control;
        if (!lan::validControl(c,s.presence) || c.files.length || c.request ||
            (c.segment && c.setup!=setupId(c.segment)) || s.reserved || s.holding>1 ||
            !s.progress.valid() || s.progress.active || s.progress.failures ||
            (s.progress.manual && !s.progress.completed)) return false;
        RunnerName clean{};
        const size_t n=strnlen(s.name.data(),s.name.size());
        if ((n && !cleanName(s.name.data(),n,clean)) || clean!=s.name) return false;
        for (auto b:s.padding) if (b) return false;
        if (s.presence==lan::Presence::World) return validPose(s.actor);
        const lan::Pose empty{};
        return s.presence==lan::Presence::Loading && s.holding && !c.countdownAck &&
            !memcmp(&s.actor,&empty,sizeof(empty));
    }
};

struct Live : lan::RoomFiles
{
    lan::RoomSession<Protocol> net;
    lan::RaceLobby<Protocol> lobby;
    Board board;
    Board::SplitLog splits;
    ResultsFeed<Board> results;
    Board::Progress progress{};
    DWORD round{},joiningSince{};
    RunnerName name{};
    std::shared_ptr<lan::ConfigJob> pending;
    int seat() const { return net.online() ? net.slot : 0; }
    bool connecting() const { return pending || net.joining(); }
    bool host() const { return !connecting() && !seat(); }
    void reset()
    {
        lobby={};
        board={};
        results={};
        splits={};
        progress={};
        round=0;
    }
    void leave()
    {
        pending.reset();
        net.close();
        reset();
    }
    void connect(HMODULE self,DWORD now)
    {
        wchar_t file[MAX_PATH]{};
        if (net.online() || pending || !beside(self,L"GhostRunLAN.ini",file)) return;
        reset();
        pending=lan::ConfigJob::start(file);
        joiningSince=now;
    }
    void tick(DWORD now,DWORD script,const Sample* player,bool ready,bool start,bool stop,
              bool missionPassed,bool manual)
    {
        if (pending && pending->finished())
        {
            if (!pending->ok || !net.open(pending->cfg)) say(now,"Could not open room file.");
            pending.reset();
        }
        net.poll(now);
        if (connecting())
        {
            if (now-joiningSince>15000) { leave(); say(now,"Room connection timed out."); }
            return;
        }
        const int slot=seat();
        const bool available=player && script;
        Protocol::State state{};
        state.name=name;
        state.presence=available ? lan::Presence::World : lan::Presence::Loading;
        state.holding=!available;
        if (available) state.actor=lan::encode(*player);
        const bool racing=lobby.inRace();
        state.control=lobby.update(now,slot,net.tracks,ready,start,stop && !slot,
            available,script,state.presence);
        board={};
        if (round!=lobby.round())
        {
            round=lobby.round();
            progress={};
        }
        if (lobby.inRace())
        {
            const bool runner=lobby.isReady() && (lobby.participants()&(1<<slot));
            if (runner && racing && available && !progress.completed && (missionPassed || manual))
            {
                progress.completed=1;
                progress.split=DWORD(lobby.elapsedAt(now));
                progress.manual=!missionPassed;
            }
            board.local=slot;
            for (int i=0;i<lan::capacity;++i)
                board.names[i]=i==slot ? name : net.tracks[i].current.name;
            uniqueNames(board.names);
            // Offline races also use the host seat, without opening a socket.
            struct View { int slot; const Protocol::Track* tracks; };
            lan::updateBoard(board,splits,results,now,state.control,View{slot,net.tracks},
                lobby.participants(),progress,runner);
        }
        state.progress=progress;
        net.sendState(now,state,start || stop || missionPassed || manual);
    }
};
}
