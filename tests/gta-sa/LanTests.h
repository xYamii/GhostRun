#pragma once
#include "Lobby.h"
#include <cassert>
#include <limits>

inline void testOrganizer()
{
    using namespace ghost::lan;
    Track tracks[capacity]{};
    Lobby host,guest;
    State h{},g{};
    h.presence=Presence::Organizer;
    h.holding=1;
    auto publish=[&](DWORD now,bool start=false,bool eligible=true) {
        h.control=host.update(now,0,tracks,true,start,false,eligible,{},h.presence);
        assert(valid(h) && !h.control.ready && !(h.control.runners&1));
        tracks[0].update(h,now,now);
    };
    auto respond=[&](DWORD now,bool ready=false) {
        g.control=guest.update(now,7,tracks,ready,false,false);
        tracks[7].update(g,now,now);
    };
    publish(100,true);
    assert(!host.startable() && !host.active());
    g.presence=Presence::Title;
    respond(110,true);
    publish(120,true);
    assert(g.control.ready && !host.active());
    g.presence=Presence::World;
    respond(130);
    publish(140,true,false);
    assert(!host.active());
    publish(650,true);
    assert(!host.active()); // stale vote
    respond(660);
    publish(670,true);
    assert(h.control.runners==128 && !strstr(host.label(),"F9"));
    State bad=h;
    bad.control.runners|=1;
    assert(!valid(bad));
    bad=h;
    bad.control.ready=1;
    assert(!valid(bad));
    bad=h;
    bad.presence=Presence::Title;
    assert(!valid(bad));
    respond(680);
    assert(g.control.countdownAck);
    tracks[2].update(g,690,690);
    publish(700);
    assert(!host.active()); // roster changed during countdown
    puts("Host-only roster and start checks passed");
}

inline void testSoloStart()
{
    using namespace ghost::lan;
    Track tracks[capacity]{};
    Lobby host;
    assert(!host.update(100,0,tracks,true,true,false,true,{},Presence::Title).runners);
    assert(!host.startable());
    assert(!host.update(150,0,tracks,false,true,false,true,{},Presence::Loading).runners);
    assert(!host.update(200,0,tracks,false,true,false,false).runners);
    assert(!host.update(250,0,tracks,false,false,false).ready && host.startable());
    auto solo=host.update(300,0,tracks,false,true,false);
    assert(solo.ready && solo.runners==1 && solo.elapsed==-3000 && solo.phase==Phase::Countdown);
    assert(!host.update(350,0,tracks,true,false,false).runners);
    assert(host.update(400,0,tracks,true,false,false).ready);
    assert(host.update(450,0,tracks,false,true,false).runners==1);
    State peer{};
    tracks[1].update(peer,500,500);
    assert(!host.update(500,0,tracks,false,false,false).runners);
    assert(!host.update(550,0,tracks,false,true,false).runners);
    // The F10 press while a peer times out cannot silently start a solo race.
    assert(!host.update(600+timeout,0,tracks,false,true,false).runners);
    assert(host.update(650+timeout,0,tracks,false,true,false).runners==1);
    auto go=host.update(3650+timeout,0,tracks,false,false,false);
    assert(go.phase==Phase::Racing && go.elapsed==0 && go.ready && go.runners==1);
    assert(host.update(3700+timeout,0,tracks,false,false,true).phase==Phase::Returning);
    puts("Solo countdown, cancellation, guest arrival and disconnect passed");
}

inline void testStartRecovery()
{
    using namespace ghost;
    using namespace ghost::lan;
    Segment plan{42,44,0,0};
    Track tracks[capacity]{};
    Lobby host,guest;
    State h{},g{};
    auto publish=[&](DWORD now,bool ready=false,bool start=false) {
        h.control=host.update(now,0,tracks,ready,start,false,true,plan);
        tracks[0].update(h,now,now);
    };
    auto respond=[&](DWORD now,bool ready=false) {
        g.control=guest.update(now,1,tracks,ready,false,false,true,plan);
        tracks[1].update(g,now,now);
    };
    publish(100,true);
    // Both sides reject a different build even if the epoch matches.
    tracks[0].current.control.setup[0]^=1;
    respond(110,true);
    assert(!g.control.ready);
    tracks[1].current.control.ready=1;
    tracks[1].current.control.setup[0]^=1;
    publish(120,false,true);
    assert(!host.active() && strstr(host.label(),"P2 setup mismatch"));
    respond(130,true);
    assert(g.control.ready);
    publish(640,false,true);
    assert(!host.active()); // Connected, but the ready packet is stale.
    respond(650);
    publish(660,false,true);
    assert(host.active() && h.control.phase==Phase::Countdown);
    const auto epoch=h.control.epoch;
    // A guest that never saw the countdown keeps sending the old ready flag.
    tracks[1].update(g,3100,3100);
    publish(3160);
    assert(!host.active() && h.control.epoch!=epoch && !h.control.ready);
    respond(3170,true);
    publish(3180,true,true);
    respond(3190);
    assert(g.control.countdownAck);
    // Last countdown snapshot arrives, then the host receives a withdrawal
    // on the first frame across GO. Simulate a delayed reset packet.
    for (DWORD now=3400;now<=6000;now+=200)
    {
        publish(now);
        respond(now+10);
    }
    publish(6100);
    respond(6200);
    assert(!guest.inRace() && guest.elapsedAt(6200)<0 && strstr(guest.label(),"WAITING FOR GO"));
    tracks[1].current.control.ready=0;
    publish(6210);
    assert(!host.active());
    respond(6220,true);
    publish(6230,true,true);
    respond(6240);
    for (DWORD now=6400;now<=9200;now+=200)
    {
        publish(now);
        respond(now+10);
    }
    publish(9230);
    assert(host.inRace() && h.control.phase==Phase::Racing);
    respond(9240);
    assert(guest.inRace() && g.control.ready);
    // A fresh instance using the same slot cannot inherit a running entry.
    Lobby reconnect;
    assert(!reconnect.update(9250,1,tracks,true,false,false,true,plan).ready);
    assert(strstr(reconnect.label(),"WATCH"));
    Lobby late;
    assert(!late.update(9250,2,tracks,true,false,false,true,plan).ready);
    assert(strstr(late.label(),"WATCH"));
    // A guest that previously acknowledged but missed the entire GO window.
    Lobby stalled;
    h.control.runners=0;
    h.control.elapsed=0;
    tracks[0].update(h,10000,10000);
    assert(stalled.update(10010,1,tracks,true,false,false,true,plan).ready);
    h.control.runners=3;
    h.control.elapsed=-3000;
    tracks[0].update(h,10100,10100);
    assert(stalled.update(10110,1,tracks,false,false,false,true,plan).countdownAck);
    h.control.elapsed=1550;
    tracks[0].update(h,14650,14650);
    assert(!stalled.update(14660,1,tracks,false,false,false,true,plan).ready);
    assert(strstr(stalled.label(),"WATCH"));

    // Same save and same missions, but P1 moves one split. The old ready
    // packet, confirmation and spawn hold must no longer authorize a start.
    host={};
    guest={};
    plan.order={3,{42,43,44}};
    publish(15000,true);
    respond(15010,true);
    assert(h.control.ready && g.control.ready);
    StartGrid held;
    held.begin(15000,plan);
    held.update(15010,plan,true,true);
    held.update(15020,plan,true,true);
    assert(held.held());
    const auto previous=h.control.epoch;
    const auto revision=h.control.revision;
    std::swap(plan.order.ids[1],plan.order.ids[2]);
    h.control=host.update(15030,0,tracks,false,true,true,true,plan);
    assert(!h.control.ready && h.control.epoch!=previous && !host.active());
    assert(h.control.revision!=revision);
    tracks[0].update(h,15030,15030);
    respond(15040);
    assert(!g.control.ready);
    held.update(15040,plan,true,true);
    assert(!held.held());
    const auto next=h.control.revision;
    h.control=host.update(15050,0,tracks,false,false,true,true,plan);
    assert(h.control.revision==next);
    h.control=host.update(15060,0,tracks,true,false,false,true,plan);
    g.control.ready=1;
    g.control.epoch=h.control.epoch;
    g.control.revision=revision;
    tracks[1].update(g,15065,15065);
    publish(15070,false,true);
    assert(!host.active() && !host.startable());
    g.control.revision=next;
    g.presence=Presence::Title;
    tracks[1].update(g,15075,15075);
    publish(15080,false,true);
    assert(!host.active() && !host.startable());
    g.presence=Presence::World;
    tracks[1].update(g,15085,15085);
    publish(15090,false,true);
    assert(host.active());
    h.control=host.update(15100,0,tracks,false,false,true,true,plan);
    assert(h.control.phase==Phase::Returning && !h.control.ready && !h.control.runners);
    h.control=host.update(15110,0,tracks,true,true,false,true,plan,Presence::Loading);
    assert(h.control.phase==Phase::Loading && !h.control.ready);
    publish(15120);
    assert(h.control.phase==Phase::Lobby);
}

// Race tournaments: the current leg on the
// wire and a fixed roster with watchers.
inline void testRaceListStarts()
{
    using namespace ghost;
    using namespace ghost::lan;
    const auto plan=Segment::tournamentFrom(Segment{2,1},Segment::playlist({1,16,24}));
    Track tracks[capacity]{};
    Lobby host,guest,watcher;
    State h{},g{},w{};
    for (auto* s:{&h,&g})
    {
        s->actor.right={1,0,0};
        s->actor.forward={0,1,0};
        s->actor.up={0,0,1};
    }
    auto publish=[&](DWORD now,bool start=false,BYTE leg=1,BYTE roster=0b11) {
        h.control=host.update(now,0,tracks,false,start,false,true,plan,Presence::World,false,{},false,roster);
        setWireLeg(h,leg);
        assert(valid(h));
        tracks[0].update(h,now,now);
    };
    auto respond=[&](DWORD now,bool ready=false,BYTE leg=0) {
        g.control=guest.update(now,1,tracks,ready,false,false,true,plan);
        setWireLeg(g,leg);
        assert(valid(g));
        tracks[1].update(g,now,now);
    };
    publish(100);
    // The track keeps the leg and hands core a clean progress block.
    assert(tracks[0].leg==1 && !tracks[0].current.progress.reserved[0] && tracks[0].current.progress.valid());
    // The host's leg must be within its list; nobody else names a list.
    State bad=h;
    setWireLeg(bad,4);
    assert(!valid(bad));
    setWireLeg(bad,3);
    assert(valid(bad));
    bad.control.segment=Segment{2,5};
    bad.control.setup=setupId(bad.control.segment);
    assert(!valid(bad));
    setWireLeg(bad,0);
    assert(valid(bad));
    bad=h;
    bad.progress.reserved[1]=1;
    assert(!valid(bad));
    bad=h;
    bad.progress.dnf=1;
    assert(!valid(bad)); // No runner vote.
    bad.control.ready=1;
    assert(valid(bad));
    bad.progress.completed=1;
    assert(!valid(bad));
    bad.progress.completed=0;
    bad.progress.dnf=2;
    assert(!valid(bad));
    // A school test must belong to the host's route. Guests send no
    // segment, so check the range here and the specific route at display.
    State school=h;
    school.control.segment={59,30,0,RaceWin};
    school.control.setup=setupId(school.control.segment);
    school.control.epoch=1;
    school.progress={500,2,1};
    setWireLeg(school,0);
    setWireTest(school,5);
    assert(valid(school));
    Track schoolPeer;
    schoolPeer.update(school,100,100);
    assert(schoolPeer.schoolTest==5 && schoolPeer.current.progress.valid());
    setWireTest(school,6);
    assert(!valid(school));
    school.control.segment={};
    assert(valid(school));
    setWireTest(school,13);
    assert(!valid(school));
    setWireTest(school,1);
    school.progress.active=0;
    assert(!valid(school));
    State echo=g;   // a guest names no list: only the leg range applies
    setWireLeg(echo,tournament::maxLegs);
    assert(!valid(echo));    // no epoch yet
    echo.control.epoch=1;
    assert(valid(echo));
    setWireLeg(echo,tournament::maxLegs+1);
    assert(!valid(echo));

    // P3 joined late and only watches: never counted, never blocks, never
    // receives a starting place, and its departure cancels nothing.
    h.control=host.update(105,0,tracks,true,false,false,true,plan,Presence::World,false,{},false,0b11);
    setWireLeg(h,1);
    tracks[0].update(h,105,105);
    assert(h.control.ready);
    w.presence=Presence::Title;
    w.holding=1;
    w.control=watcher.update(110,2,tracks,false,false,false,true,plan,Presence::Title);
    tracks[2].update(w,110,110);
    respond(120,true,1);
    assert(tracks[1].leg==1 && g.control.ready);
    publish(130,true,1,0);
    assert(!host.active());  // without a fixed roster P3 blocks the start
    publish(140,true,1,0b11);
    assert(host.active() && h.control.runners==0b11);
    respond(150,false,1);
    assert(g.control.countdownAck);
    tracks[2]={};
    publish(160,false,1,0b11);
    assert(host.active());
    // A runner leaving still cancels the start.
    tracks[1]={};
    publish(170,false,1,0b11);
    assert(!host.active());
    puts("Race list legs on the wire and fixed roster passed");
}

// Exercise the real relay with independent clocks and split trackers.
// Times are simulated. The sleeps only give loopback traffic time to arrive.
inline void testRoomRace(ghost::lan::Session (&peers)[ghost::lan::capacity])
{
    using namespace ghost;
    using namespace ghost::lan;
    Lobby rooms[capacity];
    MissionTracker trackers[capacity];
    StartGate gates[capacity];
    int applied[capacity]{};
    DWORD started[capacity]{};
    Segment plan{2,4,0,0,{31,51}};
    plan.order={3,{2,3,4}};
    plan.settings.items=presets[6].items;
    Route route(plan);
    assert(route.count==3);
    auto advance=[&](int i,DWORD tick) {
        auto& net=peers[i];
        auto& room=rooms[i];
        // Distinct uptime origins, including a tick wrap during countdown.
        const DWORD now=tick+(i==7 ? 0xfffff000u : i*9000u);
        net.poll(now);
        if (i && tick>=1400) assert(net.tracks[0].current.control.segment==plan);
        State s{};
        s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
        s.actor.position.x=float(i);
        s.control=room.update(now,i,net.tracks,tick==1400,tick==1800,false,true,plan);
        if (tick>=1800 && !i) assert(s.control.runners==255);
        if (room.active())
        {
            const auto ms=room.elapsedAt(now);
            gates[i].update(now,s.control.epoch,ms,true,s.control.ready!=0,true,plan,true,
                [&](Conditions c) {
                    ++applied[i];
                    started[i]=tick;
                    return c==plan.settings;
                });
            if (ms<0) assert(gates[i].frozen(now) && !applied[i]);
            else
            {
                assert(applied[i]==1 && gates[i].applied() && !gates[i].frozen(now));
                auto& tracker=trackers[i];
                if (started[i]==tick) tracker.begin(s.control.epoch,plan,route);
                // Later slots start their missions later. P2 fails Ryder once.
                const LONG t=ms-i*100;
                if (i==1 && t==0) tracker.ingest(route,{"",true},ms);
                if (i==1 && t==50) tracker.ingest(route,{"",false},ms);
                if (t==100) tracker.ingest(route,{"",true},ms);
                if (t==200) tracker.ingest(route,{"INTRO_2",false},ms);
                if (t==300) tracker.ingest(route,{"INTRO_2",true},ms);
                if (t==400) tracker.ingest(route,{"SWEET_1",false},ms);
                if (t==500) tracker.ingest(route,{"SWEET_1",true},ms);
                if (t==600) tracker.ingest(route,{"SWEET1B",false},ms);
                s.progress=tracker.current();
            }
        }
        assert(valid(s));
        net.sendState(now,s);
    };
    for (DWORD tick=1000;tick<=6600;tick+=50)
    {
        advance(0,tick);
        Sleep(3);
        for (int i=1;i<capacity;++i) advance(i,tick);
        Sleep(3);
    }
    assert(started[0]==4800);
    for (int i=0;i<capacity;++i)
    {
        assert(applied[i]==1 && started[i]>=4800 && started[i]<=4900);
        Board board;
        board.route=route;
        board.local=i;
        for (int j=0;j<capacity;++j)
        {
            auto p=i==j ? trackers[i].current() : peers[i].tracks[j].current.progress;
            assert(p.completed==3 && p.split==600u+j*100u && p.failures==(j==1));
            board.add(j,p,false);
        }
        board.rank();
        assert(board.finish[0] && board.count==capacity);
        for (int j=0;j<capacity;++j) assert(board.rows[j].slot==j);
    }
    puts("Eight independent runners and relayed splits passed");
}

inline void testSnapshot(ghost::lan::Session& host,ghost::lan::Session& guest)
{
    using namespace ghost;
    using namespace ghost::lan;
    State h{},g{};
    h.actor.right.x=h.actor.forward.y=h.actor.up.z=1;
    g.actor=h.actor;
    auto& snapshot=host.transfer;
    snapshot.block=std::make_unique<saves::Block>();
    auto& data=*snapshot.block;
    memcpy(data.data(),"BLOCK",5);
    DWORD total{};
    for (DWORD i=0;i<saves::size-4;++i)
    {
        if (i>=5) data[i]=BYTE(i/1024);
        total+=data[i];
    }
    memcpy(data.data()+saves::size-4,&total,4);
    assert(saves::validSave(data) && saves::digest(data,snapshot.hash));
    snapshot.verified=true;
    auto& plan=h.control.segment;
    plan={2,3,0,Trucking};
    plan.source=1;
    assert(!valid(h));
    plan.hash=snapshot.hash;
    h.control.setup=g.control.setup=setupId(plan);
    g.control.epoch=h.control.epoch=42;
    g.control.request=255;
    assert(!valid(g));
    g.control.request=0;
    DWORD now=30000;
    auto exchange=[&] {
        assert(valid(g) && valid(h));
        guest.sendState(now,g);
        Sleep(3);
        host.poll(now);
        host.sendState(now,h);
        Sleep(3);
        guest.poll(now);
        now+=50;
    };
    exchange();
    assert(guest.tracks[0].current.control.segment==plan && !guest.transfer.block);
    SegmentMenu menu;
    menu.update(SegmentMenu::Menu,1,false,plan);
    auto& download=guest.transfer;
    assert(!menu.apply(SegmentMenu::Apply,download) && download.request()==1);
    exchange(); // No request yet on the wire.
    assert(!download.count);
    g.control.request=1;
    g.control.setup[0]^=1;
    exchange();
    assert(!download.count);
    g.control.setup=h.control.setup;
    h.control.runners=3;
    h.control.phase=Phase::Racing;
    exchange();
    assert(!download.count);
    h.control.runners=0;
    h.control.phase=Phase::Lobby;
    for (int i=0;i<80 && !download.verified;++i)
    {
        g.control.request=download.request();
        exchange();
    }
    assert(download.verified && !download.request() && *download.block==data);
    // The verified save would be written now; the test never touches the
    // real slot 8, so it only checks the pending write.
    menu.track(download);
    assert(menu.downloaded==100 && menu.autoApply && !menu.confirmed);
    download.begin(plan.hash);
    download.accept({},0,data.data());
    download.accept(plan.hash,saves::chunks,data.data());
    assert(!download.count);
    download.accept(plan.hash,1,data.data()+1024);
    download.accept(plan.hash,1,data.data());
    assert(download.count==1 && download.request()==1);
    for (DWORD i=0;i<saves::chunks;++i)
        download.accept(plan.hash,i,data.data()+(i==2 ? 3 : i==3 ? 2 : i)*saves::chunkSize);
    // Swapped chunks preserve the additive checksum, but not the advertised SHA-256.
    assert(saves::validSave(*download.block) && !download.verified && download.failed && !download.request());
    puts("Opt-in loopback save transfer and corruption checks passed");
    auto recording=std::make_unique<Replay>();
    auto actor=decode(h.actor);
    recording->record(200,actor);
    actor.position.x=2;
    recording->capture(250,actor);
    share::Bytes clip;
    assert(!share::encode(*recording,clip));
    recording->mode=Replay::Idle;
    assert(share::encode(*recording,clip));
    auto& sender=host.publication;
    auto& receiver=guest.publication;
    share::Bytes gta(100008);
    assert(!sender.publish(data,clip,gta));
    memcpy(gta.data(),"GtaSA29",8);
    assert(sender.publish(data,clip,gta));
    assert(sender.offer.native==gta.size() && sender.offer.hasReference());
    h.control.files=sender.offer;
    h.control.revision=g.control.revision=7;
    g.control.request=0;
    receiver.begin(sender.offer,7);
    for (int i=0;i<200 && !receiver.verified;++i)
    {
        g.control.files=receiver.offer;
        exchange();
    }
    assert(receiver.verified && !receiver.installed && receiver.data==sender.data);
    Sample pose{};
    assert(receiver.replay.pose(25,0,pose) && pose.position.x==1 && !pose.mesh);
    assert(!receiver.replay.pose(51,0,pose));
    receiver.begin(sender.offer,8);
    receiver.accept(sender.hash,7,0,sender.data.data());
    assert(!receiver.received);
    for (DWORD i=0;i<sender.offer.count();++i)
        receiver.accept(sender.hash,8,i,sender.data.data()+(i==1 ? 0 : i)*share::chunk);
    assert(receiver.failed && !receiver.installed && receiver.offer.request==share::blocked);
    clip[7]=255;
    share::Reference malformed;
    assert(!malformed.decode(clip.data(),DWORD(clip.size())));
    assert(sender.publish(data,{}) && sender.replay.frames.empty());
    receiver={}; sender={};
    puts("Save and replay delivery, interpolation, stale revision and corruption passed");
}

// Garbage and near-valid datagrams at a room-code host: no crash, no runner,
// no seat. A valid one afterwards still works, so nothing was poisoned.
inline void testMalformedTraffic()
{
    using namespace ghost::lan;
    Config cfg{};
    cfg.host.s_addr=htonl(INADDR_LOOPBACK);
    cfg.port=int(43000+GetCurrentProcessId()%9000);
    Secret secret{};
    assert(BCryptGenRandom(nullptr,secret.data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0 && roomKeys(secret,cfg));
    WSADATA wsa{};
    assert(!WSAStartup(MAKEWORD(2,2),&wsa));
    Session host;
    assert(host.open(cfg));
    sockaddr_in to{};
    to.sin_family=AF_INET;
    to.sin_addr=cfg.host;
    to.sin_port=htons(u_short(cfg.port));
    SOCKET raw=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    sockaddr_in local=to;
    local.sin_port=0;
    assert(raw!=INVALID_SOCKET && !bind(raw,reinterpret_cast<sockaddr*>(&local),sizeof(local)));
    u_long nonblocking=1;
    ioctlsocket(raw,FIONBIO,&nonblocking);
    uint32_t seed=0x9E3779B9u;
    auto next=[&] { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed; };
    const DWORD magics[]={0x314E5247,0x31535247,0x314A5247,0};
    char buffer[2048];
    DWORD now=1000;
    for (int i=0;i<6000;++i)
    {
        int size;
        if (i%3==0)
        {
            size=int(next()%sizeof(buffer));
            for (int k=0;k<size;++k) buffer[k]=char(next());
        }
        else
        {
            // Right size and plausible header: current stamp, real magics and
            // slots, random nonce, tag and ciphertext.
            Datagram d{};
            for (size_t k=0;k<sizeof(d);++k) reinterpret_cast<BYTE*>(&d)[k]=BYTE(next());
            d.header.stamp=wallTime()+(next()%3==0 ? uint64_t(next()) : 0);
            d.header.magic=magics[next()%4];
            d.header.version=next()%4 ? protocol : BYTE(next());
            const BYTE slots[]={0,1,2,7,8,255};
            d.header.from=slots[next()%6];
            d.header.to=slots[next()%6];
            d.header.runner=slots[next()%6];
            size=next()%5 ? int(sizeof(d)) : int(sizeof(d))-int(next()%16);
            memcpy(buffer,&d,size_t(size));
        }
        sendto(raw,buffer,size,0,reinterpret_cast<const sockaddr*>(&to),sizeof(to));
        if (i%32==31)
        {
            host.poll(now);
            now+=10;
            char reply[2048];
            while (recv(raw,reply,sizeof(reply),0)>0)
                assert(false);           // nothing unauthenticated gets an answer
        }
    }
    Sleep(20);
    host.poll(now);
    for (int i=0;i<capacity;++i) assert(!host.tracks[i].stamp);
    // A genuine joiner whose clock is 60 s behind: refused, but the host
    // reports the skew and answers with a seatless reply (fresh stamp).
    Secret joinKey=cfg.keys[0];
    Cipher room;
    assert(room.open(joinKey));
    using Body=std::array<BYTE,sizeof(State)>;
    auto forgeJoin=[&](uint64_t stamp,BYTE from,BYTE to,BYTE seat) {
        Datagram d{};
        d.header={stamp,0x314A5247,from,to,from==255 ? BYTE(255) : BYTE(0),protocol};
        Body body{};
        body[0]=0x34; body[1]=0x12;      // client id 0x1234
        body[8]=seat;
        assert(room.crypt(d,body,true));
        return d;
    };
    for (int i=0;i<300;++i) host.poll(now);  // drain queued fuzz packets
    now+=1000;
    assert(!host.clockSkew(now));
    auto late=forgeJoin(wallTime()-600000000ull,255,0,0);
    sendto(raw,reinterpret_cast<const char*>(&late),sizeof(late),0,reinterpret_cast<const sockaddr*>(&to),sizeof(to));
    Sleep(20);
    host.poll(now);
    assert(host.clockSkew(now)<=-59 && host.clockSkew(now)>=-61 && !host.clockSkew(now+6000));
    for (int i=0;i<capacity;++i) assert(!host.tracks[i].stamp);
    {
        Datagram reply{};
        Sleep(20);
        assert(recv(raw,reinterpret_cast<char*>(&reply),sizeof(reply),0)==int(sizeof(reply)));
        Body body{};
        assert(reply.header.magic==0x314A5247 && reply.header.from==0 && reply.header.to==1 && room.crypt(reply,body,false));
        assert(body==Body{});            // seat 0: never adopted
        char extra[2048];
        assert(recv(raw,extra,sizeof(extra),0)<0);
    }
    // Throttled: a second skewed join within 100 ms gets no reply.
    sendto(raw,reinterpret_cast<const char*>(&late),sizeof(late),0,reinterpret_cast<const sockaddr*>(&to),sizeof(to));
    Sleep(20);
    host.poll(now+50);
    {
        char extra[2048];
        assert(recv(raw,extra,sizeof(extra),0)<0);
    }
    // Still healthy: a real room-code guest joins and is seen.
    Config g=cfg;
    g.join=true;
    g.slot=capacity;
    Session guest;
    assert(guest.open(g));
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    for (DWORD t=now;t<now+1000 && !(guest.slot>=1 && guest.slot<capacity && host.tracks[guest.slot].stamp);t+=50)
    {
        guest.poll(t);
        guest.sendState(t,s);
        Sleep(5);
        host.poll(t);
        host.sendState(t,s);
        Sleep(5);
    }
    assert(guest.slot>=1 && guest.slot<capacity && host.tracks[guest.slot].stamp);
    guest.close();
    host.close();
    // Guest side: a fake host 90 s ahead answers the join. The guest stays
    // unseated and reports the skew; a seat-0 reply is never adopted.
    {
        SOCKET fake=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        assert(fake!=INVALID_SOCKET && !bind(fake,reinterpret_cast<const sockaddr*>(&to),sizeof(to)));
        ioctlsocket(fake,FIONBIO,&nonblocking);
        Session joiner;
        assert(joiner.open(g) && joiner.joining());
        joiner.poll(now+2000);
        joiner.sendState(now+2000,s);
        Sleep(20);
        Datagram ask{};
        sockaddr_in from{};
        int n=sizeof(from);
        assert(recvfrom(fake,reinterpret_cast<char*>(&ask),sizeof(ask),0,reinterpret_cast<sockaddr*>(&from),&n)==int(sizeof(ask)));
        assert(ask.header.magic==0x314A5247);
        auto ahead=forgeJoin(wallTime()+900000000ull,0,1,1);
        sendto(fake,reinterpret_cast<const char*>(&ahead),sizeof(ahead),0,reinterpret_cast<const sockaddr*>(&from),sizeof(from));
        Sleep(20);
        joiner.poll(now+2100);
        assert(joiner.joining() && joiner.clockSkew(now+2100)>=89 && joiner.clockSkew(now+2100)<=91);
        auto noSeat=forgeJoin(wallTime(),0,1,0);
        sendto(fake,reinterpret_cast<const char*>(&noSeat),sizeof(noSeat),0,reinterpret_cast<const sockaddr*>(&from),sizeof(from));
        Sleep(20);
        joiner.poll(now+2300);
        assert(joiner.joining());
        joiner.close();
        assert(!joiner.clockSkew(now+2300));
        closesocket(fake);
    }
    closesocket(raw);
    WSACleanup();
    puts("Malformed and forged traffic: no crash, no runner, no seat, host still healthy");
}

// Craft guest datagrams on a raw socket, as a LAN observer could replay them.
inline void testReplayAndReset()
{
    using namespace ghost::lan;
    Config cfg{};
    cfg.host.s_addr=htonl(INADDR_LOOPBACK);
    cfg.port=int(52000+GetCurrentProcessId()%9000);
    assert(BCryptGenRandom(nullptr,cfg.keys[1].data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0);
    // Hold a Winsock reference so host.close() cannot invalidate our sockets.
    WSADATA wsa{};
    assert(!WSAStartup(MAKEWORD(2,2),&wsa));
    Session host;
    assert(host.open(cfg));
    sockaddr_in to{};
    to.sin_family=AF_INET;
    to.sin_addr=cfg.host;
    to.sin_port=htons(u_short(cfg.port));
    auto guestSocket=[&] {
        SOCKET s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        sockaddr_in local=to;
        local.sin_port=0;
        assert(s!=INVALID_SOCKET && !bind(s,reinterpret_cast<sockaddr*>(&local),sizeof(local)));
        return s;
    };
    State s{};
    s.actor.right.x=s.actor.forward.y=s.actor.up.z=1;
    assert(valid(s));
    Cipher key;
    assert(key.open(cfg.keys[1]));
    auto seal=[&](uint64_t stamp,BYTE version=protocol) {
        Datagram d{};
        d.header={stamp,0x314E5247,1,0,1,version};
        State copy=s;
        assert(key.crypt(d,copy,true));
        return d;
    };
    auto deliver=[&](SOCKET from,const Datagram& d) {
        assert(sendto(from,reinterpret_cast<const char*>(&d),sizeof(d),0,
            reinterpret_cast<const sockaddr*>(&to),sizeof(to))==sizeof(d));
        Sleep(15);
    };
    SOCKET guest=guestSocket();
    deliver(guest,seal(wallTime(),16));
    host.poll(900);
    assert(!host.tracks[1].active(900));
    s.control.phase=Phase::Returning;
    deliver(guest,seal(wallTime()));
    host.poll(950);
    assert(!host.tracks[1].active(950));
    s.control.phase=Phase::Lobby;
    const State original=s;
    s={};
    s.presence=Presence::Organizer;
    s.holding=1;
    assert(valid(s));
    deliver(guest,seal(wallTime()));
    host.poll(980);
    assert(!host.tracks[1].active(980));
    s=original;
    const auto captured=seal(wallTime());
    deliver(guest,captured);
    host.poll(1000);
    assert(host.tracks[1].active(1000) && host.tracks[1].arrived==1000);
    deliver(guest,captured);
    host.poll(1100);
    assert(host.tracks[1].arrived==1000);
    // F8 off and on: the same captured packet must not revive the runner.
    host.close();
    assert(host.open(cfg));
    deliver(guest,captured);
    host.poll(2000);
    assert(!host.tracks[1].active(2000));
    deliver(guest,seal(wallTime()+1));
    host.poll(3000);
    assert(host.tracks[1].arrived==3000);
    // The guest leaves. The host's next send draws an ICMP reset, which must
    // not hide the packet the guest sends from its new socket.
    closesocket(guest);
    host.sendState(3100,s);
    Sleep(15);
    guest=guestSocket();
    deliver(guest,seal(wallTime()+2));
    host.poll(3200);
    assert(host.tracks[1].arrived==3200);
    closesocket(guest);
    key.close();
    host.close();
    WSACleanup();
    puts("Replay across reconnect and departed guest resets passed");
}

inline void testLan()
{
    testRaceListStarts();
    using namespace ghost;
    using namespace ghost::lan;
    testOrganizer();
    testSoloStart();
    testStartRecovery();
    testReplayAndReset();
    testMalformedTraffic();
    {
        // Room INI names are optional labels. Bad entries fall back to P#.
        wchar_t ini[MAX_PATH]{};
        GetTempPathW(MAX_PATH,ini);
        wcscat_s(ini,L"GhostRunNames.ini");
        FILE* f{};
        assert(!_wfopen_s(&f,ini,L"w"));
        fputs("[LAN]\nHost=192.168.1.25\nPort=29570\nSlot=1\n"
              "Key1=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\n"
              "Name0=Jeff\nName1=Kacper Long!\nName2=ThirteenChars\nName3=Tab\there\n",f);
        fclose(f);
        Config named{};
        assert(load(ini,named) && named.slot==1);
        assert(!strcmp(named.names[0].data(),"Jeff") && !strcmp(named.names[1].data(),"Kacper Long!"));
        assert(!named.names[2][0] && !named.names[3][0] && !named.names[7][0]);
        char label[16]{};
        runnerLabel(named.names,1,label);
        assert(!strcmp(label,"Kacper Long!"));
        runnerLabel(named.names,2,label);
        assert(!strcmp(label,"P3"));
        DeleteFileW(ini);
    }
    Config config{};
    config.host.s_addr=htonl(INADDR_LOOPBACK);
    config.port=31000+GetCurrentProcessId()%20000;
    State sample{};
    sample.actor.right.x=sample.actor.forward.y=sample.actor.up.z=1;
    sample.actor.area=6;
    assert(valid(sample));
    State title{};
    title.presence=Presence::Title;
    title.holding=1;
    assert(valid(title));
    title.actor.position.z=19000.f;
    assert(!valid(title));
    title.actor={};
    title.presence=Presence::Loading;
    title.control.ready=1;
    assert(!valid(title));
    title.control.ready=0;
    title.control.phase=Phase::Countdown;
    assert(!valid(title));
    const Segment selected{42,64,0,0};
    auto other=selected;
    other.settings.health=31;
    assert(setupId(selected)!=setupId(other));
    other.satchel=1;
    assert(!other.valid());
    assert(setupId(selected)!=setupId({42,63,0,0}));
    assert(setupId(selected)!=setupId({43,64,0,0}));
    other=selected;
    other.settings.items=presets[3].items;
    assert(setupId(other)!=setupId(selected));
    const auto armed=setupId(other);
    --other.settings.items[2].ammo;
    assert(setupId(other)!=armed);
    State bad=sample;
    Segment route{42,64,0,0};
    route.order={3,{42,48,45}};
    bad.control.segment=route;
    assert(valid(bad));
    std::swap(route.order.ids[1],route.order.ids[2]);
    assert(setupId(route)!=setupId(bad.control.segment));
    for (auto invalid:{StoryOrder{2,{42,42}},StoryOrder{1,{46}},StoryOrder{1,{23}},
                       StoryOrder{1,{255}},StoryOrder{84,{}},StoryOrder{0,{2}},StoryOrder{2,{2}}})
    {
        bad.control.segment.order=invalid;
        assert(!valid(bad) && !Route(bad.control.segment).count);
    }
    bad.control.segment=Segment::fresh(Taxi);
    bad.control.segment.order=route.order;
    assert(!valid(bad));
    bad.control.segment={};
    bad.control.segment.order=route.order;
    assert(!valid(bad));
    bad=sample;
    bad.control.segment=other;
    assert(valid(bad));
    for (WeaponChoice invalid : {WeaponChoice{0,1},{22,0},{22,1000},{31,10},{63,1023}})
    {
        bad.control.segment.settings.items[0]=invalid;
        assert(!valid(bad));
    }
    bad=sample;
    bad.control.countdownAck=1;
    assert(!valid(bad));
    bad.control.ready=1;
    bad.control.epoch=42;
    assert(valid(bad));
    bad.control.countdownAck=2;
    assert(!valid(bad));
    bad=sample;
    bad.actor.position.x=std::numeric_limits<float>::quiet_NaN();
    assert(!valid(bad));
    bad=sample;
    bad.actor.vehicle=1;
    assert(!valid(bad));
    bad=sample;
    bad.control.segment={109,2,0,0};
    assert(!valid(bad));
    bad=sample;
    bad.progress.completed=255;
    assert(!valid(bad));
    bad=sample;
    bad.control.ready=1;
    bad.control.epoch=42;
    bad.sub={2,19};
    assert(!valid(bad));
    bad.progress.active=1;
    assert(valid(bad));
    bad.sub={20,19};
    assert(!valid(bad));
    bad.sub={1,0};
    assert(!valid(bad));
    bad=sample;
    bad.count=43;
    assert(!valid(bad));
    bad=sample;
    bad.entering=1;
    assert(!valid(bad));
    Bone bone{};
    Transform t{{1,0,0},{0,1,0},{0,0,1},{.12f,0,0}};
    assert(packBone(t,bone) && std::abs(unpackBone(bone).t.x-.12f)<.001f);
    t.t.x=5;
    assert(!packBone(t,bone));

    for (int i=1;i<capacity;++i)
        assert(BCryptGenRandom(nullptr,config.keys[i].data(),32,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0);
    Cipher c;
    assert(c.open(config.keys[1]));
    Datagram d{};
    State recovered{};
    assert(c.crypt(d,sample,true) && c.crypt(d,recovered,false) && recovered.actor.area==6);
    d.header.runner++;
    assert(!c.crypt(d,recovered,false));
    d.header.runner--;
    d.payload[10]^=1;
    assert(!c.crypt(d,recovered,false));
    c.close();

    Session peers[capacity];
    assert(peers[0].open(config));
    config.slot=1;
    auto wrong=config;
    wrong.keys[1][0]^=1;
    Session stranger;
    assert(stranger.open(wrong));
    stranger.sendState(1,sample);
    Sleep(12);
    peers[0].poll(1);
    assert(!peers[0].tracks[1].active(1));
    stranger.close();
    for (int i=1;i<capacity;++i)
    {
        config.slot=i;
        assert(peers[i].open(config));
    }
    for (DWORD now=100;now<=300;now+=50)
    {
        for (int i=1;i<capacity;++i)
        {
            sample.actor.position.x=float(i);
            sample.progress={DWORD(i*100),BYTE(i),1,0};
            peers[i].sendState(now,sample);
        }
        Sleep(10);
        peers[0].poll(now);
        sample.actor.position.x=0;
        sample.progress={};
        sample.control.segment={42,64,0,0};
        sample.control.segment.settings.health=57;
        peers[0].sendState(now,sample);
        sample.control.segment={};
        Sleep(10);
        for (int i=1;i<capacity;++i) peers[i].poll(now);
    }
    for (int i=0;i<capacity;++i)
    {
        for (int j=0;j<capacity;++j)
        {
            auto& track=peers[i].tracks[j];
            assert(track.active(300)==(i!=j));
            if (i!=j) assert(track.current.progress.completed==j);
            if (i!=j) assert(track.pose(350).position.x==float(j));
            if (i && !j) assert(track.current.control.segment.settings.health==57);
            assert(!track.active(2300));
        }
    }
    testRoomRace(peers);
    testSnapshot(peers[0],peers[1]);
    for (auto& peer:peers) peer.close();
    Track track{};
    track.update(sample,1,100);
    sample.actor.position.x=4;
    track.update(sample,2,150);
    assert(track.pose(175).position.x==2);
    sample.holding=1;
    sample.actor.position.x=5;
    track.update(sample,3,200);
    assert(track.pose(201).position.x==5);
    Track room[capacity]{};
    Lobby grid;
    assert(!grid.update(80,0,room,true,true,false,false).ready);
    assert(grid.update(81,0,room,true,false,false,true).ready);
    assert(!grid.update(82,0,room,false,false,false,false).ready);
    assert(!grid.update(83,0,room,true,true,true,false).ready);
    Lobby leader,guest;
    State h=sample,g=sample;
    h.control=leader.update(100,0,room,true,false,false);
    assert(h.control.ready && !h.control.runners);
    room[0].update(h,1,100);
    g.control=guest.update(110,1,room,true,true,false);
    assert(g.control.ready && !g.control.runners);
    room[1].update(g,2,110);
    h.control=leader.update(120,0,room,false,true,false);
    assert(h.control.runners==3 && h.control.elapsed==-3000);
    StartGate gate;
    int applications=0;
    auto checkStart=[&](DWORD now) {
        Segment setup{2,5,0,0};
        setup.settings.health=57;
        gate.update(now,h.control.epoch,leader.elapsedAt(now),(leader.participants()&1)!=0,
            h.control.ready!=0,true,setup,true,[&](Conditions c) {
                ++applications;
                return c.health==57;
            });
    };
    checkStart(120);
    assert(gate.frozen(120));
    room[0].update(h,3,150);
    g.control=guest.update(160,1,room,false,false,false);
    assert(!g.control.runners && strstr(guest.label(),"START IN 3"));
    g.control=guest.update(250,1,room,true,false,false);
    room[1].update(g,4,270);
    const auto oldEpoch=h.control.epoch;
    h.control=leader.update(280,0,room,false,false,false);
    assert(!h.control.runners && !h.control.ready && h.control.epoch!=oldEpoch);
    checkStart(280);
    assert(!gate.frozen(280) && !applications);
    room[0].update(h,5,280);
    g.control=guest.update(300,1,room,true,false,false);
    room[1].update(g,6,300);
    h.control=leader.update(350,0,room,true,true,false);
    assert(h.control.runners==3);
    checkStart(350);
    assert(gate.frozen(3349));
    room[0].update(h,7,350);
    g.control=guest.update(365,1,room,false,false,false);
    assert(g.control.countdownAck);
    room[1].update(g,7,3100);
    h.control=leader.update(3400,0,room,false,false,false);
    assert(h.control.elapsed==50);
    checkStart(3400);
    assert(!gate.frozen(3400) && applications==1);
    checkStart(5900);
    assert(applications==1);
    room[0].update(h,8,3410);
    guest.update(3460,1,room,false,true,true);
    assert(strstr(guest.label(),"00:00.110"));
    assert(leader.update(5900,0,room,false,false,false).elapsed==2550);
    assert(!leader.update(6000,0,room,false,false,true).runners);
    // A long Escape pause must not restart the guest's monotonic clock.
    assert(guest.update(16000,1,room,false,false,false).epoch);
    assert(guest.inRace() && guest.elapsedAt(16000)==12650);
    room[0].update({},9,16001);
    assert(!guest.update(16001,1,room,false,false,false).epoch);
    Session host;
    Mirror mirror;
    assert(mirror.open(host));
    sample.holding=0;
    sample.control.segment={42,64,0,0};
    sample.entering=1;
    sample.target=sample.actor;
    sample.target.vehicle=1;
    sample.target.model=481;
    for (DWORD now=100;now<600;now+=50)
    {
        host.poll(now);
        host.sendState(now,sample);
        mirror.frame(now,sample);
        Sleep(5);
    }
    host.poll(600);
    assert(host.tracks[1].active(600));
    assert(!host.tracks[1].current.control.segment.first);
    assert(host.tracks[1].current.actor.position.x==9);
    assert(host.tracks[1].current.target.position.x==9);
    // Both sides time out during the load, with no pending host packet.
    sample.control.epoch=42;
    for (DWORD now=5600;now<6000;now+=50)
    {
        host.poll(now);
        host.sendState(now,sample);
        mirror.frame(now,sample);
        Sleep(5);
    }
    host.poll(6000);
    assert(host.tracks[1].active(6000));
    assert(host.tracks[1].current.control.epoch==42 && host.tracks[1].current.control.ready);
    mirror.close();
    host.close();
}
