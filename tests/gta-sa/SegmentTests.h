#pragma once
#include "Pack.h"
#include "Menu.h"
#include <cassert>
#include <string>
#include <iostream>
#include <filesystem>
#include <fstream>

inline void testOrderMenu()
{
    using namespace ghost;
    using M=SegmentMenu;
    M host;
    MainMenu ui;
    MenuContext context{};
    DWORD now=1000;
    // Physical keys through the full F6 fallback menu.
    auto key=[&](unsigned k) {
        now+=1000;
        host.update(ui.update(k&~unsigned(KeyShift),k,now,context,host),0,false,{});
        assert(host.draft.valid());
    };
    key(KeyMenu);
    assert(ui.page==MainMenu::Main && ui.focused()==MainMenu::Join);
    for (int i=0;i<3;++i) key(KeyDown);
    assert(ui.focused()==MainMenu::SetupItem);
    key(KeyEnter);
    assert(ui.page==MainMenu::Setup && host.visible && host.field==1);
    key(KeyDown);
    key(KeyDown);
    assert(host.field==M::orderField);
    key(KeyEnter);
    assert(host.editingOrder && !host.draft.order.count);
    key(KeyDown);
    key(KeyDelete);
    assert((host.draft.order==StoryOrder{3,{2,4,5}}));
    key(KeyEnter);
    assert(ui.grabbed);
    key(KeyDown);
    key(KeyEnter);
    assert(!ui.grabbed);
    assert((host.draft.order==StoryOrder{3,{2,5,4}}) && strstr(host.orderWarning(),"prerequisites"));
    key(KeyInsert);
    assert((host.draft.order==StoryOrder{4,{2,5,4,6}}));
    key(KeyLeft);
    assert((host.draft.order==StoryOrder{4,{2,5,4,3}}));
    key(KeyBack);
    assert(!host.editingOrder && host.visible && host.field==M::orderField);
    key(KeyDelete);
    assert(!host.draft.order.count);
    host.draft={46,47,0,Story};
    key(KeyEnter);
    assert(host.editingOrder);
    key(KeyInsert);
    // 46-47 holds the Jizzy cutscene step; Insert adds Jizzy after it.
    assert((host.draft.order==StoryOrder{2,{47,48}}) && host.step==1);
    key(KeyLeft);
    assert(host.draft.order.ids[1]==45 && strstr(host.orderWarning(),"already"));
    for (unsigned i=2;i<missionCount;++i) key(KeyInsert);
    const auto full=host.draft;
    assert(full.order.count==missionCount);
    key(KeyInsert);
    key(KeyRight|KeyShift);
    assert(host.draft==full);
    key(KeyUp|KeyShift);
    assert(host.step==int(missionCount)-11);
    host.update(M::Remove,0,true,{});
    assert(host.draft==full);
    key(KeyBack);
    key(KeyUp);
    key(KeyUp);
    assert(host.field==0);
    key(KeyRight);
    key(KeyRight);
    assert(host.draft.activity==Taxi && !host.draft.order.count);
    key(KeyDown);
    key(KeyDown);
    assert(host.field!=M::orderField);
    key(KeyBack);
    assert(ui.page==MainMenu::Main && !host.visible && !host.editingOrder);
    key(KeyMenu);
    assert(!ui.open());

    M guest;
    guest.update(M::Menu,1,false,full);
    guest.update(M::Order,1,false,full);
    guest.update(M::Down|M::Fast,1,false,full);
    guest.update(M::Remove|M::Ctrl,1,false,full);
    guest.update(M::Right,1,false,full);
    assert(guest.step==10 && guest.editingOrder && guest.draft==full);
    auto changed=full;
    std::swap(changed.order.ids[0],changed.order.ids[1]);
    guest.confirmed=true;
    guest.update(0,1,false,changed);
    assert(!guest.confirmed && !guest.editingOrder && guest.selected==changed);
    puts("Story order editor and guest review passed");
}

inline void testSegments()
{
    testOrderMenu();
    using namespace ghost;
    using namespace ghost::saves;
    SegmentMenu menu;
    Transfer transfer;
    menu.update(SegmentMenu::Menu,-1,false,{});
    assert(menu.visible && menu.draft.first==2 && menu.draft.last==5);
    menu.update(SegmentMenu::Right|SegmentMenu::Fast,0,false,{});
    assert(menu.draft.first==12 && menu.draft.last==12);
    menu.update(SegmentMenu::Down|SegmentMenu::Left,0,false,{});
    assert(menu.draft.first==11 && menu.draft.last==11);
    Segment remote{42,64,1,0};
    menu.update(SegmentMenu::Menu,1,false,remote);
    menu.update(SegmentMenu::Left,1,false,remote);
    assert(menu.draft==remote && menu.guest);
    menu.confirmed=true;
    remote.settings.items=presets[3].items;
    menu.update(SegmentMenu::Right,1,false,remote);
    assert(!menu.confirmed && menu.selected==remote && menu.draft==remote);
    menu.confirmed=true;
    ++remote.settings.items[2].ammo;
    menu.update(SegmentMenu::Left|SegmentMenu::Ctrl,1,false,remote);
    assert(!menu.confirmed && menu.draft==remote);
    assert(!menu.apply(0,transfer));
    menu.update(0,1,true,remote);
    assert(!menu.apply(SegmentMenu::Apply,transfer));
    const Segment invalid{109,2,0,0};
    assert(!invalid.valid());
    SegmentMenu host;
    host.update(SegmentMenu::Menu,0,false,{});
    host.update(SegmentMenu::Up,0,false,{});
    host.update(SegmentMenu::Up|SegmentMenu::Right,0,false,{});
    assert(host.field==SegmentMenu::sourceField && host.draft.source==1);
    assert(!host.apply(SegmentMenu::Apply,transfer) && !transfer.block);
    host.update(SegmentMenu::Down|SegmentMenu::Right,0,false,{});
    host.update(SegmentMenu::Right,0,false,{});
    assert(host.draft==Segment::fresh(Taxi) && !host.draft.source && host.draft.valid());
    host.update(SegmentMenu::Down|SegmentMenu::Left|SegmentMenu::Fast,0,false,{});
    assert(host.field==2 && host.draft.last==40 && host.draft.valid());
    host.update(SegmentMenu::Up|SegmentMenu::Right,0,false,{});
    assert(host.field==0 && host.draft==Segment::fresh(Vigilante));
    host.update(SegmentMenu::Right,0,false,{});
    host.update(SegmentMenu::Right,0,false,{});
    assert(host.draft.activity==Trucking && host.draft.source==1);
    host.draft.source=8;
    assert(!host.draft.valid());

    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path() / ("GhostRun-Test-"+std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(root));
    auto slot=root / "GTASAsf8.b";
    auto file=root / "V1.grpack";
    auto replay=root / "replay.rep";
    auto stage=[&](const wchar_t* path,const wchar_t* target,const Segment& plan) {
        share::Publication files;
        const auto result=packs::prepareV1(path,plan,files);
        if (result!=Result::Loaded) return result;
        assert(bool(files.offer.native)==bool(v1Replay(plan.first)));
        return files.install(target,plan,replay.c_str());
    };
    auto source=root / "GTASAsf7.b";
    auto stamp=root / "GTASAsf8.b.grstamp";
    auto custom=std::make_unique<Block>();
    auto buffer=std::make_unique<Block>();
    SaveHash id{},read{};
    auto prepare=[&](BYTE marker) {
        memcpy(custom->data(),"BLOCK",5);
        (*custom)[42]=marker;
        DWORD total='B'+'L'+'O'+'C'+'K'+marker;
        memcpy(custom->data()+size-4,&total,4);
        assert(validSave(*custom) && digest(*custom,id));
    };
    prepare(42);
    { std::ofstream out(source,std::ios::binary); out.write(reinterpret_cast<char*>(custom->data()),size); }
    assert(readSource(source.c_str(),*buffer,read) && id==read && *buffer==*custom);
    (*buffer)[7]^=1;
    assert(!validSave(*buffer) && commit(slot.c_str(),*buffer,&id)==Result::Corrupt);
    assert(!fs::exists(slot));
    Segment timed{2,3,0,Trucking};
    timed.source=7;
    assert(stageCustom(slot.c_str(),timed,true,transfer)==Result::Unavailable);
    assert(stageCustom(slot.c_str(),timed,false,transfer)==Result::Loaded);
    assert(timed.hash==id && transfer.verified && *transfer.block==*custom);
    assert(fs::exists(stamp));
    prepare(43);
    assert(commit(slot.c_str(),*custom,&id)==Result::Loaded);
    bool backedUp=false;
    for (const auto& entry:fs::directory_iterator(root))
        if (entry.path().extension()==".grbak")
            backedUp=readSource(entry.path().c_str(),*buffer,read) && read==timed.hash;
    assert(backedUp);
    assert(readSource(slot.c_str(),*buffer,read) && id==read);
    assert(readSource(source.c_str(),*buffer,read) && id!=read && (*buffer)[42]==42);
    fs::copy_file(source,slot,fs::copy_options::overwrite_existing);
    assert(commit(slot.c_str(),*custom,&id)==Result::Protected);
    assert(readSource(slot.c_str(),*buffer,read) && (*buffer)[42]==42);
    fs::resize_file(source,123);
    assert(!readSource(source.c_str(),*buffer,read));
    assert(stageCustom(slot.c_str(),timed,false,transfer)==Result::Corrupt);
    fs::remove(slot);
    assert(stageCustom(slot.c_str(),timed,true,transfer)==Result::Loaded);
    assert(readSource(slot.c_str(),*buffer,read) && read==timed.hash);
    fs::remove(source);
    fs::remove(stamp);
    fs::remove(slot);
    assert(stage(file.c_str(),slot.c_str(),remote)==Result::Missing);
    if (fs::exists(packs::v1Name))
    {
        fs::copy_file(packs::v1Name,file);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        assert(!fs::exists(replay));
        assert(fs::file_size(slot)==size);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        Segment other{2,5,0,0};
        const auto swapped=stage(file.c_str(),slot.c_str(),other);
        if (swapped!=Result::Loaded) std::cerr<<"Slot swap error "<<int(swapped)<<" / "<<GetLastError()<<std::endl;
        assert(swapped==Result::Loaded);
        share::Bytes native;
        assert(share::readNative(replay.c_str(),native) && native.size()==100008);
        LoadCheck check;
        auto data=std::make_unique<Block>();
        auto verify=[&](Segment plan,const char* path,bool success,bool shortRead) {
            std::ifstream input(slot,std::ios::binary);
            check.begin(path);
            for (DWORD offset=0;offset<3*51200;offset+=51200)
            {
                assert(input.read(reinterpret_cast<char*>(data->data()),51200));
                check.observe(&input,data->data(),51200,offset,size);
            }
            check.beforeClose(&input,[&](void* stream,BYTE* dest,DWORD remaining) {
                assert(stream==&input && remaining==size-3*51200);
                input.read(reinterpret_cast<char*>(dest),remaining-int(shortRead));
                return DWORD(input.gcount());
            });
            return check.finish(success,plan);
        };
        assert(verify(other,"redirected/GTASAsf8.b",true,false));
        assert(!verify(other,"GTASAsf1.b",true,false));
        assert(!verify(other,"GTASAsf8.b",false,false));
        assert(!verify(other,"GTASAsf8.b",true,true));
        assert(!verify(remote,"GTASAsf8.b",true,false));
        auto own=other;
        own.source=7;
        own.hash=id;
        assert(commit(slot.c_str(),*custom,&id)==Result::Loaded);
        assert(verify(own,"GTASAsf8.b",true,false));
        own.hash[0]^=1;
        assert(!verify(own,"GTASAsf8.b",true,false));
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Loaded);
        assert(verify(other,"GTASAsf8.b",true,false));
        fs::remove(stamp);
        check.begin("folder\\gtasasf8.B");
        assert(check.active());
        check.observe(&check,data->data(),51200,0,size);
        check.observe(&check,data->data(),51200,0,size);
        assert(!check.active());
        check.begin("GTASAsf8.b");
        check.observe(&check,data->data(),size,0,size+1);
        assert(!check.active());
        check.begin("GTASAsf8.b");
        check.observe(&check,data->data(),size+1,0,size);
        assert(!check.active());
        { std::fstream f(slot,std::ios::binary|std::ios::in|std::ios::out); f.put('X'); }
        assert(!verify(other,"GTASAsf8.b",true,false));
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Protected);
        assert(std::ifstream(slot).get()=='X');
        // Corrupt the first replay without touching the index or Satchel data.
        { std::fstream f(file,std::ios::binary|std::ios::in|std::ios::out);
          f.seekp(sizeof(packs::Header)+std::size(checkpoints)*sizeof(packs::Record)+size);
          f.put('X'); }
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Corrupt);
        // The selected Satchel block is intact but the Main pack differs.
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Corrupt);
        assert(std::ifstream(slot).get()=='X');
        fs::remove(file);
        fs::remove(replay);
        fs::remove(slot);
        puts("Save pack and slot protection passed");
    }
    for (const auto& entry:fs::directory_iterator(root))
        if (entry.path().extension()==".grbak") fs::remove(entry.path());
    fs::remove(root);
}
