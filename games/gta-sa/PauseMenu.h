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
    enum Page { Closed, Home, Room, Players, Setup, Results, Directory };
    Page page=Closed;
    int row{},count{},returnRow{};
    MainMenu actions;
    MainMenu::Item items[8]{};
    TitleMenu form;
    char lines[8][80]{},hint[96]{};
    bool canStart{},canBrowse{};

    bool open() const { return page!=Closed; }
    void show(Page next)
    {
        if (next!=Directory && form.browser.open()) form.browser.close();
        page=next; row=0; count=0;
    }
    int rows() const { return count+1; }
    const char* heading() const
    {
        if (page==Directory) return form.browser.heading();
        return page==Setup ? form.heading() : page==Room ? "Room" : page==Players ? "Players" :
            page==Results ? "Results" : "GhostRun";
    }
    const char* label(int i) const
    {
        if (i<0 || i>count) return "";
        return i==count ? "Back" : lines[i];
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
        canBrowse=page==Room && c.link==MenuContext::Offline;
        canStart=c.canStart && (c.hostOnly || c.autoLoad);
        const char* prompt=race && *race ? race : network && *network ? network :
            "F6 in game for recording and playback";
        if (page==Directory)
        {
            count=form.browser.rows()-1;
            for (int i=0;i<count;++i) strcpy_s(lines[i],form.browser.label(i));
            prompt=form.browser.hint();
        }
        else if (page==Setup)
        {
            form.editor=segment;
            form.host=!segment.guest && !segment.locked;
            form.describeSetup();
            const bool root=form.page==TitleMenu::Setup;
            count=root ? (segment.draft.activity ? 5 : 7) : 8;
            for (int i=0;i<count;++i) strcpy_s(lines[i],form.setupRows[form.setupItem(i)]);
            if (root)
            {
                strcpy_s(lines[count-1],segment.locked ? "Setup locked" :
                    segment.draft.source==packSource && !segment.guest ?
                        (segment.online ? "Share pack entry and prepare slot 8" : "Apply pack entry to slot 8") :
                    segment.draft.source && segment.online && !segment.guest ? "Share my save and prepare slot 8" :
                    segment.guest ? "Download host's save" :
                    segment.online ? "Share V1 and prepare slot 8" : "Apply and prepare slot 8");
            }
            if (segment.locked || segment.mismatch || segment.result!=saves::Result::None)
                prompt=c.hostOnly && segment.result==saves::Result::Loaded ? "Segment prepared" : segment.message();
            else if (segment.guest) prompt="Host setup";
            else if (root && !row && segment.draft.activity && !segment.draft.source)
                prompt="Shift + Left / Right to choose a V1 save";
            else if (root && row==1 && segment.draft.satchel)
                prompt="Alternate San Fierro saves for V1 checkpoints 42-64";
            else if (root && segment.draft.source==packSource)
                prompt=segment.packed() && segment.packed()->native ? "Includes the pack's F3 replay" :
                    "No F3 replay. Local replay.rep stays in place.";
            else if (root && !row && segment.packs && !segment.packs->empty())
                prompt="Left from V1 for custom packs";
            else if (root && !segment.draft.source && (form.setupItem(row)==2 || row==count-1))
                prompt=v1Replay(segment.draft.first) ? "Includes the V1 replay for F3" :
                    "No F3 replay. Local replay.rep stays in place.";
            else if (form.page==TitleMenu::OrderPage && segment.orderWarning()) prompt=segment.orderWarning();
            else prompt="Left and right to change. Shift for larger steps.";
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
            if (page==Room && network && *network && (!race || !*race || c.racing || strstr(race,"READY")))
                prompt=network;
            if (page==Room && c.link==MenuContext::Online)
            {
                items[count]=MainMenu::itemCount;
                strcpy_s(lines[count++],"Players");
            }
            if (page==Home)
            {
                if (!c.hostOnly && race && strstr(race,"F9 READY")) prompt="Resume and press F9 to ready up";
                items[count]=MainMenu::itemCount;
                strcpy_s(lines[count++],c.link==MenuContext::Offline ? "Room   Offline" :
                    c.link==MenuContext::Connecting ? "Room   Connecting" : c.hostOnly ? "Room   Host only" :
                    c.host ? "Room   Host" : "Room   Joined");
            }
            if (canBrowse)
            {
                items[count]=MainMenu::itemCount;
                strcpy_s(lines[count++],"Create lobby");
                items[count]=MainMenu::itemCount;
                strcpy_s(lines[count++],"Browse lobbies");
            }
            actions.build(c);
            for (int i=0;i<actions.count && count<8;++i)
            {
                const auto item=actions.items[i];
                if ((MainMenu::section(item)==MainMenu::RoomSection)!=(page==Room)) continue;
                // Runners ready up and start in the world. Recording and
                // playback also need a live frame, available through F6.
                if (item==MainMenu::Ready || item==MainMenu::Finish || item==MainMenu::Record ||
                    item==MainMenu::Play || (item==MainMenu::Start && !c.hostOnly && !c.autoLoad) ||
                    (item==MainMenu::Reset && !c.racing)) continue;
                const char* name{};
                char value[40]{};
                actions.describe(item,c,now,name,value);
                if (item==MainMenu::Results) name="Results";
                if (item==MainMenu::Create) name="Create private room";
                if (item==MainMenu::Join) name="Join with code";
                if (item==MainMenu::Prepare && c.prepareError) prompt=c.prepareError;
                items[count]=item;
                sprintf_s(lines[count++],"%s%s%s",name,*value ? "   " : "",value);
            }
        }
        strcpy_s(hint,prompt);
        plain(hint);
        if (row<0 || row>count) row=0;
    }
    unsigned back()
    {
        if (page==Directory)
        {
            form.browser.back();
            if (!form.browser.open()) show(Room);
            else row=form.browser.row;
            return 0;
        }
        if (page==Players) { show(Room); return 0; }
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
        if (page==Directory)
        {
            if (!direction) form.browser.input(i);
            row=form.browser.row;
            return 0;
        }
        if (page==Setup)
        {
            if (form.page==TitleMenu::Setup && i==count-1)
            {
                if (direction || segment.locked) return 0;
                return SegmentMenu::Apply | (segment.draft.source && segment.online && !segment.guest ?
                    unsigned(SegmentMenu::Ctrl) : 0);
            }
            if (form.page==TitleMenu::OrderPage && i==7) return back();
            const auto before=form.page;
            form.adjust(i,direction ? direction : 1,fast,ctrl);
            segment.step=form.editor.step;
            if (form.host && (!(segment.draft==form.editor.draft) || segment.choice!=form.editor.choice))
            {
                segment.draft=form.editor.draft;
                segment.choice=form.editor.choice;
                segment.result=saves::Result::None;
            }
            if (before!=form.page) row=form.row;
            return 0;
        }
        const auto item=items[i];
        if (direction && item!=MainMenu::Role && item!=MainMenu::Hud && item!=MainMenu::Details) return 0;
        if (page==Home) returnRow=i;
        if (item==MainMenu::itemCount)
        {
            if (canBrowse)
            {
                show(Directory);
                form.browser.start(!i);
            }
            else show(page==Room ? Players : Room);
            return 0;
        }
        if (item==MainMenu::Results) { show(Results); return 0; }
        if (item==MainMenu::SetupItem)
        {
            form.show(TitleMenu::Setup);
            show(Setup);
            return SegmentMenu::Menu;
        }
        if (item==MainMenu::Start && !canStart) return 0;
        return actions.activate(item,now);
    }
};
}
