#pragma once
#include "core/WindowsApi.h"
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include "games/gta-common/Sample.h"

namespace ghost
{

// Read only our own process. Pointers may disappear during a load or respawn.
template<class T>
bool readAt(uintptr_t base, uintptr_t offset, T& out)
{
    if (base < 0x10000 || base > UINTPTR_MAX - offset - sizeof(T))
        return false;
    SIZE_T bytes = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(base + offset),
        &out, sizeof(T), &bytes) && bytes == sizeof(T);
}

inline bool readPose(uintptr_t entity, Sample& s)
{
    uintptr_t matrix{};
    if (!readAt(entity, 0x22, s.model) || !readAt(entity, 0x14, matrix) ||
        !readAt(matrix ? matrix : entity, matrix ? 0x30 : 4, s.position) ||
        !std::isfinite(s.health) || !std::isfinite(s.armour) ||
        !std::isfinite(s.position.x) || !std::isfinite(s.position.y) ||
        !std::isfinite(s.position.z))
        return false;
    if (matrix)
    {
        if (!readAt(matrix, 0, s.right) || !readAt(matrix, 16, s.forward) ||
            !readAt(matrix, 32, s.up))
            return false;
        for (auto v : {s.right, s.forward, s.up})
            if (!(v.x*v.x + v.y*v.y + v.z*v.z < 4.f))
                return false;
    }
    else
    {
        float heading{};
        if (!readAt(entity, 16, heading) || !std::isfinite(heading))
            return false;
        s.right = {std::cos(heading), std::sin(heading), 0};
        s.forward = {-s.right.y, s.right.x, 0};
        s.up = {0, 0, 1};
    }
    return true;
}

// CPlayerInfo::m_pRemoteVehicle is separate from the car occupied by CJ.
// Keep the regular player pose as fallback while the RC entity goes away.
inline uintptr_t remoteVehicle(uintptr_t playerSlot,Sample& player)
{
    uintptr_t vehicle{},check{};
    BYTE type{};
    Sample rc=player;
    if (!readAt(playerSlot,0xB0,vehicle) || !vehicle || !readAt(vehicle,0x36,type) || (type&7)!=2 ||
        !readAt(vehicle,0x2F,rc.area) || rc.area>18 || !readPose(vehicle,rc) ||
        !readAt(playerSlot,0xB0,check) || check!=vehicle) return 0;
    switch (rc.model)
    {
    case 441: case 464: case 465: case 501: case 564: case 594:
        rc.riding=true;
        player=rc;
        return vehicle;
    default: return 0;
    }
}

inline bool sample(uintptr_t playerSlot, Sample& out, uintptr_t* liveEntity = nullptr)
{
    uintptr_t ped{}, entity{}, check{};
    BYTE flags{};
    Sample s{};
    if (!readAt(playerSlot, 0, ped) || !readAt(ped, 0x46D, flags) ||
        !readAt(ped, 0x540, s.health) || !readAt(ped, 0x548, s.armour) ||
        !readAt(ped, 0x2F, s.area))
        return false;
    s.riding = (flags & 1) != 0;
    entity=remoteVehicle(playerSlot,s);
    if (!entity)
    {
        entity=ped;
        if (s.riding && !readAt(ped,0x58C,entity)) return false;
        if (!readPose(entity,s)) return false;
    }
    if (!readAt(playerSlot, 0, check) || check!=ped)
        return false;
    out = s;
    if (liveEntity)
        *liveEntity = entity;
    return true;
}

// GTA SA 1.0 US. Follow only the active primary task and verified child links.
// The ped's own vehicle pointer can still refer to the car just exited.
inline uintptr_t entryTarget(uintptr_t ped, const Sample& player, Sample& out)
{
    uintptr_t intelligence{}, task{};
    if (player.riding || !readAt(ped,0x47C,intelligence))
        return 0;
    for (unsigned i=0; i<5 && !task; ++i)
        if (!readAt(intelligence,4+i*4,task))
            return 0;
    for (unsigned depth=0; task && depth<12; ++depth)
    {
        uintptr_t table{}, child{}, parent{};
        if (!readAt(task,0,table))
            break;
        // CTaskComplexEnterCarAsDriver / CTaskComplexEnterCarAsPassenger
        if (table==0x86EAAC || table==0x86EADC)
        {
            uintptr_t vehicle{};
            BYTE type{}, aborting{};
            Sample target{};
            if (!readAt(task,0x3C,aborting) || aborting ||
                !readAt(task,0xC,vehicle) || !readAt(vehicle,0x36,type) || (type&7)!=2 ||
                !readAt(vehicle,0x2F,target.area) || target.area!=player.area ||
                !readPose(vehicle,target) || target.model<400 || target.model>611)
                return 0;
            target.riding=true;
            out=target;
            return vehicle;
        }
        if (!readAt(task,8,child) || !readAt(child,4,parent) || parent!=task)
            break;
        task=child;
    }
    return 0;
}
}
