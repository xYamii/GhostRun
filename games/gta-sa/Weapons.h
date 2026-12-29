#pragma once
#include "Loadout.h"
#include "Telemetry.h"

namespace ghost
{
// US 1.0 game-thread calls, guarded independently of the replay hooks.
struct WeaponCalls
{
    static bool available()
    {
        DWORD give{},ammo{},request{};
        return readAt(0x5E6080,0,give) && give==0x5C8B5351 &&
            readAt(0x5DF290,0,ammo) && ammo==0x0424448B &&
            readAt(0x4087E0,0,request) && request==0x245C8B53;
    }
    static void request(int model)
    {
        // Priority only. No persistent game/mission-required flags.
        reinterpret_cast<void(__cdecl*)(int,int)>(0x4087E0)(model,0x10);
    }
    static int give(uintptr_t ped,int type,unsigned ammo)
    {
        return reinterpret_cast<int(__thiscall*)(void*,int,unsigned,bool)>(0x5E6080)(
            reinterpret_cast<void*>(ped),type,ammo,true);
    }
    static void setAmmo(uintptr_t ped,int type,unsigned ammo)
    {
        reinterpret_cast<void(__thiscall*)(void*,int,unsigned)>(0x5DF290)(
            reinterpret_cast<void*>(ped),type,ammo);
    }
};

struct WeaponSlot
{
    DWORD type,state,clip,total;
};
inline bool readWeapon(uintptr_t ped,WORD slot,WeaponSlot& out)
{
    return slot<13 && readAt(ped,0x5A0+slot*0x1C,out);
}

inline EquippedWeapon equippedWeapon()
{
    uintptr_t ped{};
    BYTE slot{};
    WeaponSlot item{};
    if (!readAt(0xB7CD98,0,ped) || !readAt(ped,0x718,slot) ||
        !readWeapon(ped,slot,item) || item.type>65535 || item.total>65535 ||
        !weaponInSlot(slot,WORD(item.type))) return {};
    return {WORD(item.type),WORD(item.total)};
}

// Satchels use a second model and a dedicated detonator slot. Derive
// both locally so they are always checked and loaded together.
inline constexpr Weapon detonator{40,364,12,1,"Detonator"};
template<class Visit>
inline bool visitGrants(const Loadout& items,Visit visit)
{
    for (size_t i=0;i<items.size();++i)
    {
        const auto item=items[i];
        if (!item.type) continue;
        const auto* w=weaponFor(i,item.type);
        if (!w || !visit(*w,item.ammo)) return false;
        if (w->type==39 && !visit(detonator,detonator.rounds)) return false;
    }
    return true;
}

enum class WeaponStatus { Ready, Loading, Unavailable };

// Check every selected slot before making any inventory changes. Request
// models only for a locally confirmed load, never for a received pose.
template<class Calls=WeaponCalls>
inline WeaponStatus checkWeapons(uintptr_t ped,const Loadout& items,bool preload)
{
    if (items==Loadout{}) return WeaponStatus::Ready;
    if (!validLoadout(items) || !Calls::available()) return WeaponStatus::Unavailable;
    WORD missing[std::size(loadoutSlots)+1]{};
    size_t count=0;
    bool loading=false;
    const bool valid=visitGrants(items,[&](const Weapon& w,WORD) {
        // CWeaponInfo for standard skill and the player's existing CWeapon.
        struct Info { int model,secondary,slot; } info{};
        WeaponSlot current{};
        uintptr_t model{};
        BYTE state{};
        if (!readAt(0xC8AAB8,0x70*w.type+0xC,info) ||
            info.model!=w.model || info.secondary!=(w.type==39 ? int(detonator.model) : -1) || info.slot!=w.slot ||
            !readAt(0xA9B0C8,4*w.model,model) || model<0x10000 ||
            !readWeapon(ped,w.slot,current) || current.type>65535 ||
            (current.type && current.type!=w.type && !weaponInSlot(w.slot,WORD(current.type))) ||
            !readAt(0x8E4CD0,20*w.model,state) || state>4)
            return false;
        if (state!=1) loading=true;
        if (state==0) missing[count++]=w.model;
        return true;
    });
    if (!valid) return WeaponStatus::Unavailable;
    if (preload)
        for (size_t i=0;i<count;++i) Calls::request(missing[i]);
    return loading ? WeaponStatus::Loading : WeaponStatus::Ready;
}

template<class Calls=WeaponCalls>
inline bool applyWeapons(uintptr_t ped,const Loadout& items)
{
    if (checkWeapons<Calls>(ped,items,false)!=WeaponStatus::Ready) return false;
    return visitGrants(items,[&](const Weapon& w,WORD ammo) {
        if (Calls::give(ped,w.type,ammo)!=w.slot) return false;
        // GiveWeapon can add ammo already in this slot. SetAmmo clamps
        // the loaded clip as well as replacing the total.
        Calls::setAmmo(ped,w.type,ammo);
        WeaponSlot actual{};
        return readWeapon(ped,w.slot,actual) && actual.type==w.type &&
            actual.total==ammo && actual.clip<=actual.total;
    });
}
}
