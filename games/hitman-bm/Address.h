#pragma once
#include "core/WindowsApi.h"
#include <cstdint>
#include <cstring>

// Hitman: Blood Money, Steam build blood-build3-20060601-26089. The file on
// disk is packed. Its code is already unpacked when Windows loads our DLL, so
// matches() reads memory. Nothing here may be used until it returns true.
// RESEARCH.md records how each value was found.
namespace ghost::bm
{
constexpr uintptr_t base=0x400000;
constexpr DWORD imageSize=0x5C8000;

namespace data
{
constexpr uintptr_t system=0x81F820;            // g_pSysInterface
constexpr uintptr_t gameData=0x81F83C;          // g_pGameData
constexpr uintptr_t render=0x8ABA30;            // g_pRenderDll
constexpr uintptr_t meshes=0x8C2E08;            // mesh handle to address
constexpr uintptr_t objects=0x8B90C0;           // ZGeomBuffer, all scene objects
constexpr uintptr_t buildText=0x7552C0;
constexpr uintptr_t hitmanTable=0x78FE8C;       // ZHitman3
constexpr uintptr_t cameraTable=0x78CF5C;       // ZHM3CameraClass
constexpr uintptr_t textureTable=0x762E3C;      // ZTextureManagerD3D
}

namespace code
{
constexpr uintptr_t present=0x48BC94;           // last push 0, push eax, call [ecx+0Ch]
}

// Byte offsets inside ZSysInterface.
namespace sys
{
constexpr unsigned clock=0x48;                  // scene time, 1024 ticks per second
constexpr unsigned scene=0x2BC, sceneLength=0x80;
constexpr unsigned resolution=0x84;             // width, height
}
namespace game { constexpr unsigned player=0xA40, camera=0x6978; }
namespace geom { constexpr unsigned parent=0x50, control=0x3C, next=0x5E, object=0x60, mesh=0x68; }   // after a 48-byte transform
namespace render { constexpr unsigned textures=0x14, materials=0x1C; }
namespace hitman { constexpr unsigned geometry=0x4, model=0x6C, attached=0x84; }
namespace model { constexpr unsigned indexToId=0x8, idToIndex=0xC, bones=0x294, boneCount=99; }
namespace camera
{
constexpr unsigned geometry=0x4, control=0x2C, fieldOfView=0x40, aspect=0x174;
constexpr unsigned area=0x190;                  // left, top, right, bottom in pixels
}

struct Signature { uintptr_t at; BYTE bytes[12]; };
inline constexpr Signature signatures[]={
    {data::buildText+13,{'2','0','0','6','0','6','0','1','-','2','6','0'}},
    {0x4547C0,{0x56,0x8B,0xF1,0x8A,0x86,0x07,0x0B,0x00,0x00,0x84,0xC0,0x75}},  // RunMainOnce
    {0x5E1149,{0x0D,0x00,0x00,0x00,0x04,0x89,0x43,0x2C,0xA1,0x3C,0xF8,0x81}},  // main camera constructor
    {0x46D714,{0x85,0xC0,0x79,0x07,0x25,0xFF,0xFF,0xFF,0x7F,0xEB,0x07,0x8B}},  // mesh handle lookup
    {0x462B0D,{0x85,0xF6,0x74,0x28,0x8B,0x49,0x0C,0x8D,0x46,0xFF,0x83,0xF8}},  // object reference lookup
    {0x48EF5D,{0x6B,0xC0,0x44,0x8D,0x44,0x08,0x04,0x85,0xC0,0x74,0x1F,0x8B}},  // texture lookup
    {code::present-6,{0x6A,0x00,0x6A,0x00,0x6A,0x00,0x6A,0x00,0x50,0xFF,0x51,0x0C}},
};

inline bool readAt(uintptr_t at,void* output,size_t size)
{
    SIZE_T read{};
    return at && ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),output,size,&read) &&
        read==size;
}

// Tests pass an unpacked image loaded elsewhere. The plugin passes the module.
inline bool matches(uintptr_t image)
{
    for (const auto& s:signatures)
    {
        BYTE bytes[sizeof(s.bytes)]{};
        if (!readAt(image+(s.at-base),bytes,sizeof(bytes)) || memcmp(bytes,s.bytes,sizeof(bytes))) return false;
    }
    return true;
}

inline bool supportedProcess()
{
    const auto image=uintptr_t(GetModuleHandleW(nullptr));
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    return image==base && readAt(image,&dos,sizeof(dos)) && dos.e_magic==IMAGE_DOS_SIGNATURE &&
        readAt(image+dos.e_lfanew,&nt,sizeof(nt)) && nt.OptionalHeader.SizeOfImage==imageSize && matches(image);
}
}
