#pragma once
#include "Telemetry.h"

namespace ghost
{
// CMenuManager's screen table, one 226-byte entry per page.
#pragma pack(push,1)
struct NativeEntry
{
    short action;
    char key[8];
    char slot,target;
    WORD x,y;
    short align;
};
struct NativeScreen
{
    char name[8];
    short previous;
    NativeEntry items[12];
};
#pragma pack(pop)
static_assert(sizeof(NativeEntry)==18 && sizeof(NativeScreen)==226);

inline constexpr char ghostKey[8]="GR_MENU";
// A page number the game never uses. The hook on SwitchToNewScreen sees it
// first and opens GhostRun, so the game never indexes its table with it.
constexpr char ghostTarget=100;
constexpr short changeMenu=4;

// Put the GhostRun row just above Quit. Any other layout is left alone.
inline bool insertGhostRow(NativeScreen& screen,const char* heading)
{
    if (strncmp(screen.name,heading,sizeof(screen.name))) return false;
    int quit=-1;
    for (int i=0;i<12;++i)
    {
        if (!memcmp(screen.items[i].key,"FEP_QUI",8)) quit=i;
        if (!memcmp(screen.items[i].key,ghostKey,8)) return false;
    }
    const NativeEntry empty{};
    if (quit<1 || quit>10 || memcmp(&screen.items[quit+1],&empty,sizeof(empty))) return false;
    auto row=screen.items[quit];
    // Zero coordinates make the game place the row below the previous one.
    if (row.action!=changeMenu || row.x || row.y) return false;
    screen.items[quit+1]=row;
    memcpy(row.key,ghostKey,8);
    row.target=ghostTarget;
    screen.items[quit]=row;
    return true;
}

// The game draws its own page behind ours. Empty that page during the call,
// so only the backdrop and the logo appear.
struct ScopedBlankPage
{
    NativeScreen* screen;
    NativeScreen saved{};
    explicit ScopedBlankPage(NativeScreen* page) : screen(page)
    {
        if (!screen) return;
        saved=*screen;
        memset(screen,0,sizeof(*screen));
        screen->previous=saved.previous;
    }
    ~ScopedBlankPage() { if (screen) *screen=saved; }
    ScopedBlankPage(const ScopedBlankPage&)=delete;
    ScopedBlankPage& operator=(const ScopedBlankPage&)=delete;
};
}
