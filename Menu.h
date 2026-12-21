#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "Segment.h"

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
    CmdRole=1u<<26
};

// The state the menu shows. Live and the plugin fill it every frame.
struct MenuContext
{
    enum Link : BYTE { Offline, Connecting, Online };
    Link link=Offline;
    bool host{}, roomFile{}, roomCode{}, racing{}, running{}, ready{}, canReady{}, canStart{};
    bool canChangeRole{}, hostOnly{};
    bool finishable{}, results{}, resultsShown{};
    bool recording{}, playing{}, take{}, hud=true, details{};
    // Slot 8 for the selected segment: prepare it, or download the host's save.
    bool canPrepare{}, prepared{}, download{}, sharing{};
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

class MainMenu
{
public:
    enum Page : BYTE { Closed, Main, Setup };
    enum Item : BYTE
    {
        Join, Create, Reconnect, Demo, Cancel, CopyCode, Role, Leave,
        SetupItem, Prepare, Ready, Start, Finish, Reset, Results,
        Record, Export, Play, Hud, Details, itemCount
    };
    enum Section : BYTE { RoomSection, RaceSection, GhostSection, ViewSection };
    Page page=Closed;
    Item items[itemCount]{};
    int count{}, focus{};
    // The order editor carries the selected step with Up and Down.
    bool grabbed{},quick{};
    DWORD flashAt{};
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
    void close() { page=Closed; grabbed=false; }

    void build(const MenuContext& c)
    {
        const Item keep=focused();
        count=0;
        auto add=[&](Item item) {
            if (quick && item!=Ready && item!=Start && item!=Finish && item!=Results &&
                item!=Record && item!=Play && item!=Hud && !(item==Reset && c.racing)) return;
            items[count++]=item;
        };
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
            if (c.canChangeRole) add(Role);
            add(Leave);
        }
        add(SetupItem);
        if (c.canPrepare) add(Prepare);
        if (c.link==MenuContext::Online)
        {
            if (!c.hostOnly && (!c.racing || (!c.running && c.ready))) add(Ready);
            if (c.host && !c.racing) add(Start);
            if (c.finishable) add(Finish);
            if (c.host) add(Reset);
        }
        if (c.results) add(Results);
        add(Record);
        if (c.take && !c.recording) add(Export);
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
            "Cancel connecting","Copy room code","Role","Leave room",
            "Segment setup","Prepare slot 8","Ready","Start countdown","Finish now","Reset race","Show results",
            "Record ghost","Save reference replay","Play last take","HUD","Details"
        };
        static_assert(std::size(names)==itemCount);
        name=names[item];
        if (item==Record && c.recording) name="Stop recording";
        if (item==Play && c.playing) name="Stop playback";
        if (item==Results && c.resultsShown) name="Hide results";
        if (item==Ready && c.racing) name="Cancel countdown";
        else if (item==Ready && c.ready) name="Unready";
        if (item==Prepare && c.download) name="Download host's save";
        if (item==Prepare && c.sharing) name="Share my save + prepare slot 8";
        if (flashed==item && now-flashAt<2000) { strcpy_s(value,"Done"); return; }
        switch (item)
        {
        case CopyCode: if (c.copyStatus) strcpy_s(value,c.copyStatus); break;
        case Role: strcpy_s(value,c.hostOnly ? "Host only" : "Host and runner"); break;
        case SetupItem: strcpy_s(value,c.segment[0] ? c.segment : "None"); break;
        case Prepare:
            if (c.prepareError || (c.download && c.progress==-2)) strcpy_s(value,"Failed");
            else if (c.download && c.progress>=0 && c.progress<100) sprintf_s(value,"%d%%",c.progress);
            else if (c.prepared) strcpy_s(value,c.hostOnly ? "Prepared" : "Done: load slot 8");
            break;
        case Ready: strcpy_s(value,c.ready || c.canReady ? "F9" : "Not yet"); break;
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
        case Join: return "Copy a friend's room code, then choose this.";
        case Create: return "Makes a room and copies its code for friends.";
        case Reconnect: return "Uses the room from your last join or create.";
        case Demo: return "Mirrors your own runner, to test without friends.";
        case CopyCode: return "Copies this room's code to the clipboard again.";
        case Role: return c.hostOnly ? "Switch to racing with your guests." :
            "Host only lets you start without racing.";
        case SetupItem: return c.link==MenuContext::Online && !c.host ?
            "See the segment the host picked." : "Pick the checkpoint, route and start settings.";
        case Prepare: return c.prepareError ? c.prepareError :
            c.download && c.progress==-2 ? "Save verification failed. Choose again to retry." :
            c.download ? "Saves the host's game to slot 8. Trusted hosts only." :
            c.sharing ? "Offers your save to the room and writes slot 8." :
            "Writes the segment's save to slot 8 for loading.";
        case Ready: return c.racing ? "Cancel the countdown and stay at the start." :
            c.ready ? "Withdraw your ready signal." :
            c.canReady ? "Ready up for the next countdown." :
            c.prepared ? "Load slot 8 in GTA first. F9 also works." :
            "Prepare and load slot 8 first. F9 also works.";
        case Start: return "Starts a 3 s countdown once everyone is ready.";
        case Finish: return "For routes that end without an automatic split.";
        case Reset: return "Stops the clock for everyone in the room.";
        case Record: return c.recording ? "Stop and keep this take until you record again." :
            "Record your own run as a ghost to race offline.";
        case Play: return c.playing ? "Stop the current ghost playback." : "Replay your last recorded run.";
        case Export: return "Save this take for sharing in the title lobby.";
        case Results: return "View the last race times and gaps to the winner.";
        case Hud: return "Toggle the timer, standings, ghost tags and radar.";
        case Details: return "Show health, armour, ammo and split diagnostics.";
        default: return "";
        }
    }

    unsigned activate(Item item,DWORD now)
    {
        unsigned out=0;
        bool done=true;
        switch (item)
        {
        case Join: out=CmdJoin; break;
        case Create: out=CmdCreate; break;
        case Reconnect: case Demo: case Cancel: out=CmdConnect; done=item!=Cancel; break;
        case Leave: out=CmdConnect; done=false; break;
        case CopyCode: out=CmdCopyCode; done=false; break;
        case Role: out=CmdRole; done=false; break;
        case SetupItem: page=Setup; return SegmentMenu::Menu;
        // The row shows the download progress, so the menu stays open.
        case Prepare: out=CmdPrepare; done=false; break;
        case Ready: out=CmdReady; break;
        case Start: out=CmdStart; break;
        case Finish: out=CmdFinish; break;
        case Reset: out=CmdReset; done=false; flashed=item; flashAt=now; break;
        case Results: out=CmdResults; break;
        case Record: out=CmdRecord; break;
        case Play: out=CmdPlay; break;
        case Export: out=CmdExport; break;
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

    // Turns this frame's keys and clicks into commands. The segment setup
    // page passes its keys on, as SegmentMenu bits.
    unsigned update(unsigned pressed,unsigned held,DWORD now,const MenuContext& c,SegmentMenu& segment,
                    const Pointer& mouse={},const Hotspots* spots=nullptr)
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
                build(c);
                focus=0;
            }
            return out;
        }
        pressed=repeat(pressed,held,now);
        if (page==Main) build(c);
        pressed|=pointer(mouse,spots,segment,out);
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
                else out|=applyKeys(segment);
            }
            return out;
        }
        if (pressed&(KeyMenu|KeyBack)) { close(); return out; }
        if (!count) return out;
        const int move=(pressed&KeyDown ? 1 : 0)-(pressed&KeyUp ? 1 : 0);
        if (move)
        {
            focus=(focus+move+count)%count;
        }
        const Item item=focused();
        const bool toggle=item==Hud || item==Details || item==Ready || item==Role;
        if ((pressed&KeyEnter) || (toggle && (pressed&(KeyLeft|KeyRight))))
            out|=activate(item,now);
        return out;
    }
private:
    unsigned repeating{};
    DWORD repeatAt{};

    // Sharing your own save is spelled out on the button.
    static unsigned applyKeys(const SegmentMenu& segment)
    {
        return SegmentMenu::Apply |
            (segment.draft.source && segment.online && !segment.guest ? unsigned(SegmentMenu::Ctrl) : 0);
    }

    // The pointer as keys: hovering a main row selects it, a click
    // chooses; setup rows take focus, the arrows beside a value change it.
    // The wheel moves the selection.
    unsigned pointer(const Pointer& mouse,const Hotspots* spots,SegmentMenu& segment,unsigned& out)
    {
        unsigned keys=mouse.wheel>0 ? KeyUp : mouse.wheel<0 ? KeyDown : 0;
        const auto* hit=spots && (mouse.moved || mouse.click) ? spots->at(mouse.x,mouse.y) : nullptr;
        if (!hit) return keys;
        switch (hit->kind)
        {
        case Hotspots::Row:
            // The connection or race can change the rows between frames.
            if (page!=Main || hit->index>=count || items[hit->index]!=hit->keys) break;
            focus=hit->index;
            if (mouse.click) keys=KeyEnter;
            break;
        case Hotspots::Field:
            if (page!=Setup || !mouse.click || segment.editingOrder || segment.skipped(hit->index)) break;
            segment.field=hit->index;
            keys|=hit->keys;
            break;
        case Hotspots::Step:
            if (page==Setup && mouse.click && segment.editingOrder && !grabbed) segment.step=hit->index;
            break;
        case Hotspots::Apply:
            if (page==Setup && mouse.click && !segment.editingOrder) out|=applyKeys(segment);
            break;
        case Hotspots::Keys:
            if (mouse.click) keys|=hit->keys;
            break;
        }
        return keys;
    }
};
}
