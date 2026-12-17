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
inline bool readWeapon(uintptr_t ped,size_t index,WeaponSlot& out)
{
    return index<Loadout{}.size() && readAt(ped,0x5A0+(index+2)*0x1C,out);
}

inline WeaponChoice equippedWeapon()
{
    uintptr_t ped{};
    BYTE slot{};
    WeaponSlot item{};
    if (!readAt(0xB7CD98,0,ped) || !readAt(ped,0x718,slot) || slot<2 ||
        !readWeapon(ped,slot-2,item) || item.type>34 || item.total>65535 ||
        !weaponFor(slot-2,WORD(item.type))) return {};
    return {WORD(item.type),WORD(item.total)};
}

enum class WeaponStatus { Ready, Loading, Unavailable };

// Check every selected slot before making any inventory changes. Request
// models only for an F11-confirmed local load, never for a received pose.
template<class Calls=WeaponCalls>
inline WeaponStatus checkWeapons(uintptr_t ped,const Loadout& items,bool preload)
{
    if (items==Loadout{}) return WeaponStatus::Ready;
    if (!validLoadout(items) || !Calls::available()) return WeaponStatus::Unavailable;
    WORD missing[5]{};
    bool loading=false;
    for (size_t i=0;i<items.size();++i)
    {
        if (!items[i].type) continue;
        const auto& w=*weaponFor(i,items[i].type);
        // CWeaponInfo for standard skill and the player's existing CWeapon.
        struct Info { int model,secondary,slot; } info{};
        WeaponSlot current{};
        uintptr_t model{};
        BYTE state{};
        if (!readAt(0xC8AAB8,0x70*w.type+0xC,info) ||
            info.model!=w.model || info.secondary!=-1 || info.slot!=w.slot ||
            !readAt(0xA9B0C8,4*w.model,model) || model<0x10000 ||
            !readWeapon(ped,i,current) || current.type>34 ||
            (current.type && !weaponFor(i,WORD(current.type))) ||
            !readAt(0x8E4CD0,20*w.model,state) || state>4)
            return WeaponStatus::Unavailable;
        if (state!=1) loading=true;
        if (state==0) missing[i]=w.model;
    }
    if (preload)
        for (auto model:missing)
            if (model) Calls::request(model);
    return loading ? WeaponStatus::Loading : WeaponStatus::Ready;
}

template<class Calls=WeaponCalls>
inline bool applyWeapons(uintptr_t ped,const Loadout& items)
{
    if (checkWeapons<Calls>(ped,items,false)!=WeaponStatus::Ready) return false;
    for (size_t i=0;i<items.size();++i)
    {
        const auto item=items[i];
        if (!item.type) continue;
        if (Calls::give(ped,item.type,item.ammo)!=int(i+2)) return false;
        // GiveWeapon can add ammo already in this slot. SetAmmo clamps
        // the loaded clip as well as replacing the total.
        Calls::setAmmo(ped,item.type,item.ammo);
        WeaponSlot actual{};
        if (!readWeapon(ped,i,actual) || actual.type!=item.type ||
            actual.total!=item.ammo || actual.clip>actual.total) return false;
    }
    return true;
}
}
