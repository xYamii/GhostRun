#pragma once
#include "Segment.h"
#include "core/ui/ActionMenu.h"
#include <algorithm>
#include <cmath>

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

// Only the live panel and standings are transformed. Menu hit boxes,
// countdown, results and world-space name tags stay independent.
struct HudStyle
{
    enum Field { Size, Opacity, Background, Corner, Count };
    static constexpr DWORD panelFill=0xDB0D1621;
    inline static constexpr const wchar_t* keys[]{L"HudSize",L"HudOpacity",L"HudBackground",L"HudCorner"};
    inline static constexpr const char* labels[]{"HUD size","HUD opacity","Background","HUD position"};
    inline static constexpr const char* corners[]{"Top left","Top right","Bottom right","Bottom left"};
    inline static constexpr int minimum[]{80,20,0,0},maximum[]{200,100,100,3};
    int values[Count]{100,100,100,0};
    void change(int field,int direction)
    {
        int& v=values[field];
        v+=(direction<0 ? -1 : 1)*(field==Corner ? 1 : 10);
        if (v>maximum[field]) v=minimum[field];
        if (v<minimum[field]) v=maximum[field];
    }
    void load(const wchar_t* path)
    {
        for (int i=0;i<Count;++i)
        {
            const int v=int(GetPrivateProfileIntW(L"Display",keys[i],HudStyle{}.values[i],path));
            values[i]=v>=minimum[i] && v<=maximum[i] && (i==Corner || v%10==0) ? v : HudStyle{}.values[i];
        }
    }
    bool save(int field,const wchar_t* path) const
    {
        wchar_t value[4]{};
        swprintf_s(value,L"%d",values[field]);
        return WritePrivateProfileStringW(L"Display",keys[field],value,path)!=0;
    }
    DWORD color(DWORD c) const
    {
        const DWORD alpha=(c>>24)*values[Opacity]/100;
        return (c&0xFFFFFF) | ((c==panelFill ? alpha*values[Background]/100 : alpha)<<24);
    }
    struct Layout { float x,y,scale; };
    Layout layout(float width,float height,float w,float h) const
    {
        const float k=(std::min)({values[Size]/100.f,(width-32)/w,(height-30)/h});
        const int corner=values[Corner];
        return {corner==1 || corner==2 ? width-16-w*k : 16,corner>=2 ? height-15-h*k : 15,k};
    }
};

// The colour other runners see on your ghost, name tag and radar arrow.
// Auto keeps the colour of your seat in the room.
struct GhostColor
{
    enum Field { Hue, Saturation, Brightness, Count };
    inline static constexpr const wchar_t* keys[]{L"GhostHue",L"GhostSaturation",L"GhostBrightness"};
    inline static constexpr int minimum[]{0,0,40},maximum[]{360,100,100};
    int values[Count]{360,70,100};
    bool automatic() const { return values[Hue]==360; }
    void change(int field,int direction)
    {
        if (field!=Hue && automatic()) return;
        int& v=values[field];
        v+=direction<0 ? -10 : 10;
        if (v>maximum[field]) v=minimum[field];
        if (v<minimum[field]) v=maximum[field];
    }
    void load(const wchar_t* path)
    {
        for (int i=0;i<Count;++i)
        {
            const int v=int(GetPrivateProfileIntW(L"Display",keys[i],GhostColor{}.values[i],path));
            values[i]=v>=minimum[i] && v<=maximum[i] && v%10==0 ? v : GhostColor{}.values[i];
        }
    }
    bool save(const wchar_t* path) const
    {
        bool ok=true;
        for (int i=0;i<Count;++i)
        {
            wchar_t value[4]{};
            swprintf_s(value,L"%d",values[i]);
            ok=WritePrivateProfileStringW(L"Display",keys[i],value,path) && ok;
        }
        return ok;
    }
    static DWORD shade(int hue,int saturation,int brightness)
    {
        DWORD out=0xFF;
        for (int offset:{5,3,1})
        {
            const float k=std::fmod(offset+hue/60.f,6.f);
            const float part=(std::max)(0.f,(std::min)({k,4-k,1.f}));
            out=out<<8 | DWORD(std::round(2.55f*brightness*(1-saturation/100.f*part)));
        }
        return out;
    }
    // Opaque ARGB, or 0 for the seat colour.
    DWORD argb() const { return automatic() ? 0 : shade(values[Hue],values[Saturation],values[Brightness]); }
};

struct MenuText
{
    static constexpr bool liveDisplay=true;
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
