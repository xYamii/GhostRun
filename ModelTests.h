#pragma once
#include "Models.h"
#include <cassert>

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
}
}
