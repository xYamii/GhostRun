#pragma once
#include "core/WindowsApi.h"
#include <d3d9.h>
#include <cstring>

namespace ghost::bm::d3d
{
// The game shows every frame from one place:
//   push 0 (five times); push eax; call [ecx+0Ch]   eax = IDirect3DSwapChain9*
// Redirect that call and leave the Direct3D tables alone. Steam's overlay
// hooks whatever the table holds when a device is created or reset. With our
// function there it ended up calling itself until the stack ran out.
using Frame=void(*)(IDirect3DSwapChain9*);
inline Frame onFrame{};

inline HRESULT STDMETHODCALLTYPE present(IDirect3DSwapChain9* chain,const RECT* from,const RECT* to,
    HWND window,const RGNDATA* dirty,DWORD flags)
{
    if (onFrame) onFrame(chain);
    return chain->Present(from,to,window,dirty,flags);  // whoever hooks the table still runs
}

// Entered from the patched call with the last two pushes still missing.
__declspec(naked) inline void presentBridge()
{
    __asm
    {
        pop edx
        push 0
        push eax
        push edx
        jmp present
    }
}

inline constexpr BYTE callSite[]={0x6A,0x00,0x50,0xFF,0x51,0x0C};
inline bool install(BYTE* site,Frame frame)
{
    if (memcmp(site,callSite,sizeof(callSite))) return false;
    BYTE patch[sizeof(callSite)]={0xE8,0,0,0,0,0x90};
    const auto distance=DWORD(reinterpret_cast<uintptr_t>(&presentBridge)-reinterpret_cast<uintptr_t>(site)-5);
    memcpy(patch+1,&distance,sizeof(distance));
    DWORD access{};
    if (!VirtualProtect(site,sizeof(patch),PAGE_EXECUTE_READWRITE,&access)) return false;
    onFrame=frame;
    memcpy(site,patch,sizeof(patch));
    VirtualProtect(site,sizeof(patch),access,&access);
    FlushInstructionCache(GetCurrentProcess(),site,sizeof(patch));
    return true;
}
}
