#pragma once
#include "Start.h"
#include <cassert>

inline void testStart()
{
    using namespace ghost;
    for (int i=0;i<int(std::size(presets));++i)
    {
        assert(validLoadout(presets[i].items));
        assert(presetIndex(presets[i].items)==i);
    }
    Conditions loadout{};
    loadout.change(8,-1,false);
    assert(loadout.custom() && loadout.items==presets[6].items);
    loadout.change(8,1,false);
    assert(!loadout.custom());
    int total=0;
    for (int row=9;row<SegmentMenu::sourceField;++row)
    {
        auto& item=loadout.items[row-9];
        loadout.change(row,1,true);
        assert(!item.type && !item.ammo);
        while (true)
        {
            loadout.change(row,1,false);
            assert(loadout.valid());
            if (!item.type) break;
            auto initial=item;
            assert(++total<=int(std::size(weapons)));
            loadout.change(row,1,true);
            loadout.change(row,1,false,true);
            loadout.change(row,1,true,true);
            if (!loadoutSlots[row-9].ammo)
            {
                assert(item.ammo==1);
                item.ammo=2;
                assert(!loadout.valid());
                item=initial;
                continue;
            }
            assert(item.ammo==initial.ammo+111 && presetIndex(loadout.items)==-1);
            for (int i=0;i<10;++i) loadout.change(row,1,true,true);
            assert(item.ammo==999);
            for (int i=0;i<10;++i) loadout.change(row,-1,true,true);
            assert(item.ammo==1);
        }
        loadout.change(row,-1,false);
        assert(item.type);
        loadout.change(row,1,false);
        assert(!item.type);
    }
    assert(total==int(std::size(weapons)));
    Segment plan{2,5,0,0};
    auto& c=plan.settings;
    assert(!c.custom());
    // The old clock and weather fields still do nothing.
    for (int f=3;f<=5;++f) c.change(f,1,true);
    assert(!c.custom());
    c.change(6,-1,false);
    c.change(7,1,false);
    assert(c.health==100 && c.armour==1 && c.custom());
    assert(plan.valid());
    Segment bad=plan;
    bad.settings.reserved=1;
    assert(!bad.valid());
    bad=plan;
    bad.settings.items.back()={22,1};
    assert(!bad.valid());

    StartGrid grid;
    grid.begin(100,plan);
    assert(grid.pending() && !grid.held());
    assert(!grid.update(120,plan,true,true));
    assert(!grid.update(140,plan,true,false));
    assert(!grid.update(1400,plan,true,false));
    assert(!grid.update(1500,plan,true,true) && !grid.held());
    assert(grid.update(1520,plan,true,true) && grid.held() && !grid.pending());
    assert(!grid.update(1550,plan,true,true) && grid.held());
    assert(!grid.expired(4549) && grid.expired(4550));
    assert(!grid.update(4550,plan,true,true) && !grid.held());
    grid.begin(0xfffffff0,plan);
    assert(!grid.expired(500) && grid.expired(15000));
    assert(!grid.update(15000,plan,true,true) && !grid.pending());
    grid.begin(16000,plan);
    assert(!grid.update(16010,{},true,true) && !grid.pending());
    grid.begin(16100,plan);
    assert(!grid.update(16110,plan,false,true) && !grid.pending());
    WORD flags=4,savedFlags=0x8008;
    BYTE menuActive=0;
    blockMovement(true,flags,menuActive,savedFlags,[&]{assert(flags==0x8004); flags=0x8002;});
    assert(flags==2 && savedFlags==0x8008);
    // Load game, open F6, press Escape, then resume. Model the frontend
    // copying the pad word mid-update, including any existing game locks.
    for (WORD initial : {WORD(0),WORD(4),WORD(0x8000)})
    {
        flags=initial;
        blockMovement(true,flags,menuActive,savedFlags,[&]{
            assert(flags==(initial|0x8000));
            menuActive=1;
            savedFlags=flags;
            flags=1;
        });
        assert(flags==1 && savedFlags==initial);
        blockMovement(true,flags,menuActive,savedFlags,[&]{
            assert(flags==1);
            menuActive=0;
            flags=savedFlags;
        });
        assert(flags==initial);
        blockMovement(false,flags,menuActive,savedFlags,[&]{assert(flags==initial);});
    }

    StartGate gate;
    int calls=0;
    auto apply=[&](Conditions settings){ assert(settings==c); ++calls; return true; };
    gate.update(100,1,-3000,true,true,true,plan,true,apply);
    assert(gate.frozen(100) && gate.frozen(3300) && !gate.frozen(4600));
    gate.update(800,1,-2300,true,false,true,plan,true,apply);
    assert(!gate.frozen(800) && !calls);
    gate.update(1000,2,-3000,true,true,true,plan,true,apply);
    gate.update(4000,2,0,true,true,true,plan,true,apply);
    assert(!gate.frozen(4000) && gate.applied() && calls==1);
    gate.update(4010,2,10,true,true,true,plan,true,apply);
    gate.update(50000,2,46000,true,true,true,plan,true,apply);
    assert(calls==1);
    gate.update(51000,3,-3000,true,true,false,plan,true,apply);
    assert(!gate.frozen(51000) && !gate.applied());
    gate.update(54000,3,0,false,true,true,plan,true,apply);
    assert(calls==1);
    gate.update(55000,4,-3000,true,true,true,plan,true,apply);
    gate.update(58000,4,0,true,true,true,plan,false,apply);
    assert(!gate.frozen(58000) && calls==1);
    gate.update(58200,4,200,true,true,true,plan,true,apply);
    assert(calls==2);
    gate.update(59000,5,-3000,true,true,true,plan,true,apply);
    gate.update(62000,5,0,true,true,true,{},true,apply);
    assert(calls==2 && gate.failed && !gate.frozen(62000));
    gate.update(63000,6,-3000,true,true,true,plan,true,apply);
    gate.update(67501,6,1501,true,true,true,plan,true,apply);
    assert(calls==2 && gate.failed && !gate.applied());
    BYTE code=0;
    pausedStep(true,code,[&]{assert(code==1);});
    assert(!code);
    code=1;
    pausedStep(true,code,[&]{assert(code==1);});
    assert(code);
    code=0;
    pausedStep(false,code,[&]{assert(!code);});

    // PreRender queues each visible searchlight again even on a held grid.
    DWORD lights=2;
    for (unsigned frame=0;frame<180;++frame)
    {
        worldStep(true,code,lights,[&]{assert(code && !lights);});
        assert(!code);
        lights+=1+frame%2;
        assert(lights<=2);
    }
    worldStep(false,code,lights,[&]{assert(!code && lights==2);});
    code=1;
    worldStep(true,code,lights,[&]{assert(code && !lights);});
    assert(code);
}
