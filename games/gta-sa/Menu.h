#pragma once
#include "Segment.h"
#include "core/ui/ActionMenu.h"

namespace ghost
{
struct GhostOpacity
{
    unsigned percent=100;
    void change(int direction)
    {
        percent=direction<0 ? (percent ? percent-10 : 100) : (percent==100 ? 0 : percent+10);
    }
    void load(const wchar_t* path)
    {
        const auto value=GetPrivateProfileIntW(L"Display",L"GhostOpacity",100,path);
        percent=value<=100 ? (value+5)/10*10 : 100;
    }
    bool save(const wchar_t* path) const
    {
        wchar_t value[4]{};
        swprintf_s(value,L"%u",percent);
        return WritePrivateProfileStringW(L"Display",L"GhostOpacity",value,path)!=0;
    }
    DWORD scale(DWORD color) const
    {
        return (color&0xFFFFFF) | (((color>>24)*percent/100)<<24);
    }
};

struct MenuText
{
    static constexpr const char* prepare="Prepare slot 8";
    static constexpr const char* share="Share my save + prepare slot 8";
    static constexpr const char* load="Done: load slot 8";
    static constexpr const char* downloadHint="Saves the host's game to slot 8. Trusted hosts only.";
    static constexpr const char* shareHint="Offers your save to the room and writes slot 8.";
    static constexpr const char* prepareHint="Writes the segment's save to slot 8 for loading.";
    static constexpr const char* loadHint="The host can start the prepared segment with F10.";
    static constexpr const char* readyHint="Wait for the segment to sync, then press F9.";
    static constexpr const char* detailsHint="Show health, armour, ammo and split diagnostics.";
    static constexpr const char* hudHint="Toggle the timer, standings and ghost tags.";
};
using MainMenu=ActionMenu<SegmentMenu,MenuText>;
}
