#include <windows.h>
#include "Race.h"
#include "Telemetry.h"
#include "Overlay.h"
#include "ReplayClothes.h"

static_assert(sizeof(void*) == 4);

extern "C" __declspec(dllexport) const ghost::Checkpoint* __cdecl
GhostRunCheckpoint(int satchel, int number)
{
    if (satchel != 0 && satchel != 1)
        return nullptr;
    return ghost::lookup(satchel != 0, number);
}

namespace
{
constexpr uintptr_t render2D = 0x53E230;
ghost::Replay replay;
ghost::Overlay overlay;
ghost::Models models;
constexpr uintptr_t restoreClothes = 0x45C7D0;

void __cdecl replayClothes(void* desc, const void* packet)
{
    ghost::restoreIfPresent(desc, packet,
        reinterpret_cast<ghost::RestoreClothes>(restoreClothes));
}

void recordFrame(DWORD now, uintptr_t entity, ghost::Sample& s, bool first)
{
    ghost::Sample target{};
    models.capture(entity,s);
    if (auto car=ghost::entryTarget(entity,s,target))
        models.capture(car,target);
    if (first)
        replay.record(now,s,target);
    else
        replay.capture(now,s,target);
}

void drawPlayback(DWORD now, const ghost::Sample& viewer, bool hud)
{
    ghost::Sample pose{}, target{};
    const bool visible = replay.pose(now,viewer.area,pose,&target);
    IDirect3DDevice9* device{};
    if ((!hud && !visible) || !ghost::readAt(0xC97C28,0,device) || !device)
        return;
    if (visible && target.riding)
        overlay.draw(device,replay,now,viewer,&target,false,models);
    overlay.draw(device,replay,now,viewer,visible ? &pose : nullptr,hud,models);
}

void __cdecl drawFrame()
{
    reinterpret_cast<void(__cdecl*)()>(render2D)();
    static bool hud = true;
    static unsigned previous = 0;
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid != GetCurrentProcessId())
    {
        previous = 7;
        return;
    }
    const unsigned keys = (GetAsyncKeyState(VK_F5) < 0 ? 1 : 0) |
        (GetAsyncKeyState(VK_F6) < 0 ? 2 : 0) | (GetAsyncKeyState(VK_F7) < 0 ? 4 : 0);
    const auto pressed = keys & ~previous;
    previous = keys;
    const DWORD now = GetTickCount();
    // Never sample the temporary replay player. An already playing F6 ghost
    // can still draw from its own data, using the last live area and position.
    static ghost::Sample lastLive{};
    BYTE nativeMode{};
    if (!ghost::readAt(0xA43088,0,nativeMode))
        return;
    ghost::Sample s{};
    if (nativeMode != 0)
    {
        replay.nativePlayback(now);
        drawPlayback(now,lastLive,false);
        return;
    }
    uintptr_t entity{};
    if (!ghost::sample(0xB7CD98, s, &entity))
        return;
    lastLive = s;
    if (pressed & 4)
        hud = !hud;
    if (pressed & 1)
    {
        if (replay.mode == ghost::Replay::Recording)
            replay.mode = ghost::Replay::Idle;
        else
        {
            models.reset();
            recordFrame(now,entity,s,true);
        }
    }
    else if (pressed & 2)
    {
        if (replay.mode == ghost::Replay::Playing)
            replay.mode = ghost::Replay::Idle;
        else
            replay.play(now);
    }
    if (replay.due(now))
        recordFrame(now,entity,s,false);
    drawPlayback(now,s,hud);
}

// Leave calls redirected by another mod alone.
void replaceCall(uintptr_t site, uintptr_t expected, uintptr_t target)
{
    BYTE opcode{};
    DWORD original{};
    if (!ghost::readAt(site,0,opcode) || opcode != 0xE8 ||
        !ghost::readAt(site,1,original) || site+5+original != expected)
        return;
    auto operand = reinterpret_cast<void*>(site+1);
    DWORD old{};
    if (!VirtualProtect(operand,sizeof(DWORD),PAGE_EXECUTE_READWRITE,&old))
        return;
    DWORD offset = target - (site+5);
    memcpy(operand,&offset,sizeof(offset));
    VirtualProtect(operand,sizeof(DWORD),old,&old);
    FlushInstructionCache(GetCurrentProcess(),operand,sizeof(DWORD));
}

void install(HMODULE self)
{
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(self), &pinned))
        return;
    replaceCall(0x53EB12, render2D, uintptr_t(&drawFrame));
    // Restricted to the redirected DealWithNewPedPacket in the tested US build.
    BYTE jump{};
    DWORD displacement{}, prologue{};
    if (ghost::readAt(0x45CEA0,0,jump) && jump == 0xE9 &&
        ghost::readAt(0x45CEA0,1,displacement) && 0x45CEA5u + displacement == 0x156ED70 &&
        ghost::readAt(restoreClothes,0,prologue) && prologue == 0x0824448B)
        replaceCall(0x156EE60, restoreClothes, uintptr_t(&replayClothes));
}
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;
    wchar_t exe[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    DWORD signature{};
    if (n < 11 || n >= MAX_PATH || _wcsicmp(exe + n - 11, L"\\gta_sa.exe") ||
        uintptr_t(GetModuleHandleW(nullptr)) != 0x400000 ||
        !ghost::readAt(0x82457C, 0, signature) || signature != 0x94BF)
        return TRUE;
    install(self);
    return TRUE;
}
