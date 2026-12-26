#pragma once
#include "games/gta-common/Pose.h"
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace ghost::iii
{
// The supplied 1.1-layout executable. Code and initialized data have file
// offsets equal to RVAs. Never use these addresses before matches() succeeds.
constexpr uintptr_t base=0x400000, players=0x9414A8, scriptSpace=0x74B248,
    userPause=0x95CF34, codePause=0x95CF69, replayMode=0x95CF13,
    savePrefix=0x8E2870, width=0x8F4420, height=0x8F4424,
    displayCall=0x48E1E6, display=0x596190, passedCall=0x447FE3, checkpoint=0x4AB360,
    timerCall=0x48E543, timerUpdate=0x4AD060, processCall=0x48E55B, gameProcess=0x48C950,
    padControls=0x6F0360+0xDF,
    project=0x51C5D0, renderState=0x5A4680, primitive=0x5A46F0;
constexpr unsigned type=0x50, model=0x5C, health=0x2C0, armour=0x2C4,
    vehicle=0x310, inVehicle=0x314;

template<class T>
bool read(uintptr_t address,T& out)
{
    SIZE_T got{};
    return address>=0x10000 && address<=UINTPTR_MAX-sizeof(T) &&
        ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),
            &out,sizeof(T),&got) && got==sizeof(T);
}

template<class Read>
bool matches(Read get)
{
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 pe{};
    if (!get(base,dos) || dos.e_magic!=IMAGE_DOS_SIGNATURE || unsigned(dos.e_lfanew)>4096 ||
        !get(base+dos.e_lfanew,pe) || pe.Signature!=IMAGE_NT_SIGNATURE ||
        pe.FileHeader.Machine!=IMAGE_FILE_MACHINE_I386 || pe.FileHeader.TimeDateStamp!=0x504D6947 ||
        pe.OptionalHeader.ImageBase!=base || pe.OptionalHeader.SizeOfImage!=0x581000) return false;
    struct Signature { uintptr_t address; BYTE bytes[8]; };
    constexpr Signature signatures[]={
        {timerCall,{0xE8,0x18,0xEB,0x01,0,0xE8,0xC3,0x07}},
        {timerUpdate,{0x55,0xA1,0xF8,0x5A,0x88,0,0x89,0xE5}},
        {processCall,{0xE8,0xF0,0xE3,0xFF,0xFF,0xB9,0x76,0xCF}},
        {gameProcess,{0xE8,0x8B,0x5E,0,0,0xB9,0xF8,0xAC}},
        {0x48C9BB,{0x80,0x3D,0x69,0xCF,0x95,0,0,0x0F}},
        {0x49302A,{0x05,0x60,0x03,0x6F,0,0xC3,0x80,0xB9}},
        {0x493030,{0x80,0xB9,0xDF,0,0,0,0,0x53}},
        {0x447F95,{0xBE,0x48,0xB2,0x74,0,0x8D,0x84,0x24}},
        {displayCall,{0xE8,0xA5,0x7F,0x10,0x00,0xE8,0x50,0x42}},
        {display,{0x83,0xEC,0x10,0x80,0x3D,0x10,0x3B,0x65}},
        {display+0x1D,{0x80,0x3D,0x13,0xCF,0x95,0,0,0x75}},
        {passedCall-6,{0xFF,0x05,0x20,0x09,0x94,0x00,0xE8,0x78}},
        {passedCall,{0xE8,0x78,0x33,0x06,0x00,0x30,0xC0,0x81}},
        {checkpoint,{0xA1,0x40,0x2D,0x8F,0,0x01,0x05,0xBC}},
        {0x4A124A,{0x8B,0x04,0x85,0xA8,0x14,0x94,0,0xC3}}, // FindPlayerPed
        {0x4A11C5,{0x80,0xB9,0x14,0x03,0,0,0,0x74}},     // FindPlayerVehicle
        {0x59215F,{0x68,0x70,0x28,0x8E,0,0xE8,0x07,0xC7}},
        {project,{0x53,0x56,0x57,0xD9,0x05,0x78,0x2E,0x8E}},
        {renderState,{0xA1,0x28,0x12,0x66,0,0x83,0xEC,0x08}},
        {primitive,{0xA1,0x28,0x12,0x66,0,0xFF,0x60,0x30}},
    };
    for (const auto& s:signatures)
    {
        BYTE bytes[8]{};
        if (!get(s.address,bytes) || memcmp(bytes,s.bytes,sizeof(bytes))) return false;
    }
    return true;
}

// Scope the added pause or CPad bit to one engine call. GTA III uses a
// byte for DisablePlayerControls. Preserve flags changed by the game.
struct ScopedFlag
{
    volatile BYTE& flags;
    BYTE added;
    ScopedFlag(volatile BYTE& value,BYTE mask) : flags(value),added(BYTE(mask&~value))
    {
        if (added) flags|=added;
    }
    ~ScopedFlag() { if (added) flags&=BYTE(~added); }
};

inline bool validPose(const lan::Pose& p)
{
    if (p.area || p.vehicle>1 || (p.vehicle ? p.model<90 || p.model>150 : p.model!=0) ||
        !bounded(p.position,20000)) return false;
    for (auto v:{p.right,p.forward,p.up})
        if (!(std::abs(dot(v,v)-1)<.15f)) return false;
    return std::abs(dot(p.right,p.forward))<.15f && std::abs(dot(p.right,p.up))<.15f &&
        std::abs(dot(p.forward,p.up))<.15f;
}

inline bool sample(uintptr_t slot,Sample& out)
{
    uintptr_t ped{},entity{},check{};
    BYTE inside{},kind{};
    Sample s{};
    if (!read(slot,ped) || !ped || ped>UINTPTR_MAX-0x400 ||
        !read(ped+type,kind) || (kind&7)!=3 || !read(ped+inVehicle,inside) ||
        !read(ped+health,s.health) || !read(ped+armour,s.armour) ||
        !std::isfinite(s.health) || !std::isfinite(s.armour)) return false;
    entity=ped;
    s.riding=inside!=0;
    if (s.riding && (!read(ped+vehicle,entity) || !entity || entity>UINTPTR_MAX-0x100 ||
        !read(entity+type,kind) || (kind&7)!=2 || !read(entity+model,s.model))) return false;
    // CPlaceable has an embedded matrix. Never keep the entity pointer.
    if (!read(entity+4,s.right) || !read(entity+0x14,s.forward) || !read(entity+0x24,s.up) ||
        !read(entity+0x34,s.position) || !validPose(lan::encode(s)) ||
        !read(slot,check) || check!=ped) return false;
    out=s;
    return true;
}
}
