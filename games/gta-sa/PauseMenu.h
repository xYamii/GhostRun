#pragma once
#include "TitleMenu.h"
#include "Missions.h"

namespace ghost
{
inline constexpr BYTE pauseScreen=41, pauseSlot=6;
inline bool insertPauseEntry(NativeScreen& screen)
{
    const char keys[][8]={"FEP_RES","FEH_SGA","FEH_MAP","FEP_STA","FEH_BRI","FEP_OPT","FEP_QUI"};
    if (memcmp(screen.heading,"FET_PAU",8)) return false;
    for (int i=0;i<=pauseSlot;++i)
        if (memcmp(screen.items[i].key,keys[i],8)) return false;
    const NativeMenuEntry empty{};
    auto& quit=screen.items[pauseSlot];
    auto& last=screen.items[pauseSlot+1];
    if (quit.action!=5 || quit.target!=35 || quit.x || quit.y || memcmp(&last,&empty,sizeof(empty)))
        return false;
    // Zero coordinates let GTA lay out both rows below Options.
    last=quit;
    quit={5,"GR_PAUS",11,pauseScreen,0,0,0,3,0};
    return true;
}

// GTA draws and navigates these rows. Keep the commands from the drawn
// frame so a connection change cannot turn a click into a different action.
struct PauseMenu
{
    enum Page { Closed, Home, Room, Players, Setup, Results, Directory, Options, Profile };
    Page page=Closed;
    int row{},count{},returnRow{};
    MainMenu actions;
    enum Link { CreateLobby=MainMenu::itemCount, BrowseLobbies, ShowRoom, ShowPlayers, ShowOptions, ShowProfile, Opacity, Style };
    GhostOpacity opacity;
    HudStyle style;
    GhostLook look;
    bool displaySaveFailed{};
    int items[8]{};
    TitleMenu form;
    char lines[8][80]{},hint[96]{};
    bool canStart{},online{};

    bool open() const { return page!=Closed; }
    void show(Page next)
    {
        if (next!=Directory && form.browser.open()) form.browser.close();
        if (next!=Profile) form.profile={};
        page=next; row=0; count=0;
    }
    int rows() const { return count+1; }
    int groupBreak() const
    {
        if (page==Setup) return form.groupBreak();
        if (page==Home) return online ? count-2 : 2;
        return page==Room ? count-1 : 0;
    }
    const char* heading() const
    {
        if (page==Profile) return "Player settings";
        if (page==Directory) return form.browser.heading();
        return page==Setup ? form.heading() : page==Options ? "Settings" : page==Room ? (online ? "Lobby options" : "Private rooms") : page==Players ? "Players" :
            page==Results ? "Results" : online ? "Lobby" : "GhostRun";
    }
    const char* label(int i) const
    {
        if (i<0 || i>count) return "";
        return i==count ? (page==Home ? "Pause menu" : "Back") : lines[i];
    }
    static void plain(char* text)
    {
        // Names can contain GTA font commands.
        for (;*text;++text) if (*text=='~') *text='-';
    }
    void build(const MenuContext& c,const SegmentMenu& segment,const FinishFeed& feed,
               const char* network,const char* race,DWORD now)
    {
        count=0;
        online=c.link==MenuContext::Online;
        canStart=c.canStart && (c.hostOnly || c.autoLoad);
        const char* prompt=race && *race ? race : network && *network ? network :
            "F6 in game for recording and playback";
        if (page==Profile)
        {
            count=form.profileRows();
            for (int i=0;i<count;++i) strcpy_s(lines[i],form.profileLabel(i));
            prompt=form.profileHint(row);
        }
        else if (page==Directory)
        {
            count=form.browser.rows()-1;
            for (int i=0;i<count;++i) strcpy_s(lines[i],form.browser.label(i));
            prompt=form.browser.hint();
        }
        else if (page==Setup)
        {
            form.editor=segment;
            form.row=row;
            form.host=!segment.guest && !segment.locked;
            form.allowGhost=false;
            form.describeSetup();
            const bool root=form.page==TitleMenu::Setup;
            count=form.rows()-1;
            for (int i=0;i<count;++i) strcpy_s(lines[i],form.label(i));
            prompt=form.setupHint();
            if (root && form.host && segment.draft.newGame())
            {
                strcpy_s(lines[count-1],segment.online ? "Share route" : "Select route");
                if (!segment.online || (segment.confirmed && segment.draft==segment.selected))
                    prompt=segment.message();
            }
            else if (root && form.host)
            {
                strcpy_s(lines[count-1],segment.online ? "Share segment" :
                    segment.draft.source==packSource ? "Apply pack to slot 8" : "Prepare slot 8");
                if (row==count-1) prompt=segment.online ? "Prepare slot 8 and share the save with this lobby." :
                    "Prepare the selected save for offline practice.";
            }
            if (root && (segment.locked || segment.mismatch || segment.result!=saves::Result::None))
                prompt=segment.online && segment.result==saves::Result::Loaded && !segment.locked && !segment.mismatch ?
                    "Segment ready. Return to the lobby." : segment.message();
        }
        else if (page==Players)
        {
            prompt=!form.players ? "Disconnected" : c.running ? form.readiness : "A plus marks a ready player";
            for (int i=0;i<form.players && count<8;++i) strcpy_s(lines[count++],form.roster[i]);
        }
        else if (page==Results)
        {
            prompt=feed.results ? feed.title : "No results yet";
            for (unsigned i=0;feed.results && i<feed.lineCount && count<8;++i)
            {
                const auto& line=feed.lines[i];
                auto& text=lines[count++];
                char time[16]{};
                formatTime(line.time,time);
                sprintf_s(text,"%s   %s   %s",line.dnf ? "DNF" : ordinal(line.place),line.name,line.dnf ? "" : time);
                plain(text);
            }
        }
        else
        {
            auto add=[&](int item,const char* label) {
                if (count==8) return;
                items[count]=item;
                strcpy_s(lines[count++],label);
            };
            auto action=[&](MainMenu::Item item) {
                const char* name{};
                char value[40]{},line[80]{};
                actions.describe(item,c,now,name,value);
                sprintf_s(line,"%s%s%s",name,*value ? "   " : "",value);
                add(item,line);
            };
            if (page==Options)
            {
                if (c.take) action(MainMenu::Export);
                action(MainMenu::Hud);
                action(MainMenu::Details);
                char level[40]{};
                sprintf_s(level,"Ghost opacity   %u%%",opacity.percent);
                add(Opacity,level);
                for (int i=0;i<HudStyle::Count;++i)
                {
                    if (i==HudStyle::Corner)
                        sprintf_s(level,"%s   %s",HudStyle::labels[i],HudStyle::corners[style.values[i]]);
                    else sprintf_s(level,"%s   %d%%",HudStyle::labels[i],style.values[i]);
                    add(Style+i,level);
                }
                prompt=displaySaveFailed ? "Changed for this session. Cannot save GhostRunSA.ini." :
                    row>=0 && row<count && items[row]==Opacity ? "Left / right changes other runners' opacity. Radar arrows stay visible." :
                    row>=0 && row<count && items[row]>=Style ? "Left / right adjusts it. F6 in game shows changes live." :
                    "Your own ghost is under Player settings.";
            }
            else if (page==Room)
            {
                if (online)
                {
                    if (c.canChangeRole) action(MainMenu::Role);
                    if (c.host && c.roomCode) action(MainMenu::CopyCode);
                    if (c.canPrepare) action(MainMenu::Prepare);
                    add(MainMenu::Leave,"Leave lobby");
                    if (c.prepareError) prompt=c.prepareError;
                    else if (row<0 || row>=count) prompt="Return to the lobby.";
                    else if (items[row]==MainMenu::Role) prompt="Host only starts races without taking part.";
                    else if (items[row]==MainMenu::CopyCode) prompt="Copy this private invite for friends.";
                    else if (items[row]==MainMenu::Prepare) prompt="Prepare the current segment in slot 8.";
                    else prompt="Leaving disconnects you from the room.";
                }
                else if (c.link==MenuContext::Offline)
                {
                    add(MainMenu::Create,"Create private room");
                    add(MainMenu::Join,"Join with code");
                    action(c.roomFile ? MainMenu::Reconnect : MainMenu::Demo);
                    prompt="Private rooms stay out of the public list.";
                }
                else action(MainMenu::Cancel);
            }
            else if (page==Home)
            {
                if (online)
                {
                    if (c.host)
                    {
                        if (c.racing && c.prepared) action(MainMenu::Reset);
                        if (!c.racing && !c.preparing && (c.autoLoad || c.hostOnly))
                            add(MainMenu::Start,canStart ? "Start race   F10" : "Waiting for runners");
                        if (c.racing || c.preparing || c.canStop) action(MainMenu::Stop);
                    }
                    else if (!c.racing && !c.preparing && (c.ready || c.canReady))
                        add(MainMenu::Ready,c.ready ? "Unready" : "Ready");
                    if (!c.host || (!c.racing && !c.preparing))
                        add(MainMenu::SetupItem,*form.segmentSummary ? form.segmentSummary :
                            c.host ? "Segment setup" : "View segment");
                    add(ShowPlayers,*form.playerSummary ? form.playerSummary : "Players");
                    if (c.results) add(MainMenu::Results,"Results");
                    add(ShowRoom,"Lobby options");
                    if (c.prepareError) prompt=c.prepareError;
                    else if (race && *race && (c.preparing || c.racing || strstr(race,"Receiving") ||
                        strstr(race,"failed") || strstr(race,"protected"))) prompt=race;
                    else if (form.showRoomSummary) prompt=form.roomSummary;
                    else if (*form.readiness) prompt=form.readiness;
                }
                else if (c.link==MenuContext::Connecting) action(MainMenu::Cancel);
                else
                {
                    add(CreateLobby,"Create lobby");
                    add(BrowseLobbies,"Browse lobbies");
                    add(MainMenu::SetupItem,"Practice segment");
                    add(ShowRoom,"Private rooms");
                    if ((!network || !*network || strstr(network,"OFFLINE")) && (!race || !*race))
                        prompt="Host a race, find a lobby or practice offline.";
                }
                add(ShowOptions,"Ghost and display");
                add(ShowProfile,"Player settings");
                if (row==count-1) prompt="Change your nickname, relay and ghost.";
            }
        }
        strcpy_s(hint,prompt);
        plain(hint);
        if (row<0 || row>count) row=0;
    }
    unsigned back()
    {
        if (page==Profile && form.profile.editing()) { form.profile.finishEdit(false); return 0; }
        if (page==Directory)
        {
            form.browser.back();
            if (!form.browser.open()) { show(Home); row=returnRow; }
            else row=form.browser.row;
            return 0;
        }
        if (page==Players) { show(Home); row=returnRow; return 0; }
        if (page==Setup && form.page!=TitleMenu::Setup)
        {
            form.back();
            row=form.row;
            return 0;
        }
        const bool setup=page==Setup;
        if (page==Home) show(Closed);
        else { show(Home); row=returnRow; }
        return setup ? SegmentMenu::Menu : 0;
    }
    unsigned input(int i,int direction,bool fast,bool ctrl,SegmentMenu& segment,DWORD now)
    {
        if (i<0 || i>count) return 0;
        if (i==count) return direction ? 0 : back();
        if (page==Results || page==Players) return 0;
        if (page==Profile)
        {
            form.profileInput(i,direction);
            return 0;
        }
        if (page==Directory)
        {
            if (!direction) form.browser.input(i);
            row=form.browser.row;
            return 0;
        }
        if (page==Setup)
        {
            if (form.page==TitleMenu::Setup && form.host && i==count-1)
            {
                if (direction || segment.locked) return 0;
                return SegmentMenu::Apply | (segment.draft.source && segment.online && !segment.guest ?
                    unsigned(SegmentMenu::Ctrl) : 0);
            }
            if (form.page==TitleMenu::OrderPage && i==7) return back();
            const auto before=form.page;
            form.row=i;
            if (direction) form.adjust(i,direction,fast,ctrl);
            else form.activate(i);
            segment.step=form.editor.step;
            if (form.host && (!(segment.draft==form.editor.draft) || segment.choice!=form.editor.choice))
            {
                segment.draft=form.editor.draft;
                segment.choice=form.editor.choice;
                segment.savedDraft=form.editor.savedDraft;
                segment.savedChoice=form.editor.savedChoice;
                segment.result=saves::Result::None;
            }
            if (before!=form.page || before==TitleMenu::Picker) row=form.row;
            return 0;
        }
        const auto item=items[i];
        if (item==Opacity) { opacity.change(direction); return 0; }
        if (item>=Style && item<Style+HudStyle::Count) { style.change(item-Style,direction); return 0; }
        if (direction && item!=MainMenu::Role && item!=MainMenu::Hud && item!=MainMenu::Details) return 0;
        if (page==Home) returnRow=i;
        if (item==CreateLobby || item==BrowseLobbies)
        {
            show(Directory);
            form.browser.start(item==CreateLobby);
            return 0;
        }
        if (item==ShowRoom) { show(Room); return 0; }
        if (item==ShowPlayers) { show(Players); return 0; }
        if (item==ShowOptions) { show(Options); return 0; }
        if (item==ShowProfile) { show(Profile); return 0; }
        if (item==MainMenu::Results) { show(Results); return 0; }
        if (item==MainMenu::SetupItem)
        {
            form.show(TitleMenu::Setup);
            show(Setup);
            return SegmentMenu::Menu;
        }
        if (item==MainMenu::Start && !canStart) return 0;
        if (item==MainMenu::Leave || item==MainMenu::Create || item==MainMenu::Join ||
            item==MainMenu::Demo || item==MainMenu::Reconnect) show(Home);
        return actions.activate(MainMenu::Item(item),now);
    }
};
}
