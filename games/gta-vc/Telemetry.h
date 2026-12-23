#pragma once
#include "Address.h"
#include <cmath>
#include <cstring>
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

namespace vc
{
inline bool matches()
{
    for (const auto& s:signatures)
    {
        BYTE bytes[sizeof(s.bytes)]{};
        if (!readAt(s.at,0,bytes) || memcmp(bytes,s.bytes,sizeof(bytes))) return false;
    }
    return true;
}
constexpr BYTE maxInterior=18;
constexpr WORD firstVehicle=130, lastVehicle=236;
constexpr bool vehicleModel(WORD model) { return model>=firstVehicle && model<=lastVehicle; }
inline bool bike(WORD model) { return model==166 || model==178 || (model>=191 && model<=193) || model==198; }

// The matrix is embedded in the entity: vtable, then right, forward, up
// and position in 16-byte rows. CPed fields follow CPhysical.
constexpr unsigned right=4, forward=0x14, up=0x24, position=0x34, clump=0x4C, type=0x50,
    model=0x5C, area=0x5F, pedState=0x244, health=0x354, armour=0x358, vehicle=0x3A8, inVehicle=0x3AC;
enum : DWORD { Carjack=56, EnterCar=58 };
}

inline bool readPose(uintptr_t entity, Sample& s)
{
    if (!readAt(entity,vc::model,s.model) || !readAt(entity,vc::position,s.position) ||
        !readAt(entity,vc::right,s.right) || !readAt(entity,vc::forward,s.forward) ||
        !readAt(entity,vc::up,s.up) || !std::isfinite(s.health) || !std::isfinite(s.armour) ||
        !std::isfinite(s.position.x) || !std::isfinite(s.position.y) || !std::isfinite(s.position.z))
        return false;
    for (auto v : {s.right, s.forward, s.up})
        if (!(v.x*v.x + v.y*v.y + v.z*v.z < 4.f))
            return false;
    return true;
}

inline bool isVehicle(uintptr_t entity)
{
    BYTE type{};
    return readAt(entity,vc::type,type) && (type&7)==2;
}

inline bool sample(uintptr_t playerSlot, Sample& out, uintptr_t* liveEntity = nullptr)
{
    uintptr_t ped{}, entity{}, check{};
    BYTE inside{};
    Sample s{};
    if (!readAt(playerSlot,0,ped) || !readAt(ped,vc::inVehicle,inside) ||
        !readAt(ped,vc::health,s.health) || !readAt(ped,vc::armour,s.armour) ||
        !readAt(ped,vc::area,s.area))
        return false;
    s.riding = inside != 0;
    entity = ped;
    if (s.riding && (!readAt(ped,vc::vehicle,entity) || !isVehicle(entity)))
        return false;
    if (!readPose(entity,s) || !readAt(playerSlot,0,check) || check!=ped)
        return false;
    if (!s.riding) s.model=0;   // a skin or outfit is local, never sent
    out = s;
    if (liveEntity)
        *liveEntity = entity;
    return true;
}

// The car the player is getting into, for the moment before they sit in it.
inline uintptr_t entryTarget(uintptr_t ped, const Sample& player, Sample& out)
{
    uintptr_t vehicle{};
    DWORD state{};
    Sample target{};
    if (player.riding || !readAt(ped,vc::pedState,state) ||
        (state!=vc::Carjack && state!=vc::EnterCar) || !readAt(ped,vc::vehicle,vehicle) ||
        !isVehicle(vehicle) || !readAt(vehicle,vc::area,target.area) || target.area!=player.area ||
        !readPose(vehicle,target) || !vc::vehicleModel(target.model))
        return 0;
    target.riding=true;
    out=target;
    return vehicle;
}
}
