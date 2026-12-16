#pragma once
#include "Segment.h"
#include <cassert>
#include <string>
#include <iostream>
#include <filesystem>
#include <fstream>

inline void testSegments()
{
    using namespace ghost;
    using namespace ghost::saves;
    SegmentMenu menu;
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
    assert(!menu.apply(nullptr,0));
    menu.update(0,1,true,remote);
    assert(!menu.apply(nullptr,SegmentMenu::Apply));
    const Segment invalid{109,2,0,0};
    assert(!invalid.valid());

    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path() / ("GhostRun-Test-"+std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(root));
    auto slot=root / "slot.b";
    auto file=root / "pack.v1";
    assert(stage(file.c_str(),slot.c_str(),remote)==Result::Missing);
    if (fs::exists("GhostRunSA.v1"))
    {
        fs::copy_file("GhostRunSA.v1",file);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        assert(fs::file_size(slot)==size);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        Segment other{2,5,0,0};
        const auto swapped=stage(file.c_str(),slot.c_str(),other);
        if (swapped!=Result::Loaded) std::cerr<<"Slot swap error "<<int(swapped)<<" / "<<GetLastError()<<std::endl;
        assert(swapped==Result::Loaded);
        assert(matchesCheckpoint(slot.c_str(),other));
        assert(!matchesCheckpoint(slot.c_str(),remote));
        { std::fstream f(slot,std::ios::binary|std::ios::in|std::ios::out); f.put('X'); }
        assert(!matchesCheckpoint(slot.c_str(),other));
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Protected);
        assert(std::ifstream(slot).get()=='X');
        { std::fstream f(file,std::ios::binary|std::ios::in|std::ios::out); f.put('X'); }
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Corrupt);
        assert(std::ifstream(slot).get()=='X');
        fs::remove(file);
        fs::remove(slot);
        puts("Save pack and slot protection passed");
    }
    fs::remove(root);
}
