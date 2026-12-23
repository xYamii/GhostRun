#pragma once
#include "MissionPicker.h"
#include "core/ui/LobbyBrowser.h"
#include "core/ui/PlayerSettings.h"
#include <string>
#include <vector>

namespace ghost
{
struct TitleMenu
{
    enum Page { Closed, Home, Private, Join, Room, Players, Directory, Profile, Setup, Advanced, Picker, ConditionsPage, OrderPage };
    enum Action { None, Create, Paste, Connect, Copy, Leave, ToggleReady, Edit, Publish, Retry,
                  ToggleRole, Start, Reset, Stop, Solo };
    LobbyBrowser browser;
    PlayerSettings profile;
    MissionPicker picker;
    bool allowGhost=true;
    char playerSummary[64]{},segmentSummary[64]{},roomSummary[80]{};
    bool showRoomSummary{};
    char lobbyName[25]{},routeName[88]{};
    struct Player
    {
        char name[16]{};
        int seat{},ping{};
        bool local{},organizer{},ready{},synced{},racing{};
    };
    Player people[8]{};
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
        if (next!=Directory && browser.open()) browser.close();
        if (next!=Picker) picker.typing=false;
        if (next!=Profile) profile={};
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
    enum RoomItem { RaceAction, SegmentAction, PlayersAction, RoleAction, CopyAction, StopAction, ProfileAction, LeaveAction };
    int roomItems(RoomItem* items=nullptr) const
    {
        int n=0;
        auto add=[&](RoomItem item) { if (items) items[n]=item; ++n; };
        if (busy) { add(LeaveAction); return n; }
        if (!racing || host) add(RaceAction);
        if (host && restartable()) add(StopAction);
        if (!host || (!racing && !preparing)) add(SegmentAction);
        add(PlayersAction);
        if (host && !racing && !preparing) add(RoleAction);
        if (host && !*lobbyName && !racing && !preparing) add(CopyAction);
        add(ProfileAction);
        add(LeaveAction);
        return n;
    }
    RoomItem roomItem(int i) const
    {
        RoomItem items[7]{};
        const int n=roomItems(items);
        return i>=0 && i<n ? items[i] : LeaveAction;
    }
    const char* roomLabel(int i) const
    {
        switch (roomItem(i))
        {
        case ProfileAction: return "Player settings";
        case LeaveAction: return busy ? "Cancel connection" : "Leave lobby";
        case PlayersAction: return *playerSummary ? playerSummary : "Players";
        case SegmentAction:
            if (!host && retry) return "Retry download";
            return *segmentSummary ? segmentSummary : host ? "Segment setup" : "View segment";
        case RoleAction: return hostOnly ? "Role   Host only" : "Role   Host and runner";
        case CopyAction: return "Copy room code";
        case StopAction: return "Stop race";
        case RaceAction:
            if (solo()) return "Start solo   F10";
            if (host && (preparing || racing)) return restartable() ? "Reset race" : "Stop race";
            if (startRow()) return canStart ? "Start race   F10" : "Waiting for runners";
            return ready ? "Unready" : canReady ? "Ready" : "Waiting for sync";
        }
        return "";
    }
    void back()
    {
        if (page==Directory)
        {
            browser.back();
            if (!browser.open()) show(Home);
            else row=browser.row;
        }
        else if (page==Profile)
        {
            if (profile.editing()) { profile.finishEdit(false); return; }
            show(connected ? Room : Home);
            row=connected ? roomItems()-2 : 3;
        }
        else if (page==Join) { show(Private); row=1; }
        else if (page==Private) { show(Home); row=2; }
        else if (page==Players)
        {
            show(Room);
            for (int i=0;i<rows()-1;++i) if (roomItem(i)==PlayersAction) row=i;
        }
        else if (page==Setup) { show(Room); row=racing && !host ? 0 : 1; }
        else if (page==Picker) { show(Setup); row=setupRow(picker.field); }
        else if (page==Advanced) { show(Setup); row=setupRow(8); }
        else if (page==ConditionsPage || page==OrderPage)
        {
            const int previous=page==OrderPage ? 0 : 1;
            show(Advanced);
            row=previous;
        }
        else show(Closed);
    }
    // Both frontends share the setup fields. Setup shows the save, start,
    // finish, more settings and share rows; a New Game has no start mission
    // and no starting conditions.
    int setupItems(int (&out)[6]) const
    {
        int n=0;
        const bool fresh=editor.draft.newGame();
        if (page==Setup)
        {
            out[n++]=0;
            if (!fresh) out[n++]=2;
            out[n++]=3;
            out[n++]=8;
            if (host) out[n++]=7;
        }
        else if (page==Advanced)
        {
            out[n++]=4;
            if (!fresh) out[n++]=5;
            if (!fresh && allowGhost) out[n++]=6;
        }
        return n;
    }
    int setupItem(int i) const
    {
        if (page!=Setup && page!=Advanced) return i;
        int items[6]{};
        return i>=0 && i<setupItems(items) ? items[i] : -1;
    }
    int setupRow(int item) const
    {
        int items[6]{};
        const int n=setupItems(items);
        for (int i=0;i<n;++i) if (items[i]==item) return i;
        return 0;
    }
    int rows() const
    {
        if (page==Closed) return 0;
        if (page==Home) return 5;
        if (page==Directory) return browser.rows();
        if (page==Players) return players+1;
        if (page==Room) return roomItems()+1;
        if (page==Setup || page==Advanced)
        {
            int items[6]{};
            return setupItems(items)+1;
        }
        if (page==Picker) return picker.rows();
        if (page==OrderPage) return 9;
        return 3;
    }
    // Extra space before secondary actions on sparse native pages.
    int groupBreak() const
    {
        if (page==Room && !busy) return rows()-2;
        if (page==Home) return 2;
        if (page==Setup) return setupRow(8);
        if (page==Picker) return 1;
        return 0;
    }
    const char* heading() const
    {
        if (page==Profile) return "Player settings";
        if (page==Directory) return browser.heading();
        if (page==Private) return "Private rooms";
        if (page==Join) return "Join with code";
        if (page==Setup) return host ? "Segment setup" : "Race segment";
        if (page==Picker) return picker.field==2 ? "Start mission" : "Finish mission";
        if (page==Advanced) return "More settings";
        if (page==ConditionsPage) return "Starting conditions";
        if (page==OrderPage) return "Story splits";
        return page==Players ? "Players" : page==Room ? "Lobby" : "GhostRun";
    }
    const char* setupHint() const
    {
        if (page==Picker) return picker.hint;
        if (page==Advanced)
        {
            if (row==rows()-1) return "Return to the segment.";
            if (setupItem(row)==4) return host ? "Review or reorder individual mission splits." : "Review the host's mission splits.";
            if (setupItem(row)==5) return "Set starting health and armour.";
            return "Choose a recorded ghost with left and right.";
        }
        if (page==OrderPage && editor.orderWarning()) return editor.orderWarning();
        if (!host) return "The host chooses the segment and starting conditions.";
        if (page!=Setup) return "Use left and right to change a value. Hold Shift for larger steps.";
        if (row==rows()-1) return "Return to the lobby.";
        const int field=setupItem(row);
        if (editor.draft.newGame() && !field) return "New Game starts at GO. The opening cutscene and skips count.";
        if (field==8) return "Edit split order and starting conditions.";
        if (field==2 || field==3)
            return editor.skipped(field-1) ? "Custom splits control this field. Use More settings to reset the order." :
                "Press Enter to search by mission name or number.";
        if (field==7) return editor.draft.source==packSource ? "Share this pack entry and its included files." :
            editor.draft.source ? "Share this save and your current F3 replay." : "Share this route with the lobby.";
        if (!field && editor.draft.source==packSource) return "Left and right change the save. Start picks the matching one.";
        if (!field) return "Left for New Game and packs, right for personal save slots.";
        return "Use left and right to change the selection.";
    }
    const char* prompt() const
    {
        if (page==Profile) return profile.hint(row);
        if (page==Directory) return browser.hint();
        if (*status) return status;
        if (page==Private) return "Private rooms stay out of the public list.";
        if (page==Home) return row==3 ? "Change your nickname and relay." : "Host a race or find a lobby on your network.";
        if (page==Join) return "Only join trusted hosts. Shared saves and replays download automatically.";
        if (page>=Setup) return setupHint();
        if (page==Players) return "A plus marks a ready player.";
        if (*progress) return progress;
        if (page==Room && !busy && row<rows()-1)
        {
            switch (roomItem(row))
            {
            case ProfileAction: return "Change your nickname and relay.";
            case RoleAction: return "Host only starts races without taking part.";
            case CopyAction: return "Copy the private invite to the clipboard.";
            case LeaveAction: return "Disconnect from this lobby.";
            case SegmentAction: return host ? "Choose a route and its goal." : "Review the host's route and settings.";
            case StopAction: return "Release everyone to free roam and keep the lobby open.";
            default: break;
            }
        }
        if (page==Room && solo() && !row && !*lobbyName)
            return soloSlot ? "Start the selected route with a countdown." : "Choose a game, then press F10 in gameplay.";
        if (showRoomSummary && !running && !preparing) return roomSummary;
        if (*readiness) return readiness;
        return host ? "You are hosting this room" : "You are in the room";
    }
    const char* label(int i) const
    {
        if (i<0 || i>=rows()) return "";
        if (i==rows()-1) return page==Room || page==Home ? "Main menu" : "Back";
        if (page==Home) return i==0 ? "Create lobby" : i==1 ? "Browse lobbies" : i==2 ? "Private rooms" : "Player settings";
        if (page==Profile) return profile.label(i);
        if (page==Private) return i ? "Join with code" : "Create private room";
        if (page==Directory) return browser.label(i);
        if (page==Join) return i ? "Join room" : code.empty() && !waiting ? "Paste room code" : "Room code   ********";
        if (page==Players) return roster[i];
        if (page==Picker) return picker.label(i);
        if (page>=Setup) return setupRows[setupItem(i)];
        return roomLabel(i);
    }
    void chooseMission(int i)
    {
        if (!host || editor.skipped(picker.field-1)) { back(); return; }
        if (!i) { picker.typing=true; picker.describe(); return; }
        if (i>picker.visible()) { picker.turn(1); row=1; return; }
        if (i<1) return;
        const auto old=editor.draft;
        editor.setCheckpoint(picker.field-1,picker.matches[picker.first+i-1]);
        if (!(old==editor.draft)) dirty=edited=true;
        back();
    }
    void adjust(int i,int direction,bool fast,bool ctrl=false)
    {
        if (i<0 || i>=rows()-1) return;
        if (page==Picker) { picker.turn(direction); row=picker.visible() ? 1 : 0; return; }
        if (page==Setup && setupItem(i)==7) return;
        i=setupItem(i);
        const auto previous=editor.draft;
        const auto previousChoice=editor.choice;
        const int oldReference=reference;
        const unsigned flags=(fast ? SegmentMenu::Fast : 0)|(ctrl ? SegmentMenu::Ctrl : 0);
        if (page==Setup && i==8) { show(Advanced); return; }
        if (page==Advanced && i==5) { show(ConditionsPage); return; }
        if (page==Advanced && i==4 && editor.hasOrder()) { editor.step=0; show(OrderPage); return; }
        if (page==OrderPage && !i) { editor.updateOrder(flags,direction,0); return; }
        if (page==OrderPage && i==7) { back(); return; }
        if (!host) return;
        if (page==Advanced && i==6)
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
        }
        else if ((page==Setup && i<4) || page==ConditionsPage)
        {
            editor.field=page==ConditionsPage ? SegmentMenu::healthField+i : i ? i-1 : SegmentMenu::sourceField;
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
        else if (page==Setup || page==Advanced)
        {
            strcpy_s(line[8],"More settings");
            if (d.newGame()) strcpy_s(line[0],"Save   New Game");
            else if (d.source==packSource) sprintf_s(line[0],"Save   %s",editor.packLabel());
            else sprintf_s(line[0],"Save   Slot %d",d.source);
            auto checkpoint=[&](int i,BYTE id){
                sprintf_s(line[i],"%s   %02d   %.28s",i==2 ? "Start" : "Finish",id,checkpointName(id));
            };
            checkpoint(2,d.first);
            checkpoint(3,d.last);
            strcpy_s(line[4],d.order.count ? "Custom splits" : "Story splits");
            strcpy_s(line[5],"Starting conditions");
            if (host && d.source==packSource)
                strcpy_s(line[6],editor.packed() && editor.packed()->reference ? "Ghost   Packed" : "Ghost   None");
            else if (host && reference) sprintf_s(line[6],"Ghost   %.15ls",references[reference-1].c_str()+9);
            else strcpy_s(line[6],!host && hasReference ? "Ghost   Shared" : "Ghost   None");
            strcpy_s(line[7],d.newGame() ? "Share route" : d.source==packSource ? "Share pack entry" : "Share save");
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
            else show(i==2 ? Private : Profile);
        }
        else if (page==Profile) profile.begin(i);
        else if (page==Private)
        {
            if (!i) return Create;
            show(Join);
        }
        else if (page==Directory)
        {
            browser.input(i);
            row=browser.row;
        }
        else if (page==Join) return i ? Connect : Paste;
        else if (page==Picker) chooseMission(i);
        else if (page>=Setup)
        {
            if (page==Setup && setupItem(i)==7) return host ? Publish : None;
            if (page==Setup && (setupItem(i)==2 || setupItem(i)==3))
            {
                const int field=setupItem(i);
                if (host && !editor.skipped(field-1)) { picker.open(editor.draft,field); show(Picker); }
                return None;
            }
            adjust(i,1,false);
        }
        else if (page==Room)
        {
            switch (roomItem(i))
            {
            case ProfileAction: show(Profile); break;
            case LeaveAction: return Leave;
            case CopyAction: return Copy;
            case RoleAction: return ToggleRole;
            case PlayersAction: show(Players); break;
            case SegmentAction: return !host && retry ? Retry : Edit;
            case StopAction: return Stop;
            case RaceAction:
                if (solo()) return Solo;
                if (host && (preparing || racing)) return restartable() ? Reset : Stop;
                if (startRow()) return canStart ? Start : None;
                return canReady ? ToggleReady : None;
            }
        }
        return None;
    }
};

}
