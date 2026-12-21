#pragma once
#include "Menu.h"
#include "core/ui/LobbyBrowser.h"
#include <string>
#include <vector>

namespace ghost
{
// GTA's US 1.0 menu table uses 640 x 448 design coordinates.
struct NativeMenuEntry
{
    BYTE action;
    char key[8];
    BYTE type,target,padding;
    short x,y;
    BYTE alignment,unused;
};
static_assert(sizeof(NativeMenuEntry)==18);
inline constexpr NativeMenuEntry ghostEntry{5,"GR_MAIN",11,34,0,548,384,3,0};
inline bool freeTitleSlot(const NativeMenuEntry* entries)
{
    const NativeMenuEntry empty{};
    return !memcmp(entries[0].key,"FEP_STG",8) && !memcmp(entries[1].key,"FEP_OPT",8) &&
        !memcmp(entries[2].key,"FEP_QUI",8) && !memcmp(entries+3,&empty,sizeof(empty));
}
inline bool titleMouseColumn(int x,int width)
{
    return width>0 && x>=0 && x<width && 640LL*x>=(ghostEntry.x-90LL)*width;
}

struct TitleMenu
{
    enum Page { Closed, Home, Join, Room, Players, Directory, Setup, ConditionsPage, OrderPage };
    enum Action { None, Create, Paste, Connect, Copy, Leave, ToggleReady, Edit, Publish, Retry,
                  ToggleRole, Start, Reset, Stop, Solo };
    LobbyBrowser browser;
    char lobbyName[25]{};
    SegmentMenu editor{};
    bool dirty{},edited{},retry{},hasReference{};
    std::vector<std::wstring> references;
    int reference{};
    char setupRows[9][72]{},progress[80]{};
    Page page=Closed;
    int row{};
    bool connected{},host{},busy{};
    bool ready{},canReady{},hostOnly{},canStart{},racing{},running{};
    bool soloSlot{},preparing{};
    bool restartable() const { return host && racing && soloSlot; }
    bool startRow() const { return host && !solo() && (hostOnly || (soloSlot && players>1)); }
    bool solo() const { return host && !hostOnly && players==1 && canReady && !preparing && !racing && !busy; }
    char readiness[64]{};
    bool waiting{};
    DWORD requestedAt{};
    std::string code;
    char status[96]{}, roster[8][40]{};
    int players{};

    void clearCode()
    {
        if (!code.empty()) SecureZeroMemory(code.data(),code.size());
        code.clear();
    }
    void show(Page next)
    {
        clearCode();
        if (next!=Directory) browser.close();
        waiting=false;
        page=next;
        row=0;
        status[0]=0;
    }
    // Keep the initiating page stable across short async lookups. The
    // masked label survives the wait, but the pasted secret does not.
    void beginConnection(DWORD now)
    {
        editor={};
        dirty=edited=retry=hasReference=false;
        references.clear();
        reference=0;
        progress[0]=0;
        clearCode();
        waiting=true;
        requestedAt=now;
        status[0]=0;
    }
    bool deferLobby(DWORD now)
    {
        if (!waiting) return false;
        if (busy && now-requestedAt<300) return true;
        show(Room);
        return false;
    }
    void open() { show(connected || busy ? Room : Home); }
    void back()
    {
        if (page==Directory)
        {
            browser.back();
            if (!browser.open()) show(Home);
            else row=browser.row;
        }
        else if (page==Join) { show(Home); row=3; }
        else if (page==Players) { show(Room); row=host ? 1 : 0; }
        else if (page==Setup) { show(Room); row=host ? 2 : 1; }
        else if (page==ConditionsPage || page==OrderPage)
        {
            const int previous=editor.draft.activity ? 3 : page==ConditionsPage ? 5 : 4;
            show(Setup);
            row=previous;
        }
        else show(Closed);
    }
    // Both native menus use the same visible rows. Activities skip the
    // story Start and Story splits entries, including their input targets.
    int setupItem(int i) const
    {
        if (page!=Setup || !editor.draft.activity || i<2) return i;
        return i==2 ? 3 : i+2;
    }
    int rows() const
    {
        if (page==Closed) return 0;
        if (page==Home) return 5;
        if (page==Directory) return browser.rows();
        if (page==Players) return players+1;
        if (page==Room) return busy ? 2 : host ? (restartable() ? 8 : 7) : 5;
        if (page==Setup) return (host ? 9 : 8)-(editor.draft.activity ? 2 : 0);
        if (page==ConditionsPage || page==OrderPage) return 9;
        return 3;
    }
    const char* heading() const
    {
        if (page==Directory) return browser.heading();
        if (page==Setup) return "Segment";
        if (page==ConditionsPage) return "Loadout";
        if (page==OrderPage) return "Splits";
        return page==Players ? "Players" : page==Room ? "Lobby" : "GhostRun";
    }
    const char* prompt() const
    {
        if (page==Directory) return browser.hint();
        if (page==Players) return hostOnly && running ? "Finish times appear next to each runner" : "A plus marks a ready player";
        if (*status) return status;
        if (page==Home) return row>=2 && row<=3 ? "Private rooms stay out of the lobby list." : "Create or browse lobbies";
        if (page==Room && solo() && row==4)
            return soloSlot ? "Load the selected save and start the countdown" : "Choose a game, then press F10 in gameplay";
        if (page==Join) return code.empty() && !waiting ? "Trusted rooms only. Shared files download automatically." : "Joining accepts automatic save and replay downloads";
        if (page==Setup && host && editor.draft.source==packSource)
            return editor.packed() && editor.packed()->native ? "Uses the pack's replay.rep for F3" :
                "No F3 replay shared. Local replay.rep stays in place.";
        if (page==Setup && !row && host && editor.draft.activity && !editor.draft.source)
            return "Shift + Left / Right to choose a V1 save";
        if (page==Setup && row==1 && editor.draft.satchel)
            return "Alternate San Fierro saves for V1 checkpoints 42-64";
        if (page==Setup && setupItem(row)==7 && host)
            return editor.draft.source ? "Includes the current replay.rep if present" :
                v1Replay(editor.draft.first) ? "Includes the V1 replay for F3" : "No F3 replay for this start";
        if (page==Setup && !row && host && editor.packs && !editor.packs->empty())
            return "Left from V1 for custom packs";
        if (page==Setup || page==ConditionsPage || page==OrderPage)
            return !host ? "Host setup" : "Left and right to change. Shift for larger steps.";
        if (*progress) return progress;
        if (*readiness) return readiness;
        return host ? "You are hosting this room" : "You are in the room";
    }
    const char* label(int i) const
    {
        if (i<0 || i>=rows()) return "";
        if (i==rows()-1) return page==Room ? "Back to main menu" : "Back";
        if (page==Home) return i==0 ? "Create lobby" : i==1 ? "Browse lobbies" :
            i==2 ? "Create private room" : "Join with code";
        if (page==Directory) return browser.label(i);
        if (page==Join) return i ? "Join room" : code.empty() && !waiting ? "Paste room code" : "Room code   ********";
        if (page==Players) return roster[i];
        if (page==Setup || page==ConditionsPage || page==OrderPage) return setupRows[setupItem(i)];
        if (busy) return "Cancel connection";
        if (host && !i) return *lobbyName ? lobbyName : "Copy room code";
        if (host && i==2) return racing ? "Segment setup (locked)" : "Segment setup";
        if (host && i==3) return hostOnly ? "Role   Host only" : "Role   Host and runner";
        if (solo() && i==4) return "Start solo   F10";
        if (restartable() && i==5) return "Stop race";
        if (startRow() && i==4)
            return racing ? (restartable() ? "Reset race" : "Stop race") :
                preparing ? "Stop race" : canStart ? "Start race   F10" : "Waiting for runners";
        if (!host && i==1) return retry ? "Retry download" : "View segment";
        if (i==rows()-3) return ready ? "Unready" : canReady ? "Ready" : "Ready (unavailable)";
        return i==rows()-2 ? "Leave room" : "Players";
    }
    void adjust(int i,int direction,bool fast,bool ctrl=false)
    {
        if (i<0 || i>=rows()-1) return;
        i=setupItem(i);
        const auto previous=editor.draft;
        const auto previousChoice=editor.choice;
        const int oldReference=reference;
        const unsigned flags=(fast ? SegmentMenu::Fast : 0)|(ctrl ? SegmentMenu::Ctrl : 0);
        if (page==Setup && i==5) { show(ConditionsPage); return; }
        if (page==Setup && i==4 && editor.hasOrder()) { editor.step=0; show(OrderPage); return; }
        if (page==OrderPage && !i) { editor.updateOrder(flags,direction,0); return; }
        if (!host) return;
        if (page==Setup && i==6)
        {
            if (editor.draft.source==packSource) return;
            const int count=int(references.size())+1;
            reference=(reference+count+direction)%count;
            if (count==1) strcpy_s(status,"Save a reference replay in the pause menu first.");
        }
        else if (page==OrderPage)
        {
            if (i==1) editor.updateOrder(flags,0,direction);
            if (i==2 || i==3) editor.updateOrder(SegmentMenu::Ctrl,i==2 ? -1 : 1,0);
            if (i==4) editor.updateOrder(SegmentMenu::Insert,0,0);
            if (i==5) editor.updateOrder(SegmentMenu::Remove,0,0);
            if (i==6) editor.updateOrder(SegmentMenu::Ctrl|SegmentMenu::Remove,0,0);
            if (i==7) { back(); return; }
        }
        else if ((page==Setup && i<4) || page==ConditionsPage)
        {
            editor.field=page==ConditionsPage ? i+6 : i ? i-1 : SegmentMenu::sourceField;
            if (editor.skipped(editor.field)) return;
            editor.visible=true;
            editor.update(flags|(direction>0 ? SegmentMenu::Right : SegmentMenu::Left),0,false,{});
        }
        if (!(editor.draft==previous) || editor.choice!=previousChoice || reference!=oldReference)
        {
            dirty=edited=true;
            status[0]=0;
        }
    }
    void describeSetup()
    {
        const auto& d=editor.draft;
        auto& line=setupRows;
        if (page==ConditionsPage)
        {
            const auto& c=d.settings;
            if (c.health) sprintf_s(line[0],"Health   %d",c.health); else strcpy_s(line[0],"Health   Original");
            if (c.armour) sprintf_s(line[1],"Armour   %d",c.armour-1); else strcpy_s(line[1],"Armour   Original");
            const int preset=presetIndex(c.items);
            sprintf_s(line[2],"Preset   %s",preset<0 ? "Custom" : presets[preset].name);
            for (int i=0;i<5;++i)
            {
                const auto item=c.items[i];
                if (const auto* w=weaponFor(i,item.type)) sprintf_s(line[3+i],"%s   %d",w->name,item.ammo);
                else sprintf_s(line[3+i],"Weapon %d   Original",i+1);
            }
        }
        else if (page==OrderPage)
        {
            const auto list=d.story();
            if (editor.step>=list.count) editor.step=0;
            const auto* mission=list.count ? storyMission(list.ids[editor.step]) : nullptr;
            sprintf_s(line[0],"Split   %d of %d",list.count ? editor.step+1 : 0,list.count);
            sprintf_s(line[1],"Mission   %.32s",mission ? mission->title : "None");
            strcpy_s(line[2],"Move earlier"); strcpy_s(line[3],"Move later");
            strcpy_s(line[4],"Insert split"); strcpy_s(line[5],"Remove split");
            strcpy_s(line[6],"Use story order"); strcpy_s(line[7],"Done");
        }
        else if (page==Setup)
        {
            if (d.source==packSource) sprintf_s(line[0],"Save   %s",editor.packLabel());
            else if (d.source) sprintf_s(line[0],"Save   Slot %d",d.source);
            else
            {
                char text[48]{};
                editor.v1Label(text);
                sprintf_s(line[0],"Save   %s",text);
            }
            sprintf_s(line[1],"Route   %s",d.satchel ? "Satchel" : goals[d.activity].name);
            auto checkpoint=[&](int i,BYTE id){
                const auto* cp=lookup(d.satchel!=0,id);
                sprintf_s(line[i],"%s   %d   %.28s",i==2 ? "Start" : "End",id,cp ? cp->name : "");
            };
            if (!d.activity)
            {
                checkpoint(2,d.first);
                checkpoint(3,d.last);
                strcpy_s(line[4],d.order.count ? "Custom splits" : "Story splits");
            }
            else if (d.activity==RaceWin)
            {
                auto event=raceEvent(d.last);
                sprintf_s(line[3],"Goal   %.32s",event ? event->title : "Any race win");
            }
            else sprintf_s(line[3],"Goal   %d %s",d.last,goals[d.activity].unit);
            strcpy_s(line[5],d.activity ? "Loadout" : "Starting conditions");
            if (host && d.source==packSource)
                strcpy_s(line[6],editor.packed() && editor.packed()->reference ? "Ghost   Packed" : "Ghost   None");
            else if (host && reference) sprintf_s(line[6],"Ghost   %.15ls",references[reference-1].c_str()+9);
            else strcpy_s(line[6],!host && hasReference ? "Ghost   Shared" : "Ghost   None");
            strcpy_s(line[7],d.source==packSource ? "Share pack entry" : "Share save");
        }
    }
    Action activate(int i)
    {
        if (i<0 || i>=rows()) return None;
        if (waiting) return i==rows()-1 ? Leave : None;
        if (i==rows()-1) { back(); return None; }
        if (page==Home)
        {
            if (i<2)
            {
                show(Directory);
                browser.start(!i);
            }
            else if (i==2) return Create;
            else show(Join);
        }
        else if (page==Directory)
        {
            browser.input(i);
            row=browser.row;
        }
        else if (page==Join) return i ? Connect : Paste;
        else if (page==Setup || page==ConditionsPage || page==OrderPage)
        {
            if (page==Setup && setupItem(i)==7) return host ? Publish : None;
            adjust(i,1,false);
        }
        else if (page==Room)
        {
            if (host && !i) return *lobbyName ? None : Copy;
            if (i==rows()-2) return Leave;
            if (host && i==2) return racing ? None : Edit;
            if (host && i==3) return racing ? None : ToggleRole;
            if (solo() && i==4) return Solo;
            if (restartable() && i==5) return Stop;
            if (startRow() && i==4) return racing ? (restartable() ? Reset : Stop) :
                preparing ? Stop : canStart ? Start : None;
            if (i==rows()-3) return canReady ? ToggleReady : None;
            if (!host && i==1) return retry ? Retry : Edit;
            if (connected) show(Players);
        }
        return None;
    }
};

struct NativeScreen
{
    char heading[8];
    BYTE parent,selection;
    NativeMenuEntry items[12];
};
static_assert(sizeof(NativeScreen)==226);

// Use GTA's Load Game screen only when its original slot actions are
// present. In particular, Delete Game also has eight entries with action 13.
inline constexpr BYTE loadScreen=9, practiceEntry=8;
inline bool canOpenPracticeSlot(const NativeScreen& start,const NativeScreen& load)
{
    const auto& link=start.items[1];
    const auto& slot=load.items[practiceEntry];
    return link.action==5 && link.target==loadScreen && !memcmp(link.key,"FES_LOA",8) &&
        !memcmp(load.heading,"FET_LG",7) && load.parent==1 &&
        slot.action==13 && slot.type==8 && !memcmp(slot.key,"FEM_SL8",8);
}

constexpr BYTE confirmLoadScreen=11, loadingScreen=13;
inline bool canAutoLoad(const NativeScreen& start,const NativeScreen& load,
                        const NativeScreen& confirm,const NativeScreen& loading)
{
    const auto& yes=confirm.items[2];
    return canOpenPracticeSlot(start,load) && !memcmp(confirm.heading,"FET_LG",7) &&
        !memcmp(confirm.items[0].key,"FESZ_QL",8) && !memcmp(yes.key,"FEM_YES",8) &&
        yes.action==3 && yes.target==loadingScreen && !memcmp(loading.heading,"FET_LG",7);
}

// GTA reads the same screen table for input and drawing. Borrow the Start
// Game layout only during those calls, including any edits by other mods.
struct ScopedTitleScreen
{
    NativeScreen* screen;
    NativeScreen saved{};
    ScopedTitleScreen(NativeScreen* target,const TitleMenu& t) :
        ScopedTitleScreen(target,t.rows(),34,3,t.page==TitleMenu::Room ? 335 : 490) {}
    ScopedTitleScreen(NativeScreen* target,int rows,BYTE parent,BYTE selection,short backX=490) : screen(target)
    {
        if (!screen) return;
        saved=*screen;
        *screen={"GR_HEAD",parent,selection,{}};
        screen->items[0]={1,"GR_HINT",11,0,0,80,96,1,0};
        for (int i=0;i<rows;++i)
        {
            const bool back=i==rows-1;
            screen->items[i+1]={BYTE(back ? 2 : 5),"GR_ITEM",11,1,0,
                short(back ? backX : 80),short(back ? 380 : 148+i*29),1,0};
        }
    }
    ~ScopedTitleScreen() { if (screen) *screen=saved; }
    ScopedTitleScreen(const ScopedTitleScreen&)=delete;
    ScopedTitleScreen& operator=(const ScopedTitleScreen&)=delete;
};
}
