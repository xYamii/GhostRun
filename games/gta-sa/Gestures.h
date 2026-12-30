#pragma once
#include "Telemetry.h"
#include <cstring>
#include <iterator>

namespace ghost
{
// Partial, non-looping clips that fade out on finish. Those with an id use
// the default PED group, which the game always keeps loaded. The others
// name a clip in one of the game's own IFP blocks, streamed on demand.
// Each page takes the next six entries. The last page may be shorter, and {}
// leaves a gap anywhere else.
// Loop repeats until F7 or another gesture. Nsfw is only shown to runners who
// allow it in their settings. Combine them with |. A PED gesture passes
// nullptr for its block and clip: {13,"Taxi",nullptr,nullptr,Loop}.
enum GestureFlag : unsigned { Loop=1, Nsfw=2 };
struct Gesture { int id; const char* label; const char* block=nullptr; const char* clip=nullptr; unsigned flags=0; };
inline constexpr const char* gesturePages[]={"GESTURES","CASUAL","REACTIONS","MEMES","FINISH","PARTY"};
inline constexpr Gesture gestures[]={
    // Keep the original wheel positions on the first page.
    {13,"Taxi"}, {166,"Chat 1"}, {144,"Taunt"}, {165,"Look back"}, {164,"Shove"}, {168,"Chat 3"},
    {167,"Chat 2"}, {145,"Pick up"}, {146,"Hang up"}, {-1,"Scratch","MISC","Scratchballs_01"}, {153,"Door"}, {4,"Look out"},
    {143,"Cower"}, {35,"Flinch R"}, {38,"Hit wall"}, {184,"Gut hit"}, {126,"Dodge"}, {33,"Flinch L"},
    {-1,"Laugh","RAPPING","Laugh_01"}, {-1,"Nope","MISC","plyr_shkhead"}, {-1,"Air slap","MISC","bitchslap"},
    {-1,"Too slow","PLAYIDLES","time"}, {-1,"Panic","ON_LOOKERS","panic_loop",Loop}, {-1,"Stretch","PLAYIDLES","stretch"},
    {-1,"Winner","OTB","wtchrace_win"}, {-1,"Rage quit","OTB","wtchrace_lose"}, {-1,"Come on","OTB","wtchrace_cmon"},
    {-1,"Clap","DANCING","bd_clap"}, {-1,"Wave","ON_LOOKERS","wave_loop"}, {-1,"Bring it","RIOT","RIOT_challenge"},
    {-1,"Freestyle","RAPPING","RAP_A_Loop",Loop}, {-1,"Mic drop","RAPPING","RAP_C_Loop",Loop}, {-1,"Groove","DANCING","dnce_M_a",Loop},
    {-1,"Boogie","DANCING","dnce_M_d",Loop}, {-1,"G-Funk","GFUNK","Dance_G5",Loop}, {-1,"Blowjob sit", "BLOWJOBZ", "BJ_Couch_Loop_W", Loop|Nsfw}
};

struct GestureWheel
{
    static constexpr int count=6, pages=int(std::size(gesturePages)), total=int(std::size(gestures));
    static_assert(total<=count*pages && total>count*(pages-1),"Each page title needs one to six gestures");
    static constexpr float step=6.2831853f/count;
    bool open{},held{};
    int page{},choice=-1;
    float x{},y{};
    const Gesture* items=gestures;
    int size=total;
    bool hideNsfw{};    // leave their places empty

    // Remember the last page, never the selection, between uses.
    int index(int sector) const { return page*count+sector; }
    const char* label(int sector) const
    {
        const int i=index(sector);
        return i<size && !(hideNsfw && (items[i].flags&Nsfw)) ? items[i].label : nullptr;
    }
    void cancel() { open=false; choice=-1; x=y=0; }
    // Cancel until key-up when another UI, a load, or a race takes over.
    int update(bool allowed,bool down,int direction,float dx,float dy,int scroll=0)
    {
        const bool start=down && !held;
        held=down;
        if (!allowed) cancel();
        else if (start) open=true;
        if (!open) return -1;
        if (down && scroll) page=(page+pages+(scroll>0 ? 1 : -1))%pages;
        if (direction)
        {
            // Step over empty places. A page without gestures selects nothing.
            int next=choice<0 ? (direction>0 ? count-1 : 0) : choice;
            for (int i=0;i<count;++i)
            {
                next=(next+count+direction)%count;
                if (label(next)) break;
            }
            choice=next;
            x=y=0;
        }
        else if (dx || dy)
        {
            x+=dx;
            y+=dy;
            const float length=std::hypot(x,y);
            if (!std::isfinite(length)) { cancel(); return -1; }
            if (length>48) { x*=48/length; y*=48/length; }
            choice=length<8 ? -1 : (int(std::round(std::atan2(x,-y)/step))+count)%count;
        }
        if (choice>=0 && !label(choice)) choice=-1;
        if (down) return -1;
        const int result=choice<0 ? -1 : index(choice);
        cancel();
        return result;
    }
};

inline bool freeToGesture(const Sample& player)
{
    int mission{};
    float fade{};
    WORD controls{};
    return !player.riding && player.health>0 && readAt(0xB73566,0,controls) && !controls &&
        readAt(0xB6FC24,0,fade) && fade==0 && readAt(0xA49960,4*409,mission) && !mission;
}

// The local player's animated clump, or 0. Never keep it between frames.
inline uintptr_t gestureClump(uintptr_t ped)
{
    BYTE type{};
    uintptr_t current{},clump{},offset{},data{},head{};
    return readAt(0xB7CD98,0,current) && current==ped && readAt(ped,0x18,clump) &&
        readAt(clump,0,type) && type==2 && readAt(0xB5F878,0,offset) && offset && offset<=4096 &&
        readAt(clump,offset,data) && readAt(data,0,head) ? clump : 0;
}

// SA 1.0 US animation calls. Only used for local input on the game thread.
struct GestureCalls
{
    template<size_t N>
    static bool matches(uintptr_t address,const BYTE (&expected)[N])
    {
        BYTE code[N]{};
        return readAt(address,0,code) && !memcmp(code,expected,N);
    }
    // Default PED group. Reject an incompatible hook, group or unloaded clump.
    static uintptr_t playPed(uintptr_t ped,int id)
    {
        constexpr uintptr_t blend=0x4D4610;
        constexpr BYTE entry[]={0x83,0xEC,0x14,0x8B,0x4C,0x24,0x18,0x8B,0x15,0x34,0xEA,0xB4,0x00};
        uintptr_t groups{},associations{};
        int size{},first{};
        WORD flags{};
        const auto clump=matches(blend,entry) ? gestureClump(ped) : 0;
        if (!clump || !readAt(0xB4EA34,0,groups) ||
            !readAt(groups,4,associations) || !readAt(groups,8,size) || size<=id ||
            !readAt(groups,12,first) || first || !readAt(associations,20*id+10,flags) ||
            (flags&0x3A)!=0x18) return 0;
        using Blend=void*(__cdecl*)(void*,int,int,float);
        return uintptr_t(reinterpret_cast<Blend>(blend)(reinterpret_cast<void*>(clump),0,id,4.f));
    }
    // The block table, IFP streaming range and entry points of 1.0 US.
    // A limit adjuster that moved any of them changes these bytes.
    static bool available()
    {
        constexpr BYTE table[]={0x2D,0xA0,0xD4,0xB5,0x00},range[]={0xE7,0x63,0x00,0x00};
        constexpr BYTE states[]={0x80,0x3C,0x95,0xD0,0x4C,0x8E,0x00,0x01};
        constexpr BYTE request[]={0x53,0x8B,0x5C,0x24,0x0C,0x55,0x8B,0x6C,0x24,0x0C};
        constexpr BYTE find[]={0x8B,0x44,0x24,0x04,0x56,0x50,0xE8};
        constexpr BYTE blend[]={0x6A,0xFF,0x68,0x6B,0xBD,0x83,0x00,0x64,0xA1};
        return matches(0x4D39A5,table) && matches(0x408F10,range) && matches(0x47EFFF,states) &&
            matches(0x4087E0,request) && matches(0x4D42F0,find) && matches(0x4D4410,blend);
    }
    static void request(int model)
    {
        // The streamer discards an IFP request without one of flags 2, 4 or
        // 8 unless a requested model uses it (0x40CBDE). Use 8 like the game's
        // own model requests: the block can still be dropped again later.
        reinterpret_cast<void(__cdecl*)(int,int)>(0x4087E0)(model,8);
    }
    static uintptr_t find(const char* clip,uintptr_t block)
    {
        return reinterpret_cast<uintptr_t(__cdecl*)(const char*,uintptr_t)>(0x4D42F0)(clip,block);
    }
    // Partial, once, fading out on finish. The game references the block
    // for as long as the clip plays.
    static uintptr_t blend(uintptr_t ped,uintptr_t hierarchy)
    {
        const auto clump=gestureClump(ped);
        using Blend=void*(__cdecl*)(void*,uintptr_t,int,float);
        return clump ? uintptr_t(reinterpret_cast<Blend>(0x4D4410)(reinterpret_cast<void*>(clump),hierarchy,0x18,4.f)) : 0;
    }
    // CAnimBlendAssociation: list link +4, hierarchy +0x14, blend delta +0x1C
    // and flags +0x2E, as BlendAnimation itself walks them (0x4D4453).
    static uintptr_t hierarchy(uintptr_t association)
    {
        uintptr_t clip{};
        return readAt(association,0x14,clip) ? clip : 0;
    }
    static uintptr_t playing(uintptr_t ped,uintptr_t clip)
    {
        uintptr_t offset{},data{},link{};
        const auto clump=gestureClump(ped);
        if (!clump || !readAt(0xB5F878,0,offset) || !readAt(clump,offset,data) || !readAt(data,0,link)) return 0;
        for (int i=0;link && i<64;++i)
        {
            if (hierarchy(link-4)==clip) return link-4;
            if (!readAt(link,0,link)) return 0;
        }
        return 0;
    }
    static void loop(uintptr_t association)
    {
        // Looped instead of removed on finish.
        auto& flags=*reinterpret_cast<volatile WORD*>(association+0x2E);
        flags=WORD((flags&~8) | 2);
    }
    static void stop(uintptr_t association)
    {
        // Fade out, then let the game remove it, as for a replaced clip.
        *reinterpret_cast<volatile float*>(association+0x1C)=-4.f;
        auto& flags=*reinterpret_cast<volatile WORD*>(association+0x2E);
        flags=WORD(flags | 4);
    }
};

// One pending gesture. Archive clips stream in without holding up a frame.
struct GesturePlayer
{
    enum Result { Idle, Waiting, Played, Failed };
    static constexpr DWORD timeout=3000;
    static constexpr int firstBlock=25575,maxBlocks=180;
    int choice=-1;
    uintptr_t ped{};
    DWORD since{};
    bool requested{};
    // The clip now playing, found again in the player's list every frame.
    int active=-1;
    uintptr_t clip{};
    bool stopping{};

    bool nsfw() const { return active>=0 && (gestures[active].flags&Nsfw); }
    bool looping() const { return active>=0 && !stopping && (gestures[active].flags&Loop); }
    // Call every frame. Losing control ends a loop, as does the caller's stop.
    // Hiding Nsfw gestures ends one that is still playing, looped or not.
    template<class Calls=GestureCalls>
    void track(uintptr_t player,bool allowed,bool stop,bool hideNsfw=false)
    {
        if (active<0) return;
        const auto association=player==ped ? Calls::playing(player,clip) : 0;
        if (!association) { active=-1; return; }
        if (!stopping && ((looping() && (stop || !allowed)) || (hideNsfw && nsfw()))) { stopping=true; Calls::stop(association); }
    }
    bool waiting() const { return choice>=0; }
    void cancel() { choice=-1; requested=false; }
    // A newer selection replaces the one still loading.
    void select(int index,uintptr_t player,DWORD now)
    {
        cancel();
        if (index<0 || index>=GestureWheel::total || !gestures[index].label) return;
        choice=index;
        if (player!=ped) active=-1;
        ped=player;
        since=now;
    }
    static int blockIndex(const char* name)
    {
        int count{};
        if (!readAt(0xB4EA30,0,count) || count<1 || count>maxBlocks) return -1;
        for (int i=0;i<count;++i)
        {
            char entry[16]{};
            if (readAt(0xB5D4A0,32*i,entry) && !_strnicmp(entry,name,sizeof(entry))) return i;
        }
        return -1;
    }
    template<class Calls=GestureCalls>
    Result update(uintptr_t player,bool allowed,DWORD now)
    {
        if (!waiting()) return Idle;
        if (!allowed || player!=ped) { cancel(); return Idle; }
        const auto& gesture=gestures[choice];
        if (!gesture.block) return finish<Calls>(Calls::playPed(ped,gesture.id));
        const int index=Calls::available() ? blockIndex(gesture.block) : -1;
        BYTE state{},loaded{};
        if (index<0 || now-since>=timeout ||
            !readAt(0x8E4CD0,20*(firstBlock+index),state) || state>4) return finish<Calls>(0);
        const uintptr_t block=0xB5D4A0+32*index;
        if (state==1 && readAt(block,0x10,loaded) && loaded)
        {
            const auto hierarchy=Calls::find(gesture.clip,block);
            int owner=-1;
            return finish<Calls>(hierarchy && readAt(hierarchy,0xC,owner) && owner==index ? Calls::blend(ped,hierarchy) : 0);
        }
        if (!state && !requested) { requested=true; Calls::request(firstBlock+index); }
        return Waiting;
    }
private:
    template<class Calls>
    Result finish(uintptr_t association)
    {
        const int played=choice;
        cancel();
        if (!association) return Failed;
        active=played;
        stopping=false;
        clip=Calls::hierarchy(association);
        if (gestures[active].flags&Loop) Calls::loop(association);
        return Played;
    }
};
}
