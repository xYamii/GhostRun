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
// F4 menu. F9 and F10 work with or without it.
ghost::MainMenu ui;
ghost::TitleMenu titleMenu;
bool titleActive{},titleHooks{};
ghost::MenuContext uiContext;
ghost::Hotspots hotspots;
ghost::Pointer pointer;
// Mouse movement GTA read while the menu was open, taken from the game.
float mouseX{}, mouseY{};
int mouseWheel{};
bool mouseHooked{};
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
    const ghost::MenuView view{&ui,&uiContext,&lanGame.menu,&lanGame.feed,&hotspots,&pointer};
    const bool shown=ui.open() || (lanGame.feed.results && lanGame.feed.shown);
    if ((!hud && !visible && !shown) || !ghost::readAt(0xC97C28,0,device) || !device)
        return;
    if (visible && target.riding)
        overlay.draw(device,replay,now,viewer,&target,false,models);
    overlay.draw(device,replay,now,viewer,visible ? &pose : nullptr,hud,models,lanGame.label(),0,lanGame.raceLabel(),&view,&lanGame.standings);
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
    // The open menu takes the arrow keys and Enter from the game.
    ghost::blockMovement(lanGame.blockingMovement() || ui.open(),*reinterpret_cast<volatile WORD*>(0xB73566),[] {
        ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(0xB7CB48),
            reinterpret_cast<void(__cdecl*)()>(0x53BEE0));
    });
    if (*reinterpret_cast<volatile BYTE*>(0xB7CB49))
        lanGame.pausedFrame(GetTickCount());
}

// CPad::UpdateMouse, called by CPad::UpdatePads at the start of each game
// update. While the menu is open the frame's mouse input moves the menu
// pointer instead: the camera, aiming and firing see a still mouse. The
// pause menu (FrontEndMenuManager active) is left alone.
constexpr uintptr_t updateMouse = 0x53F3C0;
void __fastcall menuMouse(void* pad, void*)
{
    reinterpret_cast<void(__thiscall*)(void*)>(updateMouse)(pad);
    if (!titleActive && (!ui.open() || *reinterpret_cast<volatile BYTE*>(0xBA67A4)))
        return;
    // CMouseControllerState: seven buttons, then Z (wheel), X and Y.
    auto* state = reinterpret_cast<BYTE*>(0xB73418);
    auto* axis = reinterpret_cast<float*>(0xB73420);
    // Undo GTA's own invert options to get the raw direction.
    mouseX += *reinterpret_cast<volatile BYTE*>(0xBA6744) ? -axis[1] : axis[1];
    mouseY += *reinterpret_cast<volatile BYTE*>(0xBA6745) ? -axis[2] : axis[2];
    if (titleActive) return;
    if (state[3]) ++mouseWheel;
    if (state[4]) --mouseWheel;
    memset(state, 0, 7);
    axis[0] = axis[1] = axis[2] = 0;
}

// The pointer follows the game's mouse movement, or the Windows cursor
// when that moves (a windowed game that leaves the cursor free).
void updatePointer(HWND window, bool opening)
{
    static POINT lastCursor{};
    static bool wasDown{};
    // Opening the menu does not count as a move, so a pointer resting on
    // a row does not steal the keyboard selection.
    if (opening)
    {
        GetCursorPos(&lastCursor);
        mouseX = mouseY = 0;
        wasDown = GetAsyncKeyState(VK_LBUTTON) < 0;
    }
    pointer.moved = pointer.click = false;
    pointer.wheel = mouseWheel;
    mouseWheel = 0;
    POINT cursor{};
    RECT client{};
    bool absolute = false;
    if (GetCursorPos(&cursor) && (cursor.x != lastCursor.x || cursor.y != lastCursor.y))
    {
        lastCursor = cursor;
        if (ScreenToClient(window, &cursor) && GetClientRect(window, &client) &&
            client.right > 0 && client.bottom > 0 && cursor.x >= 0 && cursor.y >= 0 &&
            cursor.x < client.right && cursor.y < client.bottom)
        {
            pointer.x = cursor.x * hotspots.width / client.right;
            pointer.y = cursor.y * hotspots.height / client.bottom;
            absolute = pointer.moved = true;
        }
    }
    if (!absolute && (mouseX != 0 || mouseY != 0))
    {
        pointer.x += int(mouseX);
        pointer.y += int(mouseY);
        pointer.moved = true;
    }
    mouseX = mouseY = 0;
    pointer.x = (std::max)(0, (std::min)(pointer.x, hotspots.width - 1));
    pointer.y = (std::max)(0, (std::min)(pointer.y, hotspots.height - 1));
    const bool down = GetAsyncKeyState(VK_LBUTTON) < 0;
    pointer.click = down && !wasDown;
    wasDown = down;
}

void __cdecl drawFrame()
{
    titleActive=false;
    reinterpret_cast<void(__cdecl*)()>(render2D)();
    static bool hud = true;
    static unsigned previous = 0;
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid != GetCurrentProcessId())
    {
        previous = ~0u;
        return;
    }
    auto down=[](int key) { return GetAsyncKeyState(key)<0; };
    using namespace ghost;
    const unsigned keys = (down(VK_F4) ? KeyMenu : 0) | (down(VK_UP) ? KeyUp : 0) |
        (down(VK_DOWN) ? KeyDown : 0) | (down(VK_LEFT) ? KeyLeft : 0) | (down(VK_RIGHT) ? KeyRight : 0) |
        (down(VK_RETURN) ? KeyEnter : 0) | (down(VK_BACK) ? KeyBack : 0) | (down(VK_DELETE) ? KeyDelete : 0) |
        (down(VK_INSERT) ? KeyInsert : 0) | (down(VK_F9) ? KeyReady : 0) | (down(VK_F10) ? KeyStart : 0);
    const unsigned pressed = keys & ~previous;
    const unsigned held = keys | (down(VK_SHIFT) ? KeyShift : 0);
    previous = keys;
    const DWORD now = GetTickCount();
    // Never sample the temporary replay player. An already playing ghost
    // can still draw from its own data, using the last live area and position.
    static ghost::Sample lastLive{};
    BYTE nativeMode{};
    if (!ghost::readAt(0xA43088,0,nativeMode))
        return;
    ghost::Sample s{};
    if (nativeMode != 0)
    {
        lanGame.menu.visible=false;
        ui.close();
        replay.nativePlayback(now);
        lanGame.frame(moduleHandle,now,0,lastLive,0,overlay,replay,false);
        drawPlayback(now,lastLive,false);
        return;
    }
    uintptr_t entity{};
    if (!ghost::sample(0xB7CD98, s, &entity))
        return;
    lastLive = s;
    uiContext=lanGame.context(replay,hud,overlay.detailsOn());
    static bool wasOpen{};
    if (ui.open())
        updatePointer(GetForegroundWindow(), !wasOpen);
    else
        mouseX = mouseY = 0, mouseWheel = 0;
    wasOpen = ui.open();
    const ghost::Pointer none{};
    const unsigned command=ui.update(pressed,held,now,uiContext,lanGame.menu,
        ui.open() ? pointer : none,ui.open() ? &hotspots : nullptr);
    if (command & CmdHud)
        hud = !hud;
    if (command & CmdDetails)
        overlay.toggleDetails();
    if (command & CmdRecord)
    {
        if (replay.mode == ghost::Replay::Recording)
            replay.mode = ghost::Replay::Idle;
        else
        {
            models.reset();
            recordFrame(now,entity,s,true);
        }
    }
    else if (command & CmdPlay)
    {
        if (replay.mode == ghost::Replay::Playing)
            replay.mode = ghost::Replay::Idle;
        else
            replay.play(now);
    }
    if (replay.due(now))
        recordFrame(now,entity,s,false);
    lanGame.frame(moduleHandle,now,command,s,entity,overlay,replay,hud);
    if (ui.page==MainMenu::Main)
    {
        uiContext=lanGame.context(replay,hud,overlay.detailsOn());
        ui.build(uiContext);
    }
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

// Only the title loop calls these sites. Leave the pause menu untouched.
using NativeMenu=void(__thiscall*)(void*);
void __fastcall titleProcess(void* manager,void*)
{
    using namespace ghost;
    static unsigned previous=~0u;
    static bool drain{};
    const bool active=titleHooks && static_cast<BYTE*>(manager)[0x5C] &&
        static_cast<BYTE*>(manager)[0x15D]==34;
    DWORD pid{};
    HWND window=GetForegroundWindow();
    GetWindowThreadProcessId(window,&pid);
    const bool focus=pid==GetCurrentProcessId();
    bool consume=false;
    TitleMenu::Action action=TitleMenu::None;
    if (active && focus)
    {
        hotspots.width=titleMenu.width;
        hotspots.height=titleMenu.height;
        updatePointer(window,!titleActive);
        auto down=[](int key){return GetAsyncKeyState(key)<0;};
        const unsigned keys=(down(VK_F4)?KeyMenu:0)|(down(VK_UP)?KeyUp:0)|
            (down(VK_DOWN)?KeyDown:0)|(down(VK_RETURN)?KeyEnter:0)|
            (down(VK_ESCAPE)||down(VK_BACK)?KeyBack:0)|(down(VK_CONTROL)&&down('V')?KeyInsert:0);
        const unsigned pressed=keys & ~previous;
        previous=keys;
        const bool open=titleMenu.page!=TitleMenu::Closed;
        action=titleMenu.input(pointer,pressed,(pressed&KeyInsert)!=0);
        consume=open || titleMenu.page!=TitleMenu::Closed || drain;
        drain=consume && (keys || down(VK_LBUTTON));
    }
    else
    {
        previous=~0u;
        consume=active && titleMenu.page!=TitleMenu::Closed;
        if (!active && titleMenu.page!=TitleMenu::Closed) titleMenu.show(TitleMenu::Closed);
    }
    titleActive=active && focus;
    if (titleHooks) lanGame.titleFrame(moduleHandle,GetTickCount(),titleMenu,action);
    if (!consume) reinterpret_cast<NativeMenu>(0x57B440)(manager);
}

void __fastcall titleDraw(void* manager,void*)
{
    reinterpret_cast<NativeMenu>(0x57C290)(manager);
    if (!titleActive || static_cast<BYTE*>(manager)[0x15D]!=34) return;
    IDirect3DDevice9* device{};
    D3DVIEWPORT9 port{};
    if (!ghost::readAt(0xC97C28,0,device) || !device || FAILED(device->GetViewport(&port))) return;
    titleMenu.width=int(port.Width);
    titleMenu.height=int(port.Height);
    ghost::MenuView view{};
    view.title=&titleMenu;
    view.pointer=&pointer;
    overlay.draw(device,replay,GetTickCount(),{},nullptr,false,models,nullptr,0,nullptr,&view);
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
    // Menu mouse: optional. Without it the menu works from the keyboard.
    mouseHooked=replaceCall(0x541DD7, updateMouse, uintptr_t(&menuMouse));
    titleHooks=replaceCall(0x53E82D,0x57C290,uintptr_t(&titleDraw)) &&
        replaceCall(0x53E7A5,0x57B440,uintptr_t(&titleProcess));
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
