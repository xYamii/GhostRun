#pragma once
#include "Telemetry.h"
#include <cstring>
#include <iterator>

namespace ghost
{
// Default PED group, partial, non-looping clips that fade out on finish.
// The game already owns both the animation data and the associations.
struct Gesture { int id; const char* label; };
inline constexpr const char* gesturePages[]={"GESTURES","CASUAL","REACTIONS"};
inline constexpr Gesture gestures[]={
    // Keep the original wheel positions on the first page.
    {13,"Taxi"}, {166,"Chat 1"}, {144,"Taunt"}, {165,"Look back"}, {164,"Shove"}, {168,"Chat 3"},
    {167,"Chat 2"}, {145,"Pick up"}, {146,"Hang up"}, {135,"Scratch"}, {153,"Door"}, {4,"Look out"},
    {143,"Cower"}, {35,"Flinch R"}, {38,"Hit wall"}, {184,"Gut hit"}, {126,"Dodge"}, {33,"Flinch L"}
};

struct GestureWheel
{
    static constexpr int count=6, pages=int(std::size(gesturePages)), total=int(std::size(gestures));
    static_assert(count*pages==total);
    static constexpr float step=6.2831853f/count;
    bool open{},held{};
    int page{},choice=-1;
    float x{},y{};

    // Remember the last page, never the selection, between uses.
    int index(int sector) const { return page*count+sector; }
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
            choice=choice<0 ? (direction>0 ? 0 : count-1) : (choice+count+direction)%count;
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

// SA 1.0 US CAnimManager::BlendAnimation. Only called for local input on
// the game thread. Reject an incompatible hook, group or unloaded clump.
inline bool playGesture(uintptr_t ped,int choice)
{
    if (choice<0 || choice>=GestureWheel::total) return false;
    constexpr uintptr_t blend=0x4D4610;
    constexpr BYTE entry[]={0x83,0xEC,0x14,0x8B,0x4C,0x24,0x18,0x8B,0x15,0x34,0xEA,0xB4,0x00};
    BYTE code[sizeof(entry)]{},type{};
    uintptr_t current{},clump{},offset{},data{},head{},groups{},associations{};
    int size{},first{};
    const int id=gestures[choice].id;
    WORD flags{};
    if (!readAt(blend,0,code) || memcmp(code,entry,sizeof(code)) ||
        !readAt(0xB7CD98,0,current) || current!=ped || !readAt(ped,0x18,clump) ||
        !readAt(clump,0,type) || type!=2 || !readAt(0xB5F878,0,offset) || !offset || offset>4096 ||
        !readAt(clump,offset,data) || !readAt(data,0,head) || !readAt(0xB4EA34,0,groups) ||
        !readAt(groups,4,associations) || !readAt(groups,8,size) || size<=id ||
        !readAt(groups,12,first) || first || !readAt(associations,20*id+10,flags) ||
        (flags&0x3A)!=0x18) return false;
    using Blend=void*(__cdecl*)(void*,int,int,float);
    return reinterpret_cast<Blend>(blend)(reinterpret_cast<void*>(clump),0,id,4.f)!=nullptr;
}
}
