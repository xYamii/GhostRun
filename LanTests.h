#pragma once
#include "Lobby.h"
#include <cassert>
#include <limits>

inline void testLan()
{
    using namespace ghost;
    using namespace ghost::lan;
    Config config{};
    config.host.s_addr=htonl(INADDR_LOOPBACK);
    config.port=31000+GetCurrentProcessId()%20000;
    State sample{};
    sample.actor.right.x=sample.actor.forward.y=sample.actor.up.z=1;
    sample.actor.area=6;
    assert(valid(sample));
    State bad=sample;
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
        sample.control.segment={42,64,1,0};
        sample.control.segment.settings.time=181;
        sample.weather={1,9,1234};
        peers[0].sendState(now,sample);
        sample.control.segment={};
        sample.weather={};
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
            if (i && !j) assert(track.current.control.segment.settings.time==181 && track.current.weather.to==9);
            assert(!track.active(2300));
        }
        peers[i].close();
    }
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
    h.control=leader.update(100,0,room,true,true,false);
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
        setup.settings.time=181;
        gate.update(now,h.control.epoch,leader.elapsedAt(now),(leader.participants()&1)!=0,
            h.control.ready!=0,true,setup,true,[&](Conditions c) {
                ++applications;
                return c.time==181;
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
    room[1].update(g,7,3100);
    h.control=leader.update(3400,0,room,false,false,false);
    assert(h.control.elapsed==50);
    checkStart(3400);
    assert(!gate.frozen(3400) && applications==1);
    checkStart(5900);
    assert(applications==1);
    room[0].update(h,8,3410);
    guest.update(3460,1,room,false,true,true);
    assert(strstr(guest.label(),"00:00.100"));
    assert(leader.update(5900,0,room,false,false,false).elapsed==2550);
    assert(!leader.update(6000,0,room,false,false,true).runners);
    // A long Escape pause must not restart the guest's monotonic clock.
    assert(guest.update(16000,1,room,false,false,false).epoch);
    assert(guest.inRace() && guest.elapsedAt(16000)==12640);
    room[0].update({},9,16001);
    assert(!guest.update(16001,1,room,false,false,false).epoch);
    Session host;
    Mirror mirror;
    assert(mirror.open(host));
    sample.holding=0;
    sample.control.segment={42,64,1,0};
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
    mirror.close();
    host.close();
}
