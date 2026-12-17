#include "Live.h"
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
ghost::lan::Live lanGame;
HMODULE moduleHandle{};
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
    const auto* menu=lanGame.menu.visible ? &lanGame.menu : nullptr;
    if ((!hud && !visible && !menu) || !ghost::readAt(0xC97C28,0,device) || !device)
        return;
    if (visible && target.riding)
        overlay.draw(device,replay,now,viewer,&target,false,models);
    overlay.draw(device,replay,now,viewer,visible ? &pose : nullptr,hud,models,lanGame.label(),0,lanGame.raceLabel(),menu,&lanGame.standings);
}

// The timer and simulation get the same decision for this frame. Code pause
// is restored before rendering, so input polling, the HUD and LAN stay alive.
bool freezeFrame{};
ghost::saves::LoadCheck loadCheck;
using ReadFileFn=DWORD(__cdecl*)(void*,BYTE*,DWORD);
const auto gameRead=reinterpret_cast<ReadFileFn>(0x538950);

void __cdecl restartTimer()
{
    // Both New Game and Load Game pass here before GenericLoad.
    freezeFrame=false;
    lanGame.restarting();
    reinterpret_cast<void(__cdecl*)()>(0x5617E0)();
}
DWORD __cdecl readSave(void* file,BYTE* buffer,DWORD count)
{
    const DWORD got=gameRead(file,buffer,count);
    if (loadCheck.active())
    {
        DWORD offset{}, length{};
        ghost::readAt(0xC16EF4,0,offset);
        ghost::readAt(0xC16EF8,0,length);
        loadCheck.observe(file,buffer,got,offset,length);
    }
    return got;
}
int __cdecl closeSave(void* file)
{
    // Only the success path, after the last block and before GTA's fclose.
    loadCheck.beforeClose(file,gameRead);
    return reinterpret_cast<int(__cdecl*)(void*)>(0x5389D0)(file);
}
bool __cdecl loadGame(BYTE* flag)
{
    // GTA passes this filename to CFileMgr::OpenFile during GenericLoad.
    char path[104]{};
    if (lanGame.expectsLoad() && ghost::readAt(0xC15FC8,0,path) && memchr(path,0,sizeof(path)))
        loadCheck.begin(path);
    const bool ok=reinterpret_cast<bool(__cdecl*)(BYTE*)>(0x5D17B0)(flag);
    lanGame.loaded(GetTickCount(),loadCheck.finish(ok,lanGame.menu.selected));
    return ok;
}
void __cdecl updateGameTimer()
{
    freezeFrame=lanGame.frozen(GetTickCount());
    ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(0xB7CB48),
        reinterpret_cast<void(__cdecl*)()>(0x561B10));
}
void __cdecl processGame()
{
    ghost::blockMovement(lanGame.blockingMovement(),*reinterpret_cast<volatile WORD*>(0xB73566),[] {
        ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(0xB7CB48),
            reinterpret_cast<void(__cdecl*)()>(0x53BEE0));
    });
    if (*reinterpret_cast<volatile BYTE*>(0xB7CB49))
        lanGame.pausedFrame(GetTickCount());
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
        previous = 4095;
        return;
    }
    const unsigned keys = (GetAsyncKeyState(VK_F5) < 0 ? 1 : 0) |
        (GetAsyncKeyState(VK_F6) < 0 ? 2 : 0) | (GetAsyncKeyState(VK_F7) < 0 ? 4 : 0) |
        (GetAsyncKeyState(VK_F8) < 0 ? 8 : 0) | (GetAsyncKeyState(VK_F9) < 0 ? 16 : 0) |
        (GetAsyncKeyState(VK_F10) < 0 ? 32 : 0) |
        (GetAsyncKeyState(VK_F4) < 0 ? 64 : 0) | (GetAsyncKeyState(VK_UP) < 0 ? 128 : 0) |
        (GetAsyncKeyState(VK_DOWN) < 0 ? 256 : 0) | (GetAsyncKeyState(VK_LEFT) < 0 ? 512 : 0) |
        (GetAsyncKeyState(VK_RIGHT) < 0 ? 1024 : 0) | (GetAsyncKeyState(VK_F11) < 0 ? 2048 : 0);
    auto pressed = keys & ~previous;
    if (GetAsyncKeyState(VK_SHIFT)<0) pressed|=ghost::SegmentMenu::Fast;
    if (GetAsyncKeyState(VK_CONTROL)<0) pressed|=ghost::SegmentMenu::Ctrl;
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
        lanGame.menu.visible=false;
        replay.nativePlayback(now);
        lanGame.frame(moduleHandle,now,0,lastLive,0,overlay,replay,false);
        drawPlayback(now,lastLive,false);
        return;
    }
    uintptr_t entity{};
    if (!ghost::sample(0xB7CD98, s, &entity))
        return;
    lastLive = s;
    if ((pressed&ghost::SegmentMenu::Menu) || lanGame.menu.visible)
        pressed=ghost::SegmentMenu::menuKeys(pressed);
    if (pressed & 4)
    {
        if (GetAsyncKeyState(VK_SHIFT)<0)
            overlay.toggleDetails();
        else
            hud = !hud;
    }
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
    lanGame.frame(moduleHandle,now,pressed,s,entity,overlay,replay,hud);
    drawPlayback(now,s,hud);
}

// Leave calls redirected by another mod alone. A tail jump (E9) is
// replaced the same way, for functions the game reaches by jmp.
bool replaceCall(uintptr_t site, uintptr_t expected, uintptr_t target, BYTE kind=0xE8)
{
    BYTE opcode{};
    DWORD original{};
    if (!ghost::readAt(site,0,opcode) || opcode != kind ||
        !ghost::readAt(site,1,original) || site+5+original != expected)
        return false;
    auto operand = reinterpret_cast<void*>(site+1);
    DWORD old{};
    if (!VirtualProtect(operand,sizeof(DWORD),PAGE_EXECUTE_READWRITE,&old))
        return false;
    DWORD offset = target - (site+5);
    memcpy(operand,&offset,sizeof(offset));
    VirtualProtect(operand,sizeof(DWORD),old,&old);
    FlushInstructionCache(GetCurrentProcess(),operand,sizeof(DWORD));
    return true;
}

// CRadar::DrawBlips, reached by jmp from the HUD radar and by call from the
// pause-menu map. Any argument is passed through unchanged.
constexpr uintptr_t drawBlips = 0x588050;
void __cdecl radarBlips(DWORD argument)
{
    reinterpret_cast<void(__cdecl*)(DWORD)>(drawBlips)(argument);
    lanGame.drawRadar(GetTickCount());
}

void install(HMODULE self)
{
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(self), &pinned))
        return;
    if (replaceCall(0x53EB12, render2D, uintptr_t(&drawFrame)))
        lanGame.hooksReady=replaceCall(0x53E968,0x561B10,uintptr_t(&updateGameTimer)) &&
            replaceCall(0x53E981,0x53BEE0,uintptr_t(&processGame));
    if (lanGame.hooksReady)
        lanGame.loadHook=replaceCall(0x53C6A1,0x5617E0,uintptr_t(&restartTimer)) &&
            replaceCall(0x5D10F5,0x538950,uintptr_t(&readSave)) &&
            replaceCall(0x5D1A11,0x5389D0,uintptr_t(&closeSave)) &&
            replaceCall(0x53C70B,0x5D17B0,uintptr_t(&loadGame));
    // Restricted to the redirected DealWithNewPedPacket in the tested US build.
    BYTE jump{};
    DWORD displacement{}, prologue{};
    if (ghost::readAt(0x45CEA0,0,jump) && jump == 0xE9 &&
        ghost::readAt(0x45CEA0,1,displacement) && 0x45CEA5u + displacement == 0x156ED70 &&
        ghost::readAt(restoreClothes,0,prologue) && prologue == 0x0824448B)
        replaceCall(0x156EE60, restoreClothes, uintptr_t(&replayClothes));
    // Player arrows: optional. Another mod owning these sites only loses them.
    replaceCall(0x58AA2D, drawBlips, uintptr_t(&radarBlips), 0xE9);
    replaceCall(0x575B44, drawBlips, uintptr_t(&radarBlips));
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
    moduleHandle=self;
    install(self);
    return TRUE;
}
