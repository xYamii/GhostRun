#pragma once
#include "Menu.h"
#include <string>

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
    enum Page { Closed, Home, Join, Room, Players };
    enum Action { None, Create, Paste, Connect, Copy, Leave };
    Page page=Closed;
    int row{};
    bool connected{},host{},busy{};
    bool waiting{};
    DWORD requestedAt{};
    std::string code;
    char status[96]{}, roster[8][32]{};
    int players{};

    void clearCode()
    {
        if (!code.empty()) SecureZeroMemory(code.data(),code.size());
        code.clear();
    }
    void show(Page next)
    {
        clearCode();
        waiting=false;
        page=next;
        row=0;
        status[0]=0;
    }
    // Keep the initiating page stable across short async lookups. The
    // masked label survives the wait, but the pasted secret does not.
    void beginConnection(DWORD now)
    {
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
        if (page==Join) { show(Home); row=1; }
        else if (page==Players) { show(Room); row=host ? 1 : 0; }
        else show(Closed);
    }
    int rows() const
    {
        if (page==Closed) return 0;
        if (page==Players) return players+1;
        if (page==Room) return busy ? 2 : host ? 4 : 3;
        return 3;
    }
    const char* heading() const
    {
        return page==Players ? "Players" : page==Room ? "Lobby" : "GhostRun";
    }
    const char* prompt() const
    {
        if (page==Players) return "Players in this room";
        if (*status) return status;
        if (page==Home) return "Create or join a room";
        if (page==Join) return code.empty() && !waiting ? "Paste your room code with Ctrl+V" : "Room code pasted";
        return host ? "You are hosting this room" : "You are in the room";
    }
    const char* label(int i) const
    {
        if (i<0 || i>=rows()) return "";
        if (i==rows()-1) return page==Room ? "Back to main menu" : "Back";
        if (page==Home) return i ? "Join room" : "Create room";
        if (page==Join) return i ? "Join room" : code.empty() && !waiting ? "Paste room code" : "Room code   ********";
        if (page==Players) return roster[i];
        if (busy) return "Cancel connection";
        if (host && !i) return "Copy room code";
        return i==rows()-2 ? "Leave room" : "Players";
    }
    Action activate(int i)
    {
        if (i<0 || i>=rows()) return None;
        if (waiting) return i==rows()-1 ? Leave : None;
        if (i==rows()-1) { back(); return None; }
        if (page==Home)
        {
            if (!i) return Create;
            show(Join);
        }
        else if (page==Join) return i ? Connect : Paste;
        else if (page==Room)
        {
            if (host && !i) return Copy;
            if (i==rows()-2) return Leave;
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

// GTA reads the same screen table for input and drawing. Borrow the Start
// Game layout only during those calls, including any edits by other mods.
struct ScopedTitleScreen
{
    NativeScreen* screen;
    NativeScreen saved{};
    ScopedTitleScreen(NativeScreen* target,const TitleMenu& t) : screen(target)
    {
        if (!screen) return;
        saved=*screen;
        *screen={"GR_HEAD",34,3,{}};
        screen->items[0]={1,"GR_HINT",11,0,0,80,96,1,0};
        for (int i=0;i<t.rows();++i)
        {
            const bool back=i==t.rows()-1;
            screen->items[i+1]={BYTE(back ? 2 : 5),"GR_ITEM",11,1,0,
                short(back ? (t.page==TitleMenu::Room ? 335 : 490) : 80),short(back ? 380 : 148+i*29),1,0};
        }
    }
    ~ScopedTitleScreen() { if (screen) *screen=saved; }
    ScopedTitleScreen(const ScopedTitleScreen&)=delete;
    ScopedTitleScreen& operator=(const ScopedTitleScreen&)=delete;
};
}
