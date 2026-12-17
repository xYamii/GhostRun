#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "Segment.h"

namespace ghost
{
// Physical keys, read once per frame. All are new presses except Shift,
// which is held. F4 opens the menu; F9 and F10 are the only race hotkeys.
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
    CmdDetails=1u<<21, CmdCopyCode=1u<<22, CmdResults=1u<<23
};

// The state the menu shows. Live and the plugin fill it every frame.
struct MenuContext
{
    enum Link : BYTE { Offline, Connecting, Online };
    Link link=Offline;
    bool host{}, roomFile{}, roomCode{}, racing{}, ready{}, canReady{}, canStart{};
    bool finishable{}, results{}, resultsShown{};
    bool recording{}, playing{}, take{}, hud=true, details{};
    char segment[40]{};
};

class MainMenu
{
public:
    enum Page : BYTE { Closed, Main, Setup };
    enum Item : BYTE
    {
        Join, Create, Reconnect, Demo, Cancel, CopyCode, Leave,
        SetupItem, Ready, Start, Finish, Reset, Results,
        Record, Play, Hud, Details, itemCount
    };
    enum Section : BYTE { RoomSection, RaceSection, GhostSection, ViewSection };
    Page page=Closed;
    Item items[itemCount]{};
    int count{}, focus{};
    // The order editor carries the selected step with Up and Down.
    bool grabbed{};
    Item armed=itemCount;
    DWORD armedAt{}, flashAt{};
    Item flashed=itemCount;

    static Section section(Item item)
    {
        return item<=Leave ? RoomSection : item<=Results ? RaceSection : item<=Play ? GhostSection : ViewSection;
    }
    static const char* sectionName(Section s)
    {
        static constexpr const char* names[]={"Room","Race","Ghost","View"};
        return names[s];
    }
    bool open() const { return page!=Closed; }
    Item focused() const { return count ? items[focus] : itemCount; }
    void close() { page=Closed; grabbed=false; armed=itemCount; }

    // Some actions end a race or retire a room code: ask twice.
    static bool needsConfirm(Item item,const MenuContext& c)
    {
        return item==Reset || (item==Create && c.roomFile) || (item==Leave && c.racing);
    }
    bool confirming(Item item,DWORD now) const { return armed==item && now-armedAt<3000; }

    void build(const MenuContext& c)
    {
        const Item keep=focused();
        count=0;
        auto add=[&](Item item) { items[count++]=item; };
        if (c.link==MenuContext::Offline)
        {
            add(Join);
            add(Create);
            add(c.roomFile ? Reconnect : Demo);
        }
        else if (c.link==MenuContext::Connecting) add(Cancel);
        else
        {
            if (c.host && c.roomCode) add(CopyCode);
            add(Leave);
        }
        add(SetupItem);
        if (c.link==MenuContext::Online)
        {
            if (!c.racing || c.ready) add(Ready);
            if (c.host && !c.racing) add(Start);
            if (c.finishable) add(Finish);
            if (c.host) add(Reset);
        }
        if (c.results) add(Results);
        add(Record);
        if (c.take || c.playing) add(Play);
        add(Hud);
        add(Details);
        focus=0;
        for (int i=0;i<count;++i)
            if (items[i]==keep) focus=i;
    }

    // Text for one row: its name and its value or state on the right.
    void describe(Item item,const MenuContext& c,DWORD now,const char*& name,char (&value)[40]) const
    {
        value[0]=0;
        static constexpr const char* names[]={
            "Join copied room code","Create new room","Reconnect to last room","Demo room (solo test)",
            "Cancel connecting","Copy room code","Leave room",
            "Segment setup","Ready","Start countdown","Finish now","Reset race","Show results",
            "Record ghost","Play last take","HUD","Details"
        };
        static_assert(std::size(names)==itemCount);
        name=names[item];
        if (item==Record && c.recording) name="Stop recording";
        if (item==Play && c.playing) name="Stop playback";
        if (item==Results && c.resultsShown) name="Hide results";
        if (confirming(item,now)) { strcpy_s(value,"Enter again to confirm"); return; }
        if (flashed==item && now-flashAt<2000) { strcpy_s(value,item==CopyCode ? "Copied" : "Done"); return; }
        switch (item)
        {
        case SetupItem: strcpy_s(value,c.segment[0] ? c.segment : "None"); break;
        case Ready: strcpy_s(value,c.ready ? "Yes   F9" : c.canReady ? "No   F9" : "Not yet"); break;
        case Start: strcpy_s(value,c.canStart ? "F10" : "Waiting for ready"); break;
        case Hud: strcpy_s(value,c.hud ? "On" : "Off"); break;
        case Details: strcpy_s(value,c.details ? "On" : "Off"); break;
        default: break;
        }
    }

    // The hint line under the list for the focused row.
    const char* hint(const MenuContext& c) const
    {
        switch (focused())
        {
        case Join: return "Copy a friend's room code, then press Enter.";
        case Create: return "Makes a room and copies its code for friends.";
        case Reconnect: return "Uses the room from your last join or create.";
        case Demo: return "Mirrors your own runner, to test without friends.";
        case CopyCode: return "Copies this room's code to the clipboard again.";
        case SetupItem: return c.link==MenuContext::Online && !c.host ?
            "The host picks the segment. Get slot 8 ready there." :
            "Pick the checkpoint, route and start settings.";
        case Ready: return "Load slot 8 first. F9 works without the menu.";
        case Start: return "Starts a 3 s countdown once everyone is ready.";
        case Finish: return "For routes that end without an automatic split.";
        case Reset: return "Stops the clock for everyone in the room.";
        case Record: case Play: return "Records your own run as a ghost to race offline.";
        default: return "";
        }
    }

    unsigned activate(Item item,const MenuContext& c,DWORD now)
    {
        if (needsConfirm(item,c) && !confirming(item,now))
        {
            armed=item;
            armedAt=now;
            return 0;
        }
        armed=itemCount;
        unsigned out=0;
        bool done=true;
        switch (item)
        {
        case Join: out=CmdJoin; break;
        case Create: out=CmdCreate; break;
        case Reconnect: case Demo: case Cancel: out=CmdConnect; done=item!=Cancel; break;
        case Leave: out=CmdConnect; done=false; break;
        case CopyCode: out=CmdCopyCode; done=false; flashed=item; flashAt=now; break;
        case SetupItem: page=Setup; return SegmentMenu::Menu;
        case Ready: out=CmdReady; break;
        case Start: out=CmdStart; break;
        case Finish: out=CmdFinish; break;
        case Reset: out=CmdReset; done=false; flashed=item; flashAt=now; break;
        case Results: out=CmdResults; break;
        case Record: out=CmdRecord; break;
        case Play: out=CmdPlay; break;
        case Hud: out=CmdHud; done=false; break;
        case Details: out=CmdDetails; done=false; break;
        default: break;
        }
        if (done) close();
        return out;
    }

    // Arrow keys repeat while held: 400 ms, then every 70 ms.
    unsigned repeat(unsigned pressed,unsigned held,DWORD now)
    {
        constexpr unsigned arrows=KeyUp|KeyDown|KeyLeft|KeyRight;
        const unsigned hold=held&arrows;
        if (pressed&arrows) { repeating=pressed&arrows; repeatAt=now+400; return pressed; }
        if (!hold || !(hold&repeating)) { repeating=0; return pressed; }
        if (LONG(now-repeatAt)<0) return pressed;
        repeatAt=now+70;
        return pressed|(hold&repeating);
    }

    // Turns this frame's keys into commands. The segment setup page passes
    // its keys on, as SegmentMenu bits.
    unsigned update(unsigned pressed,unsigned held,DWORD now,const MenuContext& c,const SegmentMenu& segment)
    {
        unsigned out=0;
        if (pressed&KeyReady) out|=CmdReady;
        if (pressed&KeyStart) out|=CmdStart;
        if (page==Setup && !segment.visible) { page=Main; grabbed=false; }
        if (page==Closed)
        {
            if (pressed&KeyMenu)
            {
                if (c.resultsShown) return out|CmdResults;
                page=Main;
                armed=itemCount;
                build(c);
                focus=0;
            }
            return out;
        }
        pressed=repeat(pressed,held,now);
        const unsigned fast=(held&KeyShift) ? unsigned(SegmentMenu::Fast) : 0;
        if (page==Setup)
        {
            if (pressed&KeyMenu) { close(); return out|SegmentMenu::Menu; }
            if (segment.editingOrder)
            {
                if (pressed&KeyBack)
                {
                    grabbed=false;
                    return out|SegmentMenu::Order;
                }
                const bool edit=!segment.guest && !segment.locked;
                if ((pressed&KeyEnter) && edit) grabbed=!grabbed;
                if (pressed&KeyUp) out|=SegmentMenu::Up;
                if (pressed&KeyDown) out|=SegmentMenu::Down;
                if (grabbed && (out&(SegmentMenu::Up|SegmentMenu::Down))) out|=SegmentMenu::Ctrl;
                else out|=fast;
                if (!grabbed)
                {
                    if (pressed&KeyLeft) out|=SegmentMenu::Left;
                    if (pressed&KeyRight) out|=SegmentMenu::Right;
                    if (pressed&KeyInsert) out|=SegmentMenu::Insert;
                    if (pressed&KeyDelete) out|=SegmentMenu::Remove;
                }
                return out;
            }
            grabbed=false;
            if (pressed&KeyBack) { page=Main; build(c); return out|SegmentMenu::Menu; }
            if (pressed&KeyUp) out|=SegmentMenu::Up;
            if (pressed&KeyDown) out|=SegmentMenu::Down;
            if (pressed&KeyLeft) out|=SegmentMenu::Left;
            if (pressed&KeyRight) out|=SegmentMenu::Right;
            if (pressed&KeyDelete) out|=SegmentMenu::Remove;
            out|=fast;
            if (pressed&KeyEnter)
            {
                if (segment.field==SegmentMenu::orderField && segment.hasOrder()) out|=SegmentMenu::Order;
                else
                {
                    out|=SegmentMenu::Apply;
                    // Sharing your own save is spelled out on the button.
                    if (segment.draft.source && segment.online && !segment.guest) out|=SegmentMenu::Ctrl;
                }
            }
            return out;
        }
        build(c);
        if (pressed&(KeyMenu|KeyBack)) { close(); return out; }
        if (!count) return out;
        const int move=(pressed&KeyDown ? 1 : 0)-(pressed&KeyUp ? 1 : 0);
        if (move)
        {
            focus=(focus+move+count)%count;
            armed=itemCount;
        }
        const Item item=focused();
        const bool toggle=item==Hud || item==Details || item==Ready;
        if ((pressed&KeyEnter) || (toggle && (pressed&(KeyLeft|KeyRight))))
            out|=activate(item,c,now);
        return out;
    }
private:
    unsigned repeating{};
    DWORD repeatAt{};
};
}
