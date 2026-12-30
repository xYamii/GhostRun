#pragma once
#include "MissionPicker.h"
#include "core/ui/LobbyBrowser.h"
#include "core/ui/PlayerSettings.h"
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
    enum Page { Closed, Home, Private, Join, Room, Players, Directory, Profile, Setup, Advanced, Picker, ConditionsPage, MoreWeapons, OrderPage };
    enum Action { None, Create, Paste, Connect, Copy, Leave, ToggleReady, Edit, Publish, Retry,
                  ToggleRole, Start, Reset, Stop, Solo };
    LobbyBrowser browser;
    PlayerSettings profile;
    // Ghost settings below the nickname and relay, when the plugin has them.
    static constexpr int lookRow=2;
    GhostLook* look{};
    mutable char lookLine[80]{};
    int profileRows() const { return lookRow+(look ? int(GhostLook::Count) : 0); }
    const char* profileLabel(int i) const
    {
        if (!look || i<lookRow) return profile.label(i);
        char value[24]{};
        look->describe(i-lookRow,value);
        sprintf_s(lookLine,"%s   %s",GhostLook::labels[i-lookRow],value);
        return lookLine;
    }
    const char* profileHint(int i) const
    {
        return look && i>=lookRow && i<profileRows() && !profile.editing() ? look->hint(i-lookRow) : profile.hint(i);
    }
    void profileInput(int i,int direction)
    {
        if (i<0 || i>=profileRows() || profile.editing()) return;
        if (i>=lookRow) look->change(i-lookRow,direction ? direction : 1);
        else if (!direction) profile.begin(i);
    }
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
    // Eight native rows plus Back. Health, armour, preset and a link
    // leave four editable slots on the first page.
    static constexpr int firstSlots=4, moreRow=3+firstSlots;
    static_assert(std::size(loadoutSlots)-firstSlots<=8);
    int loadoutIndex(int i) const { return page==MoreWeapons ? firstSlots+i : i-3; }
    char setupRows[9][72]{},progress[80]{};
    Page page=Closed;
    int row{};
    bool connected{},host{},busy{};
    bool ready{},canReady{},hostOnly{},canStart{},racing{},running{};
    bool soloSlot{},preparing{},shareRequired{};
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
            if (host && shareRequired) return "Review segment";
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
        else if (page==Picker) { show(Setup); row=picker.returnRow(); }
        else if (page==Advanced) { show(Setup); row=groupBreak(); }
        else if (page==OrderPage && editor.raceList()) { show(Setup); row=editor.tournament() ? 2 : 3; }
        else if (page==MoreWeapons) { show(ConditionsPage); row=moreRow; }
        else if (page==ConditionsPage || page==OrderPage)
        {
            const int previous=page==OrderPage || editor.draft.activity ? 0 : 1;
            show(Advanced);
            row=previous;
        }
        else show(Closed);
    }
    // Both frontends share the setup fields. Activities have Goal in
    // place of Start / Finish. Advanced controls live one level deeper.
    int setupItem(int i) const
    {
        if (page==Advanced) return i+4+int(editor.draft.activity!=0);
        if (page!=Setup) return i;
        if (editor.draft.customChiliad() && i>=3)
        {
            if (i==3) return 4;
            --i;
        }
        if (editor.draft.newGame() && i>=(editor.draft.bigSmoke() ? 4 : 3)) return 7;
        if (editor.draft.activity && !editor.truckLevels() && i>=2) ++i;
        return i==4 ? 8 : i==5 ? 7 : i;
    }
    bool searchable(int field) const
    {
        return page==Setup && ((!editor.draft.activity && (field==2 || field==3)) ||
            (editor.draft.activity==RaceWin && field==3));
    }
    int rows() const
    {
        if (page==Closed) return 0;
        if (page==Home) return 5;
        if (page==Directory) return browser.rows();
        if (page==Players) return players+1;
        if (page==Room) return roomItems()+1;
        if (page==Setup) return 6+int(host)-int(editor.draft.activity!=0)-int(editor.draft.newGame())+
            int(editor.draft.customChiliad() || editor.truckLevels());
        if (page==Advanced) return 2+int(!editor.draft.activity)+int(allowGhost);
        if (page==Picker) return picker.rows();
        if (page==MoreWeapons) return int(std::size(loadoutSlots))-firstSlots+1;
        if (page==ConditionsPage || page==OrderPage) return 9;
        if (page==Profile) return profileRows()+1;
        return 3;
    }
    // Extra space before secondary actions on sparse native pages.
    int groupBreak() const
    {
        if (page==Room && !busy) return rows()-2;
        if (page==Home) return 2;
        if (page==Setup) return editor.draft.activity && !editor.draft.customChiliad() && !editor.truckLevels() ? 3 : 4;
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
        if (page==Picker) return picker.raceGoals ? "Races and schools" : picker.field==2 ? "Start mission" : "Finish mission";
        if (page==Advanced) return "More settings";
        if (page==ConditionsPage) return "Loadout";
        if (page==MoreWeapons) return "More weapons";
        if (page==OrderPage) return editor.draft.customChiliad() ? "Chiliad courses" :
            editor.tournament() ? "Race list" : editor.draft.splitLabel();
        return page==Players ? "Players" : page==Room ? "Lobby" : "GhostRun";
    }
    const char* setupHint() const
    {
        if (page==Picker) return picker.hint;
        if (page==Advanced)
        {
            if (row==rows()-1) return "Return to the segment.";
            if (setupItem(row)==4) return host ? "Review or reorder individual mission splits." : "Review the host's mission splits.";
            if (setupItem(row)==5) return "Set starting health, armour and weapons.";
            return "Choose a recorded ghost with left and right.";
        }
        if (page==OrderPage && editor.orderWarning()) return editor.orderWarning();
        if (editor.draft.customChiliad())
        {
            if (page==Setup && setupItem(row)==4) return "Open the list to select one course or change the order.";
            if (page==OrderPage) return !host ? "Use the first row to review the course order." :
                row==1 ? "Changing to a course already on the list swaps the two." :
                "Choose Race only this for a single downhill race.";
        }
        if (page==Setup && setupItem(row)==3 && editor.draft.activity==Challenges)
            return challenge::hint(editor.draft.last);
        if (page==OrderPage && editor.tournament())
        {
            static char hint[96];
            tournament::Preview art{};
            const auto list=editor.draft.order;
            const int id=list.count ? list.ids[(std::min)(editor.step,int(list.count)-1)]-1 : -1;
            if (!tournament::preview(id,art)) return "Preview unavailable.";
            sprintf_s(hint,"%s   Preview %s %s unavailable.",tournament::venueNames[tournament::courses[id].venue],
                art.dictionary,art.texture);
            return hint;
        }
        if (page==ConditionsPage && row==moreRow) return "Rifles, heavy weapons, explosives, tools, melee, equipment, hand and gifts.";
        if (!host) return "The host chooses the segment and starting conditions.";
        if ((page==ConditionsPage || page==MoreWeapons) && row<rows()-1)
        {
            const int index=loadoutIndex(row);
            if (index>=0) return loadoutSlots[index].ammo ?
                "Ammo with left / right and Ctrl (1), Shift (10) or both (100)." :
                "Left / right changes the item. Original keeps the save's item.";
        }
        if (page!=Setup) return "Use left and right to change a value. Hold Shift for larger steps.";
        if (row==rows()-1) return "Return to the lobby.";
        const int field=setupItem(row);
        if (editor.draft.bigSmoke())
            return "Big Smoke starts a New Game at GO. Choose Finish to time more missions.";
        if (editor.draft.newGame())
        {
            if (field==3) return "Left / right changes the goal. Hold Shift for steps of 10.";
            if (editor.draft.activity==UniqueStunts) return editor.draft.fullGoal() ?
                "Land 69 jumps and discover all 70, in either order." : "Only successfully landed jumps count.";
            if (editor.draft.activity==AllHotdogs)
                return "Buy once from each of the 14 chilli dog stands and 6 hotdog vans.";
            if (editor.draft.activity==AllCollectibles)
                return "Tags, snapshots, horseshoes and oysters count in any order.";
            return "New Game starts at GO. The opening cutscene and skips count.";
        }
        if (field==1 && !editor.draft.activity) return editor.draft.dlcMissions() ?
            "Zero, Cesar and Heist. Choose a start from 87 to 99." :
            "Story missions 1 to 86. Press right for DLC Missions.";
        if (field==8) return editor.draft.activity ? "Adjust health, armour and weapons." : "Edit split order, health, armour and weapons.";
        if (field==3 && editor.draft.activity==RaceWin) return "Select Goal to search by name or number.";
        if (field==3 && editor.tournament()) return "Press Enter to build the race list.";
        if (editor.truckLevels() && field==2) return "Choose the first Trucking level. Level 8 is the last delivery.";
        if (editor.truckLevels() && field==3) return "Exit the truck after a delivery to return for the next one.";
        if (field==2 || (field==3 && !editor.draft.activity))
            return editor.skipped(field-1) ? "Custom splits control this field. Use More settings to reset the order." :
                "Press Enter to search by mission name or number.";
        if (field==7) return editor.draft.source==packSource ? "Share this pack entry and its included files." :
            editor.draft.source ? "Share this save and your current F3 replay." :
            v1Replay(editor.draft.first) ? "This checkpoint includes an F3 replay." : "Share this checkpoint with the lobby.";
        if (!field && editor.draft.activity && !editor.draft.source) return "Shift + left / right changes the checkpoint.";
        if (!field) return "Left for packs, right for personal save slots.";
        return "Use left and right to change the selection.";
    }
    const char* prompt() const
    {
        if (page==Profile) return profileHint(row);
        if (page==Directory) return browser.hint();
        if (*status) return status;
        if (page==Private) return "Private rooms stay out of the public list.";
        if (page==Home) return row==3 ? "Change your nickname, relay and ghost." : "Host a race or find a lobby on your network.";
        if (page==Join) return "Only join trusted hosts. Shared saves and replays download automatically.";
        if (page>=Setup) return setupHint();
        if (page==Players) return "A plus marks a ready player.";
        if (*progress) return progress;
        if (page==Room && !busy && row<rows()-1)
        {
            switch (roomItem(row))
            {
            case ProfileAction: return "Change your nickname, relay and ghost.";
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
        if (page==Profile) return profileLabel(i);
        if (page==Private) return i ? "Join with code" : "Create private room";
        if (page==Directory) return browser.label(i);
        if (page==Join) return i ? "Join room" : code.empty() && !waiting ? "Paste room code" : "Room code   ********";
        if (page==Players) return roster[i];
        if (page==Picker) return picker.label(i);
        if (page>=Setup) return setupRows[setupItem(i)];
        return roomLabel(i);
    }
    void chooseResult(int i)
    {
        if (!host || editor.skipped(picker.field-1)) { back(); return; }
        if (!i) { picker.typing=true; picker.describe(); return; }
        if (i>picker.visible()) { picker.turn(1); row=1; return; }
        if (i<1) return;
        const auto old=editor.draft;
        const BYTE id=picker.matches[picker.first+i-1];
        if (picker.raceGoals) editor.setGoal(id);
        else editor.setCheckpoint(picker.field-1,id);
        if (editor.draft.bigSmoke()) reference=0;
        if (!(old==editor.draft)) dirty=edited=true;
        back();
    }
    void adjust(int i,int direction,bool fast,bool ctrl=false)
    {
        if (i<0 || i>=rows()-1) return;
        if (page==Profile) { profileInput(i,direction); return; }
        if (page==Picker) { picker.turn(direction); row=picker.visible() ? 1 : 0; return; }
        if (page==Setup && setupItem(i)==7) return;
        i=setupItem(i);
        const auto previous=editor.draft;
        const auto previousChoice=editor.choice;
        const int oldReference=reference;
        const unsigned flags=(fast ? SegmentMenu::Fast : 0)|(ctrl ? SegmentMenu::Ctrl : 0);
        if (page==Setup && i==8) { show(Advanced); return; }
        if (page==Advanced && i==5) { show(ConditionsPage); return; }
        if (page==ConditionsPage && i==moreRow) { show(MoreWeapons); return; }
        if (page==Advanced && i==4 && editor.hasOrder()) { editor.step=0; show(OrderPage); return; }
        if (page==Setup && ((i==3 && editor.tournament()) || (i==4 && editor.draft.customChiliad())))
        {
            editor.step=0;
            show(OrderPage);
            return;
        }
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
        else if ((page==Setup && i<4) || page==ConditionsPage || page==MoreWeapons)
        {
            editor.field=page==Setup ? (i ? i-1 : SegmentMenu::sourceField) : 9+loadoutIndex(i);
            if (editor.skipped(editor.field)) return;
            editor.visible=true;
            editor.update(flags|(direction>0 ? SegmentMenu::Right : SegmentMenu::Left),0,false,{});
        }
        if (editor.draft.bigSmoke()) reference=0;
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
        if (page==ConditionsPage || page==MoreWeapons)
        {
            const auto& c=d.settings;
            if (page==ConditionsPage)
            {
                if (c.health) sprintf_s(line[0],"Health   %d",c.health); else strcpy_s(line[0],"Health   Original");
                if (c.armour) sprintf_s(line[1],"Armour   %d",c.armour-1); else strcpy_s(line[1],"Armour   Original");
                const int preset=presetIndex(c.items);
                sprintf_s(line[2],"Preset   %s",preset<0 ? "Custom" : presets[preset].name);
                strcpy_s(line[moreRow],"More weapons");
            }
            const int end=page==ConditionsPage ? moreRow : rows()-1;
            for (int r=page==ConditionsPage ? 3 : 0;r<end;++r)
            {
                const int i=loadoutIndex(r);
                auto& text=line[r];
                const auto item=c.items[i];
                const auto* w=weaponFor(i,item.type);
                const auto& slot=loadoutSlots[i];
                if (w && slot.ammo) sprintf_s(text,"%s   %s  %d",slot.name,w->name,item.ammo);
                else sprintf_s(text,"%s   %s",slot.name,w ? w->name : "Original");
            }
        }
        else if (page==OrderPage && editor.raceList())
        {
            const auto& list=d.order;
            if (editor.step>=list.count) editor.step=0;
            char race[48]{};
            if (d.customChiliad())
            {
                const auto* course=challenge::course(list.ids[editor.step]);
                strcpy_s(race,course ? course->title : "None");
            }
            else tournament::label(list.count ? list.ids[editor.step]-1 : -1,race);
            sprintf_s(line[0],"Race   %d of %d",list.count ? editor.step+1 : 0,list.count);
            sprintf_s(line[1],"Course   %.32s",race);
            strcpy_s(line[2],"Move earlier"); strcpy_s(line[3],"Move later");
            strcpy_s(line[4],"Add to list"); strcpy_s(line[5],"Remove race");
            strcpy_s(line[6],"Race only this"); strcpy_s(line[7],"Done");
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
            strcpy_s(line[6],d.dlcMissions() ? "Use DLC order" : "Use story order"); strcpy_s(line[7],"Done");
        }
        else if (page==Setup || page==Advanced)
        {
            strcpy_s(line[8],"More settings");
            if (d.newGame()) strcpy_s(line[0],d.bigSmoke() ? "Save   New Game" : "Start   New Game");
            else if (d.source==packSource) sprintf_s(line[0],"Save   %s",editor.packLabel());
            else if (d.source) sprintf_s(line[0],"Save   Slot %d",d.source);
            else
            {
                char text[48]{};
                editor.builtinLabel(text);
                sprintf_s(line[0],"Save   %s",text);
            }
            sprintf_s(line[1],"Route   %s",d.activityName());
            auto checkpoint=[&](int i,BYTE id){
                sprintf_s(line[i],"%s   %03d   %.28s",i==2 ? "Start" : "Finish",id,checkpointName(d,id));
            };
            if (!d.activity)
            {
                checkpoint(2,d.first);
                checkpoint(3,d.last);
                strcpy_s(line[4],d.order.count ? "Custom splits" : d.splitLabel());
            }
            else if (d.activity==Tournament)
            {
                const auto* first=tournament::course(d.leg(0));
                sprintf_s(line[3],"Races   %u   %.24s%s",d.legs(),first ? first->name : "",d.legs()>1 ? " ..." : "");
            }
            else if (d.activity==RaceWin)
                sprintf_s(line[3],"Goal   %.32s",raceGoalName(d.last));
            else
            {
                char goal[48]{};
                if (editor.truckLevels()) sprintf_s(line[2],"First level   %u",1u+d.settings.truckOffset);
                d.goalLabel(goal);
                sprintf_s(line[3],"Goal   %s",goal);
                if (d.customChiliad())
                {
                    d.chiliadLabel(goal);
                    sprintf_s(line[4],"Courses   %s",goal);
                }
            }
            strcpy_s(line[5],d.activity ? "Loadout" : "Starting conditions");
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
        else if (page==Profile) profileInput(i,0);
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
        else if (page==Picker) chooseResult(i);
        else if (page>=Setup)
        {
            const int field=setupItem(i);
            if (page==Setup && field==7) return host ? Publish : None;
            if (searchable(field))
            {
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
                if (host && shareRequired) return Edit;
                if (startRow()) return canStart ? Start : None;
                return canReady ? ToggleReady : None;
            }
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
        ScopedTitleScreen(target,t.rows(),34,3,t.page==TitleMenu::Room || t.page==TitleMenu::Home ? 335 : 490,t.groupBreak()) {}
    ScopedTitleScreen(NativeScreen* target,int rows,BYTE parent,BYTE selection,short backX=490,int group=0) : screen(target)
    {
        if (!screen) return;
        saved=*screen;
        *screen={"GR_HEAD",parent,selection,{}};
        screen->items[0]={1,"GR_HINT",11,0,0,80,96,1,0};
        // One table drives navigation, hit testing and drawing. Keep Back
        // inside GTA's safe area and leave at least 29 units per item.
        const int gap=group>0 && rows<=8 ? 14 : 0;
        const int step=rows>2 ? (std::min)(40,(203-gap)/(rows-2)) : 40;
        for (int i=0;i<rows;++i)
        {
            const bool back=i==rows-1;
            screen->items[i+1]={BYTE(back ? 2 : 5),"GR_ITEM",11,1,0,
                short(back ? backX : 80),short(back ? 380 : 148+i*step+(i>=group ? gap : 0)),1,0};
        }
    }
    ~ScopedTitleScreen() { if (screen) *screen=saved; }
    ScopedTitleScreen(const ScopedTitleScreen&)=delete;
    ScopedTitleScreen& operator=(const ScopedTitleScreen&)=delete;
};
}
