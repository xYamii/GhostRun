#pragma once
#include "Models.h"
#include "Lan.h"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace modeltest
{
using namespace ghost;
struct Fixture
{
    BYTE entity[32]{}, clump[16]{2}, atomic[72]{1,0,4}, geo[96]{}, morph[28]{};
    BYTE frame[144]{}, hierarchy[12]{};
    Position vertices[3]{{0,0,0},{1,0,0},{0,1,0}};
    Face face{0,1,2,0};
    RwTransform world{{1,0,0},0,{0,1,0},0,{0,0,1},0,{100,200,11},0};
    RwTransform bind{{1,0,0},0,{0,1,0},0,{0,0,1},0,{},0};
    float weights[3][4]{{1},{1},{1}};
    BYTE indices[3][4]{};
    Sample sample{};

    Fixture()
    {
        auto put = [](BYTE* dest, uintptr_t value) { memcpy(dest,&value,4); };
        put(entity+24,uintptr_t(clump));
        put(clump+8,uintptr_t(atomic+64));
        put(atomic+4,uintptr_t(frame));
        put(atomic+24,uintptr_t(geo));
        put(atomic+60,uintptr_t(clump));
        put(atomic+64,uintptr_t(clump+8));
        put(geo+16,1);
        put(geo+20,3);
        put(geo+44,uintptr_t(&face));
        put(geo+92,uintptr_t(morph));
        put(morph+20,uintptr_t(vertices));
        put(hierarchy+4,1);
        put(hierarchy+8,uintptr_t(&world));
        memcpy(frame+80,&world,sizeof(world));
        sample.position={100,200,10};
        sample.right={1,0,0};
        sample.forward={0,1,0};
        sample.up={0,0,1};
    }
};

inline Fixture* live;
inline uintptr_t get(uintptr_t fn,uintptr_t)
{
    switch (fn)
    {
    case 0x7C7550: return uintptr_t(live);
    case 0x7C7540: return uintptr_t(live->hierarchy);
    case 0x7C77E0: return 1;
    case 0x7C77F0: return uintptr_t(live->weights);
    case 0x7C7800: return uintptr_t(live->indices);
    case 0x7C7810: return uintptr_t(&live->bind);
    default: assert(false); return 0;
    }
}

// A loaded vehicle model's template clump: frames are composed from their
// modelling matrices up to the clump's root; hidden (damaged) atomics are skipped.
inline void runTemplate()
{
    auto put = [](BYTE* dest, uintptr_t value) { memcpy(dest,&value,4); };
    BYTE clump[16]{2}, shown[72]{1,0,4}, hidden[72]{1,0,0}, geo[96]{}, morph[28]{};
    BYTE root[176]{}, body[176]{}, part[176]{};
    Position vertices[3]{{1,0,0},{0,0,0},{0,1,0}};
    Face face{0,1,2,0};
    const RwTransform identity{{1,0,0},0,{0,1,0},0,{0,0,1},0,{},0};
    const RwTransform raise{{1,0,0},0,{0,1,0},0,{0,0,1},0,{0,0,1},0};
    const RwTransform turn{{0,1,0},0,{-1,0,0},0,{0,0,1},0,{1,0,0},0};   // 90 degrees about Z
    memcpy(root+16,&identity,64);
    memcpy(body+16,&raise,64);
    memcpy(part+16,&turn,64);
    put(body+4,uintptr_t(root));
    put(part+4,uintptr_t(body));
    put(clump+4,uintptr_t(root));
    put(clump+8,uintptr_t(shown+64));
    for (BYTE* atomic:{shown,hidden})
    {
        put(atomic+4,uintptr_t(part));
        put(atomic+24,uintptr_t(geo));
        put(atomic+60,uintptr_t(clump));
    }
    put(shown+64,uintptr_t(hidden+64));
    put(hidden+64,uintptr_t(clump+8));
    put(geo+16,1);
    put(geo+20,3);
    put(geo+44,uintptr_t(&face));
    put(geo+92,uintptr_t(morph));
    put(morph+20,uintptr_t(vertices));
    Models models(get);
    const auto mesh=models.captureModel(uintptr_t(clump),411);
    assert(mesh && models.findMesh(true,411,0)==mesh && models.captureModel(uintptr_t(clump),411)==mesh);
    Sample car{};
    car.riding=true;
    car.model=411;
    car.mesh=mesh;
    const Transform *a{}, *b{};
    const auto m=models.resolve(car,a,b);
    // Only the shown atomic: one face. (1,0,0) turns to (0,1,0), then +X, then +Z.
    assert(m && m->faces.size()==1 && m->vertices.size()==3);
    const auto v=m->vertices[0];
    assert(std::fabs(v.x-1)<1e-5f && std::fabs(v.y-1)<1e-5f && std::fabs(v.z-1)<1e-5f);
    // A frame outside the clump's hierarchy is rejected rather than misplaced.
    put(part+4,0);
    Models other(get);
    assert(!other.captureModel(uintptr_t(clump),411));
    // Not a clump: nothing is read further.
    clump[0]=1;
    assert(!other.captureModel(uintptr_t(clump),412));
    puts("Vehicle model templates: frame chain, hidden parts and bad hierarchies passed");
}

inline void runCompanions()
{
    Fixture player,vehicle,pack;
    live=&player;
    BYTE ped[0x790]{},ai[24]{},task[0x44]{};
    auto put=[](BYTE* dest,uintptr_t value){ memcpy(dest,&value,4); };
    const uintptr_t person=uintptr_t(ped),bike=uintptr_t(vehicle.entity),slot=uintptr_t(&person);
    put(ped+0x18,uintptr_t(player.clump));
    put(ped+0x58C,bike);
    ped[0x46D]=1;
    memcpy(ped+4,&player.sample.position,sizeof(Position));
    Sample primary=vehicle.sample,other{};
    primary.riding=true;
    primary.model=481;
    Models local(get),network(get);
    local.capturePair(bike,primary,other,slot);
    assert(primary.mesh && other.mesh && !other.riding && other.mesh!=primary.mesh);
    static Replay take;
    take.record(0,primary,other);
    player.world.t.z+=.5f;
    local.capturePair(bike,primary,other,slot);
    take.capture(50,primary,other);
    take.capture(100,player.sample);
    take.play(1000);
    Sample a{},b{};
    assert(take.pose(1025,0,a,&b) && a.model==481 && b.mesh==other.mesh && b.blend==.5f);
    const Transform *first{},*second{};
    assert(local.resolve(b,first,second) && first->t.z==1 && second->t.z==1.5f);
    assert(take.pose(1100,0,a,&b) && !a.riding && !b.mesh && !b.riding);
    share::Bytes bytes;
    share::Reference ref;
    assert(share::encode(take,bytes) && ref.decode(bytes.data(),DWORD(bytes.size())));
    assert(ref.pose(25,0,a) && a.riding && a.model==481);

    lan::State packet{};
    for (WORD id : {WORD(481),WORD(509),WORD(510),WORD(522),WORD(471)})
    {
        primary.model=id;
        network.beginLiveFrame();
        lan::capturePose(network,packet,bike,primary,slot);
        assert(lan::valid(packet) && packet.count==1 && !packet.actor.vehicle &&
            packet.entering && packet.target.vehicle && packet.target.model==id);
    }
    assert(!companion(bike+1,primary,other,slot));
    ped[0x46D]=0;
    assert(!companion(bike,primary,other,slot));
    for (WORD id : {WORD(411),WORD(441)})
    {
        primary.model=id;
        lan::capturePose(network,packet,bike,primary,slot);
        assert(lan::valid(packet) && packet.actor.vehicle && !packet.count && !packet.hasTarget());
    }

    primary=player.sample;
    put(ped+0x47C,uintptr_t(ai));
    put(ai+16,uintptr_t(task));
    put(task,0x8705C4);
    put(task+0x40,uintptr_t(pack.clump));
    put(pack.clump+4,uintptr_t(pack.frame));
    memcpy(pack.frame+16,&pack.world,sizeof(pack.world));
    local.capturePair(person,primary,other,slot);
    assert(primary.mesh && other.mesh && other.model==jetpackModel && other.position.z==11);
    take.record(0,primary,other);
    network.beginLiveFrame();
    lan::capturePose(network,packet,person,primary,slot);
    assert(lan::valid(packet) && !packet.entering && packet.hasTarget() && packet.count==1 &&
        packet.target.model==jetpackModel && network.findMesh(true,jetpackModel,0));
    lan::Track peer;
    peer.update(packet,1,100);
    primary.position.x+=1;
    pack.world.t.x+=1;
    memcpy(pack.frame+16,&pack.world,sizeof(pack.world));
    local.capturePair(person,primary,other,slot);
    take.capture(50,primary,other);
    lan::capturePose(network,packet,person,primary,slot);
    peer.update(packet,2,150);
    assert(peer.pose(175,true).position.x==100.5f && peer.pose(175).position.x==100.5f);
    lan::SaProtocol::offsetDemo(packet);
    assert(lan::valid(packet) && packet.target.position.x==105);
    auto bad=packet;
    bad.target.area=1;
    assert(!lan::valid(bad));
    bad=packet;
    bad.target.up={};
    assert(!lan::valid(bad));
    bad=packet;
    bad.target.position.x+=4;
    assert(!lan::valid(bad));
    bad=packet;
    bad.actor=packet.target;
    assert(!lan::valid(bad));
    task[8]=1;
    local.capturePair(person,primary,other,slot);
    assert(!other.mesh && !other.riding);
    take.capture(100,primary,other);
    take.play(1000);
    assert(take.pose(1025,0,a,&b) && b.model==jetpackModel && b.position.x==100.5f);
    assert(take.pose(1100,0,a,&b) && !b.riding && !b.mesh);
    lan::capturePose(network,packet,person,primary,slot);
    assert(lan::valid(packet) && packet.count && !packet.hasTarget());
    task[8]=0;
    put(task+0x40,0);
    assert(!companion(person,primary,other,slot));
    live=nullptr;
    puts("Bike riders and jetpacks: model capture, replay, network poses and detach passed");
}

inline void run()
{
    Models models(get);
    Sample ped{},car{};
    {
        Fixture f;
        live=&f;
        ped=f.sample;
        f.face.b=3;
        models.capture(uintptr_t(f.entity),ped);
        assert(!ped.mesh);
        f.face.b=1;
        f.indices[0][0]=1;
        models.capture(uintptr_t(f.entity),ped);
        assert(!ped.mesh);
        f.indices[0][0]=0;
        models.capture(uintptr_t(f.entity),ped);
        assert(ped.mesh);
        car=f.sample;
        car.riding=true;
        car.model=481;
        models.capture(uintptr_t(f.entity),car);
        assert(car.mesh && car.mesh!=ped.mesh);
        f.world.t.z+=2;
        Sample next=f.sample;
        models.capture(uintptr_t(f.entity),next);
        assert(next.mesh==ped.mesh && next.palette!=ped.palette);
        ped.nextPalette=next.palette;
        ped.blend=.5f;
        live=nullptr;
    }
    const Transform *a{}, *b{};
    auto m=models.resolve(ped,a,b);
    assert(m && m->faces.size()==1 && a && b);
    assert(deform(*m,1,a).z==1 && deform(*m,1,b).z==3);
    auto vehicle=models.resolve(car,a,b);
    assert(vehicle && vehicle->vertices[1].x==1 && vehicle->vertices[1].z==1);
    models.reset();
    assert(!models.resolve(ped,a,b) && !models.resolve(car,a,b));
    runTemplate();
    runCompanions();
}
}
