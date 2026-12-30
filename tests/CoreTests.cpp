// Deliberately builds without the game include directories or any game files.
#include "core/racing/Race.h"
#include "core/lobby/Lobby.h"
#include "core/lobby/Leaderboard.h"
#include "core/network/Session.h"
#include "core/network/Rooms.h"
#include "core/replay/Timeline.h"
#include "core/replay/Position.h"
#include "core/replay/Reference.h"
#include "core/packs/Writer.h"
#include "core/packs/Stage.h"
#include "core/ui/Hud.h"
#include "core/ui/ActionMenu.h"
#include "core/ui/BuildLabel.h"
#include <cassert>

namespace fixture
{
using namespace ghost;
using namespace ghost::lan;

// A small map race with no vehicles, bones, weapons or native replay.
struct Motion
{
    using Space=unsigned;
    struct Sample { Space area; float x; };
    static void target(const Sample&,const Sample&,Space,Sample&) {}
    static void blend(Sample& out,Sample*,const Sample& next,const Sample&,Space,float t)
    {
        out.x+=(next.x-out.x)*t;
    }
};
struct Format
{
    static constexpr DWORD saveSize=2048, maxNative=0, frameSize=8, maxReplay=0;
    using Block=std::array<BYTE,saveSize>;
    struct Reference { bool decode(const BYTE*,DWORD) { return false; } };
    static bool validSave(const Block& save) { return save[0]==42; }
    static bool nativeSize(DWORD) { return false; }
    static bool nativeValid(const BYTE*,DWORD) { return false; }
};
struct Route
{
    unsigned count=2;
    bool autoFinish=true;
    bool allowsManual() const { return false; }
    bool showSplits() const { return true; }
};
struct MapRace
{
    static constexpr BYTE version=201;
    using Segment=DWORD;
    using Transfer=saves::BlockTransfer<Format::Block,Format::validSave>;
    using Publication=share::Bundle<Format>;
    using Offer=Publication::Offer;
    using Control=RaceControl<Segment,Offer>;
    struct Data
    {
        Control control;
        RaceProgress<2> progress;
        RunnerName name;
        Presence presence;
        BYTE holding;
    };
    struct State : Data { BYTE reserved[payloadBytes-sizeof(Data)]; };
    using Track=PeerHistory<State>;
    static bool valid(const State& s) { return validControl(s.control,s.presence) && s.progress.valid(); }
    static SetupId setupId(Segment level) { return {level,0}; }
    static bool selected(Segment level) { return level!=0; }
    static bool valid(Segment level) { return level>0; }
    template<class Apply>
    static bool apply(Segment level,Apply& callback) { return callback(level); }
    static bool hasSave(Segment) { return false; }
    static SaveHash saveHash(Segment) { return {}; }
    static void offsetDemo(State&) {}
};

void testRace()
{
    Race race;
    int steps[]{1,2};
    assert(race.start(steps,2,100));
    assert(race.enter(1,110) && race.leave(1,true,150));
    assert(race.enter(2,155) && race.leave(2,true,200));
    assert(race.elapsed(999)==100);

    using Board=Standings<Route,2>;
    Board board;
    ResultsFeed<Board> results;
    Board::SplitLog splits;
    RoomSession<MapRace> host;
    host.slot=0;
    RaceLobby<MapRace> lobby;
    auto tick=[&](DWORD now,bool start,Presence presence=Presence::World) {
        return lobby.update(now,0,host.tracks,false,start,false,true,7,presence);
    };
    assert(!tick(1,true,Presence::Organizer).runners);
    const auto countdown=tick(2,true);
    assert(countdown.runners==1 && countdown.elapsed==-3000 && countdown.setup[0]==7);
    GridHold<MapRace> grid;
    grid.begin(2,7);
    assert(!grid.update(3,7,true,true) && grid.update(4,7,true,true));
    CountdownGate<MapRace> gate;
    int starts=0;
    auto apply=[&](DWORD level) { ++starts; return level==7; };
    gate.update(4,countdown.epoch,-2998,true,true,true,7,true,apply);
    assert(grid.held() && gate.frozen(5) && !starts);
    auto go=tick(3002,false);
    gate.update(3002,go.epoch,0,true,true,true,7,true,apply);
    gate.update(3003,go.epoch,1,true,true,true,7,true,apply);
    assert(starts==1 && gate.applied());
    assert(lobby.inRace() && go.phase==Phase::Racing);
    {
        auto longRun=lobby;
        longRun.update(3002+3661007,0,host.tracks,false,false,false,true,7,Presence::World);
        assert(!strcmp(longRun.label(),"RACE  1:01:01.007"));
        char text[16]{};
        formatTime(3599999,text);
        assert(!strcmp(text,"59:59.999"));
        formatTime(3600000,text);
        assert(!strcmp(text,"1:00:00.000"));
        formatGap(3661007,text);
        assert(!strcmp(text,"+1:01:01.007"));
        formatGap(MAXDWORD,text);
        assert(!strcmp(text,"+1193:02:47.295"));
        Board finish;
        finish.add(0,{3661007,2},false);
        finish.rank();
        assert(!strcmp(finish.finish,"FINISH  1:01:01.007"));
    }
    updateBoard(board,splits,results,3002,go,host,go.runners,{},true);
    board={};
    updateBoard(board,splits,results,3102,go,host,go.runners,{100,2},true);
    assert(results.results && results.lines[0].time==100 && results.lines[0].place==1);

    // A temporary absence hides the remote pose without sealing a DNF.
    // A real disconnect or explicit withdrawal must still end the race.
    MapRace::State peer{};
    peer.control=go;
    peer.control.runners=0;
    peer.control.elapsed=0;
    peer.control.phase=Phase::Lobby;
    peer.control.segment=0;
    auto score=[&](DWORD now) {
        board={};
        updateBoard(board,splits,results,now,go,host,3,{100,2},true,false,30000);
    };
    for (bool withdraw:{false,true})
    {
        ++go.epoch;
        peer.control.epoch=go.epoch;
        peer.control.ready=1;
        host.tracks[1].update(peer,1,4000);
        score(4000+timeout);
        assert(!results.results && board.rows[1].offline);
        if (withdraw)
        {
            peer.control.ready=0;
            host.tracks[1].update(peer,2,7000);
            score(7000);
        }
        else
        {
            score(33999);
            assert(!results.results);
            score(34000);
        }
        assert(results.results && results.lineCount==2 && results.lines[1].dnf);
    }

    // An explicit DNF ends a solo race and survives later snapshots.
    // A new round can score again and keeps its first finish.
    Board::Progress dnf{};
    dnf.dnf=1;
    for (bool disqualified:{true,false})
    {
        ++go.epoch;
        const Board::Progress finish{100,2};
        for (bool first:{true,false})
        {
            board={};
            updateBoard(board,splits,results,35000,go,host,1,first==disqualified ? dnf : finish,true);
            assert(results.results && results.lineCount==1 && results.lines[0].dnf==disqualified);
            assert(bool(board.rows[0].progress.dnf)==disqualified && results.lines[0].time==(disqualified ? 0u : 100u));
        }
    }
}

void testNetwork()
{
    RoomSession<MapRace> host;
    LoopbackRoom<MapRace> guest;
    assert(guest.open(host));
    MapRace::State local{};
    local.control.epoch=42;
    local.control.revision=1;
    local.control.segment=7;
    local.control.setup=MapRace::setupId(7);
    for (DWORD i=0;i<100 && !host.tracks[1].stamp;++i)
    {
        const auto now=GetTickCount();
        guest.frame(now,local);
        host.poll(now);
        host.sendState(now,local);
        Sleep(1);
    }
    assert(host.tracks[1].stamp && host.tracks[1].current.control.setup[0]==7);
    guest.close();
    host.close();
}

void testBundle()
{
    Format::Block data{};
    MapRace::Publication host,guest;
    assert(!host.publish(data,{}));
    data[0]=42;
    assert(host.publish(data,{}));
    assert(host.offer.count()==2);
    guest.begin(host.offer,9);
    guest.accept(host.hash,9,1,host.data.data()+share::chunk);
    assert(!guest.verified && guest.offer.request==1);
    guest.accept(host.hash,9,0,host.data.data());
    assert(guest.verified && guest.data==host.data);
    assert(!host.publish(data,{},share::Bytes{1}));
}

void testReplay()
{
    static Timeline<Motion> replay;
    replay.record(100,{700,0});
    replay.capture(150,{700,4});
    replay.play(500);
    Motion::Sample pose{};
    assert(!replay.pose(525,701,pose));
    assert(replay.pose(525,700,pose) && pose.x==2);
}
}

int main()
{
    fixture::testRace();
    fixture::testNetwork();
    fixture::testBundle();
    fixture::testReplay();
    puts("Standalone core: map race, results, loopback room, 2 KiB save and replay passed");
}
