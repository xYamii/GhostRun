#include "LanTests.h"
#include "InviteTests.h"
#include "StartTests.h"
#include "MissionTests.h"
#include "SegmentTests.h"
#include "Race.h"
#include <cassert>
#include <windows.h>
#include <cstring>
#include "Telemetry.h"
#include "Replay.h"
#include "ReplayClothes.h"
#include "ModelTests.h"

int main()
{
    using namespace ghost;
    modeltest::run();
    testLan();
    testNames();
    testInviteCodes();
    testInviteRoom();
    testRadarMarkers();
    testStart();
    testMissions();
    testSegments();
    int desc = 17, packet = 42;
    auto copy = [](void* dst, const void* src) {
        *static_cast<int*>(dst) = *static_cast<const int*>(src);
    };
    restoreIfPresent(&desc, nullptr, copy);
    assert(desc == 17);
    restoreIfPresent(&desc, &packet, copy);
    assert(desc == 42);
    BYTE ped[0x590]{}, car[0x40]{}, matrix[0x40]{};
    uintptr_t info[0xB0/sizeof(uintptr_t)+1]{};
    auto& player=info[0];
    const auto slot = uintptr_t(info);
    Sample s{};
    assert(!sample(slot, s));
    player = uintptr_t(ped);
    const float hp = 90;
    memcpy(ped + 0x540, &hp, sizeof(hp));
    ped[0x2F] = 3;
    assert(sample(slot, s) && !s.riding && s.health == hp && s.area == 3);
    ped[0x46D] = 1;
    assert(!sample(slot, s));
    const uintptr_t vehicle = uintptr_t(car), coords = uintptr_t(matrix);
    memcpy(ped + 0x58C, &vehicle, sizeof(vehicle));
    memcpy(car + 0x14, &coords, sizeof(coords));
    const WORD model = 411;
    memcpy(car + 0x22, &model, sizeof(model));
    const Position pos{1, 2, 3};
    memcpy(matrix + 0x30, &pos, sizeof(pos));
    assert(sample(slot, s) && s.riding && s.model == 411 && s.position.z == 3);
    // Remote vehicles override CJ only while a valid RC is controlled.
    ped[0x46D]=0;
    info[0xB0/sizeof(uintptr_t)]=vehicle;
    car[0x36]=2;
    assert(sample(slot,s) && !s.riding);
    const float one=1.f;
    for (unsigned offset : {0,20,40}) memcpy(matrix+offset,&one,sizeof(one));
    for (WORD rc : {WORD(441),WORD(464),WORD(465),WORD(501),WORD(564),WORD(594)})
    {
        memcpy(car+0x22,&rc,sizeof(rc));
        uintptr_t live{};
        assert(sample(slot,s,&live) && live==vehicle && s.riding && s.model==rc && s.position.z==3);
        assert(lan::validPose(lan::encode(s)));
    }
    info[0xB0/sizeof(uintptr_t)]=0;
    assert(sample(slot,s) && !s.riding);
    memcpy(car+0x22,&model,sizeof(model));
    ped[0x46D]=1;
    assert(sample(slot,s) && s.riding && s.model==411);
    static Replay replay;
    {
        BYTE ai[24]{}, parent[12]{}, task[0x50]{};
        auto put = [](BYTE* dest, uintptr_t value) { memcpy(dest,&value,4); };
        put(ped+0x47C,uintptr_t(ai));
        put(ai+16,uintptr_t(parent));
        put(parent+8,uintptr_t(task));
        put(task+4,uintptr_t(parent));
        put(task,0x86EAAC);
        put(task+12,vehicle);
        car[0x36]=2;
        car[0x2F]=3;
        Sample foot{}, target{}, rider{}, second{};
        foot.area=3;
        assert(entryTarget(player,foot,target)==vehicle && target.model==411);
        task[0x3C]=1;
        assert(!entryTarget(player,foot,second));
        task[0x3C]=0;
        put(task,0x86EADC);
        assert(entryTarget(player,foot,second)==vehicle);
        assert(!entryTarget(player,s,second));
        car[0x2F]=0;
        assert(!entryTarget(player,foot,second));
        car[0x2F]=3;
        put(task+4,0);
        assert(!entryTarget(player,foot,second));
        target.mesh=2;
        replay.record(0,foot,target);
        target.position.x=3;
        replay.capture(50,foot,target);
        second.mesh=3;
        second.position.x=6;
        replay.capture(100,foot,second);
        replay.capture(150,foot);
        replay.capture(200,foot,target);
        target.position.x=5;
        replay.capture(250,target);
        replay.play(1000);
        assert(replay.pose(1025,3,rider,&second) && second.position.x==2 && !rider.riding);
        assert(replay.pose(1075,3,rider,&second) && second.position.x==3);
        assert(replay.pose(1100,3,rider,&second) && second.mesh==3);
        assert(replay.pose(1150,3,rider,&second) && !second.riding);
        assert(replay.pose(1225,3,rider,&second) && second.position.x==4);
        assert(replay.pose(1250,3,rider,&second) && rider.riding && !second.riding);
    }
    replay.record(100,s);
    s.position.x = 5;
    replay.capture(140,s);
    assert(!replay.duration());
    replay.capture(180,s);
    s.area = 6;
    s.position.x = 500;
    replay.capture(220,s);
    replay.capture(700,s);
    replay.play(1000);
    Sample pose{};
    assert(replay.pose(1040,3,pose) && pose.position.x == 3);
    assert(replay.pose(1100,3,pose) && pose.position.x == 5);
    assert(!replay.pose(1120,3,pose) && replay.pose(1120,6,pose));
    assert(!replay.pose(1400,6,pose));
    assert(replay.pose(1600,6,pose) && !replay.pose(1601,6,pose));
    assert(replay.mode == Replay::Idle);
    replay.record(0xFFFFFFF0,s);
    s.riding = false;
    s.model = 0;
    s.position.x = 505;
    replay.capture(34,s);
    replay.play(50);
    assert(replay.pose(75,6,pose) && pose.riding && pose.position.x == 500);
    assert(replay.pose(100,6,pose) && !pose.riding);
    replay.record(1000,s);
    replay.nativePlayback(1010);
    replay.nativePlayback(1020);
    assert(replay.duration() == 10 && replay.elapsed(1030) == 30);
    s.position.x = 508;
    replay.capture(1040,s);
    replay.play(2000);
    assert(replay.pose(2005,6,pose) && pose.position.x == 505);
    assert(replay.pose(2010,6,pose) && replay.pose(2039,6,pose) && pose.position.x == 505);
    assert(replay.pose(2040,6,pose) && pose.position.x == 508);
    s.mesh=3;
    s.palette=71;
    replay.record(3000,s);
    replay.nativePlayback(3050);
    replay.nativePlayback(7700);
    s.area=0;
    replay.capture(8000,s);
    replay.play(9000);
    assert(!replay.pose(13000,0,pose));
    assert(replay.pose(13999,6,pose) && pose.mesh==3 && pose.palette==71);
    assert(!replay.pose(14000,6,pose) && replay.pose(14000,0,pose));
    HMODULE plugin = LoadLibraryW(L"Release\\GhostRunSA.asi");
    assert(plugin);
    using Query = const Checkpoint* (__cdecl*)(int, int);
    auto query = reinterpret_cast<Query>(GetProcAddress(plugin, "GhostRunCheckpoint"));
    assert(query && !query(2, 42) && !query(0, -1));
    for (const auto& entry : checkpoints)
    {
        const auto* actual = query(entry.satchel, entry.number);
        assert(actual && std::strcmp(actual->sha256, entry.sha256) == 0);
    }
    FreeLibrary(plugin);
    assert(!lookup(false, 1) && !lookup(false, 100));
    for (int i = 2; i <= 99; ++i)
    {
        assert(lookup(false, i) && lookup(false,i)->number==i && !lookup(true, i));
        const auto* attachment=v1Replay(i);
        assert(attachment && attachment->first==(i<=7 ? 2 : i==8 ? 8 : i<=28 ? 9 : i<=35 ? 29 : 36));
    }

    Race race;
    int route[] = {11, 12};
    assert(!race.start(route, 0, 100));
    assert(race.start(route, 2, 100));
    assert(!race.enter(12, 100));
    assert(race.enter(11, 100));
    assert(!race.leave(11, true, 99));
    assert(race.leave(11, false, 200));
    assert(race.failedCount() == 1 && race.passedCount() == 0);
    assert(race.enter(11, 300));
    assert(race.leave(11, true, 400));
    assert(race.split(0) == 300 && race.elapsed(550) == 450);
    assert(!race.leave(11, true, 600));
    assert(race.enter(12, 700));
    assert(race.leave(12, true, 800));
    assert(race.phase() == Race::State::Finished && race.elapsed(900) == 700);
    assert(race.start(route, 1, 1000) && race.failedCount() == 0);
}
