#pragma once
#include "core/WindowsApi.h"
#include <iterator>

namespace ghost
{
// Physical keys, read once per frame. All are new presses except Shift,
// which is held. F6 opens the menu. F9 and F10 are the race hotkeys.
enum KeyBit : unsigned
{
    KeyMenu=1, KeyUp=2, KeyDown=4, KeyLeft=8, KeyRight=16, KeyEnter=32, KeyBack=64,
    KeyDelete=128, KeyInsert=256, KeyReady=512, KeyStart=1024, KeyShift=2048
};

// What happens this frame. The low bits keep their old meaning; the
// SegmentMenu keys (64 to 65536) pass straight to the segment setup.
enum Command : unsigned
{
    CmdRecord=1, CmdPlay=2, CmdHud=4, CmdConnect=8, CmdReady=16, CmdStart=32,
    CmdJoin=1u<<17, CmdCreate=1u<<18, CmdReset=1u<<19, CmdFinish=1u<<20,
    CmdDetails=1u<<21, CmdCopyCode=1u<<22, CmdResults=1u<<23, CmdPrepare=1u<<24, CmdExport=1u<<25,
    CmdRole=1u<<26, CmdStop=1u<<27, CmdAdjust=1u<<28
};

// The game adapter supplies a snapshot of the menu state each frame.
struct MenuContext
{
    enum Link : BYTE { Offline, Connecting, Online };
    Link link=Offline;
    bool host{}, roomFile{}, roomCode{}, racing{}, running{}, ready{}, canReady{}, canStart{};
    bool canChangeRole{}, hostOnly{}, preparing{}, canStop{}, autoLoad{};
    bool finishable{}, results{}, resultsShown{};
    bool recording{}, playing{}, take{}, hud=true, details{};
    // Save file for the selected segment: prepare it, or download the host's save.
    bool canPrepare{}, prepared{}, download{}, sharing{};
    bool demo=true;     // offer the loopback room when there is no room file
    int progress=-1;    // host save download: -1 none, -2 failed, 0 to 100
    const char* prepareError{};
    const char* copyStatus{};
    char segment[40]{};
};

// Clickable places, recorded while a menu page is drawn and tested against
// the pointer on the next frame. Drawing and clicking share one layout.
struct Hotspots
{
    enum Kind : BYTE { Row, Field, Step, Keys, Apply };
    struct Spot { short x,y,w,h; Kind kind; BYTE index; unsigned keys; };
    Spot spots[96]{};
    int count{};
    int width=1280, height=720;
    void clear() { count=0; }
    void add(int x,int y,int w,int h,Kind kind,int index=0,unsigned keys=0)
    {
        if (count<int(std::size(spots)))
            spots[count++]={short(x),short(y),short(w),short(h),kind,BYTE(index),keys};
    }
    // Later spots sit on top (buttons inside a row).
    const Spot* at(int x,int y) const
    {
        for (int i=count-1;i>=0;--i)
        {
            const auto& s=spots[i];
            if (x>=s.x && y>=s.y && x<s.x+s.w && y<s.y+s.h) return &s;
        }
        return nullptr;
    }
};

// The menu's own mouse pointer, in HUD pixels.
struct Pointer
{
    int x=220, y=160;
    bool moved{}, click{};
    int wheel{};        // notches this frame, up positive
};
}
