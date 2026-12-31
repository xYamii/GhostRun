#include "Live.h"
#include "core/WindowsApi.h"
#include "Race.h"
#include "Telemetry.h"
#include "Overlay.h"
#include "ReplayClothes.h"
#include "PauseMenu.h"
#include "Version.h"
#include "FrontNative.h"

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
constexpr uintptr_t hudAfterFade = 0x58D490;
bool afterFadeHook{},fadeStepped{};
ghost::Replay replay;
ghost::lan::Live lanGame;
// The live shortcut menu also serves as a fallback on modified GTA menus.
ghost::MainMenu ui;
ghost::TitleMenu titleMenu;
ghost::PauseMenu pauseMenu;
bool titleHooks{},pauseHooks{},hud=true;
// A finished race list opening the pause menu's GhostRun page.
bool lobbyPending{},lobbyOpening{};
ghost::MenuContext uiContext;
ghost::Hotspots hotspots;
ghost::Pointer pointer;
ghost::GestureWheel wheel;
ghost::GesturePlayer gesturePlayer;
ghost::DisplayEditor displayEditor;
// Mouse movement GTA read while the menu was open, taken from the game.
float mouseX{}, mouseY{};
int mouseWheel{};
bool mouseHooked{};
HMODULE moduleHandle{};
ghost::Overlay overlay;
ghost::Models models;
// Show a display setting right away. The settings file is written on close.
void applyDisplay()
{
    overlay.remoteOpacity=pauseMenu.opacity;
    overlay.style=pauseMenu.style;
    lanGame.ghostColor=pauseMenu.look.argb();
    lanGame.ghostCharacter=pauseMenu.look.character();
    lanGame.showNsfw=pauseMenu.look.showNsfw();
}
// The menus change the same settings. Save each step there.
void applyLook()
{
    static ghost::GhostLook applied;
    static bool loaded{};
    if (loaded && applied==pauseMenu.look) return;
    applied=pauseMenu.look;
    lanGame.ghostColor=applied.argb();
    lanGame.ghostCharacter=applied.character();
    lanGame.showNsfw=applied.showNsfw();
    wchar_t path[MAX_PATH]{};
    if (loaded) pauseMenu.displaySaveFailed=!ghost::lan::RoomFiles::beside(moduleHandle,L"GhostRunSA.ini",path) ||
        !applied.save(path);
    loaded=true;
}
void closeEditor()
{
    displayEditor.open=false;
    wchar_t path[MAX_PATH]{};
    bool saved=ghost::lan::RoomFiles::beside(moduleHandle,L"GhostRunSA.ini",path);
    if (saved)
    {
        saved=pauseMenu.opacity.save(path) && pauseMenu.look.save(path);
        for (int i=0;i<ghost::HudStyle::Count;++i) saved=pauseMenu.style.save(i,path) && saved;
    }
    pauseMenu.displaySaveFailed=!saved;
    if (!saved) lanGame.say(GetTickCount(),"Cannot save GhostRunSA.ini.");
}
// A pause, load, replay or lost focus ends every in-game overlay control.
void closeInput()
{
    wheel.cancel();
    gesturePlayer.cancel();
    if (displayEditor.open) closeEditor();
}
constexpr uintptr_t restoreClothes = 0x45C7D0;

void __cdecl replayClothes(void* desc, const void* packet)
{
    ghost::restoreIfPresent(desc, packet,
        reinterpret_cast<ghost::RestoreClothes>(restoreClothes));
}

void recordFrame(DWORD now, uintptr_t entity, ghost::Sample s, bool first)
{
    ghost::Sample target{};
    models.capturePair(entity,s,target);
    if (first)
        replay.record(now,s,target);
    else
        replay.capture(now,s,target);
}

void drawPlayback(DWORD now, const ghost::Sample& viewer, bool showHud)
{
    ghost::Sample pose{}, target{};
    ghost::Sample shared{};
    IDirect3DDevice9* device{};
    if (lanGame.referencePose(now,viewer.area,shared) && ghost::readAt(0xC97C28,0,device) && device)
        overlay.draw(device,replay,now,viewer,&shared,false,models);
    const bool visible = replay.pose(now,viewer.area,pose,&target);
    const ghost::MenuView view{&ui,&uiContext,&lanGame.menu,&lanGame.feed,&hotspots,&pointer,
        afterFadeHook && lanGame.menu.selected.newGame() ? -1 : lanGame.countdown(now),lanGame.listProgress()};
    if (!ui.open()) lanGame.feed.autoHide(now,10000);
    const bool shown=view.countdown>=0 || ui.open() || wheel.open || (lanGame.feed.results && lanGame.feed.shown);
    if ((!showHud && !visible && !shown) || !ghost::readAt(0xC97C28,0,device) || !device)
        return;
    if (visible && (target.riding || target.mesh))
        overlay.draw(device,replay,now,viewer,&target,false,models,nullptr,0,nullptr,nullptr,nullptr,lanGame.ghostColor);
    overlay.draw(device,replay,now,viewer,visible ? &pose : nullptr,showHud,models,lanGame.label(),0,lanGame.raceLabel(),&view,&lanGame.standings,
        lanGame.ghostColor);
    if (displayEditor.open) overlay.drawEditor(device,displayEditor,pauseMenu.look);
    if (wheel.open) overlay.drawWheel(device,wheel);
}

// The timer and simulation get the same decision for this frame. Code pause
// is restored before rendering, so input polling, the HUD and LAN stay alive.
bool freezeFrame{},awaitingNativeLoad{};
ghost::saves::LoadCheck loadCheck;
using ReadFileFn=DWORD(__cdecl*)(void*,BYTE*,DWORD);
const auto gameRead=reinterpret_cast<ReadFileFn>(0x538950);

void __cdecl restartTimer()
{
    // Both New Game and Load Game pass here before GenericLoad.
    fadeStepped=freezeFrame=awaitingNativeLoad=false;
    closeInput();
    pauseMenu.show(ghost::PauseMenu::Closed);
    ui.close();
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
    const auto now=GetTickCount();
    if (lanGame.awaitingNewGame())
    {
        // CGame::Process can advance the intro even while the screen is black.
        // A sampleable player can predate frontend teardown. newGameFrame
        // checks the menu state too, without depending on a particular spawn.
        ghost::Sample player{};
        if (ghost::sample(0xB7CD98,player)) lanGame.newGameFrame(now);
    }
    freezeFrame=lanGame.frozen(now);
    ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(0xB7CB48),
        reinterpret_cast<void(__cdecl*)()>(0x561B10));
}
void __cdecl processGame()
{
    const auto& menuActive=*reinterpret_cast<volatile BYTE*>(0xBA67A4);
    const bool block=lanGame.blockingMovement() || ui.open() || wheel.open || displayEditor.open;
    ghost::blockMovement(block,*reinterpret_cast<volatile WORD*>(0xB73566),menuActive,
        *reinterpret_cast<volatile WORD*>(0xBA827C),[] {
            ghost::worldStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(0xB7CB48),
                *reinterpret_cast<volatile DWORD*>(0xC1C96C),
                reinterpret_cast<void(__cdecl*)()>(0x53BEE0));
        });
    // Also release the in-game overlays when the native menu owns the
    // pause screen and the optional GhostRun pause entry is unavailable.
    if (menuActive && !pauseHooks)
    {
        closeInput();
        if (ui.open()) { ui.close(); lanGame.menu.visible=false; }
    }
    // Do not wait for Render2dStuff. A frozen black camera would prevent
    // that callback, which in turn would prevent the countdown releasing it.
    fadeStepped=false;
    const bool paused=*reinterpret_cast<volatile BYTE*>(0xB7CB49)!=0;
    // Sample the mission's first WAIT even on a fully faded frame.
    if (!paused && !freezeFrame && !menuActive &&
        !*reinterpret_cast<volatile BYTE*>(0xA43088)) lanGame.prepareChiliad();
    if (!pauseHooks && paused) lanGame.pausedFrame(GetTickCount());
    if (!paused && !menuActive && lanGame.needsFadeStep())
    {
        ghost::Sample player{};
        uintptr_t entity{};
        BYTE mode{};
        if (ghost::readAt(0xA43088,0,mode) && !mode &&
            (ghost::sample(0xB7CD98,player,&entity) || !lanGame.newGameStarting()))
        {
            lanGame.fadeStep(moduleHandle,GetTickCount(),player,entity,overlay,replay);
            fadeStepped=true;
        }
    }
}

// SetTimer with a null window runs on the installing game thread. The
// pinned plugin stays loaded for the lifetime of the message loop.
UINT_PTR networkTimer{};
void CALLBACK backgroundNetwork(HWND,UINT,UINT_PTR,DWORD)
{
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    if (pid!=GetCurrentProcessId()) lanGame.backgroundFrame(GetTickCount());
}
// Read the development flags before the first setup menu opens.
void readFlags()
{
    if (!networkTimer) networkTimer=SetTimer(nullptr,0,100,backgroundNetwork);
    static bool done{};
    if (!done)
    {
        done=true;
        ghost::lan::Live::developmentFlags(moduleHandle);
        wchar_t path[MAX_PATH]{};
        if (ghost::lan::RoomFiles::beside(moduleHandle,L"GhostRunSA.ini",path))
        {
            pauseMenu.opacity.load(path);
            pauseMenu.style.load(path);
            pauseMenu.look.load(path);
        }
        applyDisplay();
        applyLook();
        titleMenu.look=pauseMenu.form.look=&pauseMenu.look;
    }
}

// Race list automatic launch (RaceLaunch.h), after CPad::UpdatePads in
// CGame::Process and before the scripts read the pad this frame.
auto& courseLauncher=lanGame.courseLauncher;
constexpr uintptr_t updatePads=0x541DD0, loadScene=0x40EB70, pedTeleport=0x5E4110;

void logLaunch(const ghost::tournament::CourseLauncher::Input& in,const char* failed)
{
    // Development only: one line per stage change, beside the plugin.
    wchar_t path[MAX_PATH]{};
    const DWORD length=GetModuleFileNameW(moduleHandle,path,MAX_PATH);
    wchar_t* slash=wcsrchr(path,L'\\');
    if (!length || length>=MAX_PATH || !slash) return;
    wcscpy_s(slash+1,MAX_PATH-(slash+1-path),L"GhostRunSA-races.log");
    FILE* file{};
    if (_wfopen_s(&file,path,L"a") || !file) return;
    fprintf(file,"%lu course=%d stage=%s world=%d foot=%d area=%u gate=%d busy=%d cprace=%d L49=%d G2209=%d G352=%d%s%s\n",
        in.now,in.course,courseLauncher.name(courseLauncher.current()),in.world,in.onFoot,unsigned(in.area),
        in.gate,in.busy,in.cprace,in.state,in.group,in.selected,failed ? " failed: " : "",failed ? failed : "");
    fclose(file);
}

bool placePlayer(const ghost::tournament::Marker& where)
{
    // CStreaming::LoadScene and CPed::Teleport (CPlayerPed vtable slot 14),
    // both checked against the US 1.0 executable before calling.
    struct Vector { float x,y,z; };
    BYTE scene[8]{};
    static constexpr BYTE expected[8]{0x83,0xEC,0x1C,0x55,0x8B,0x6C,0x24,0x24};
    uintptr_t ped{},table{},teleport{};
    BYTE flags{};
    if (!ghost::readAt(loadScene,0,scene) || memcmp(scene,expected,sizeof(scene)) ||
        !ghost::readAt(0xB7CD98,0,ped) || !ped || !ghost::readAt(ped,0,table) ||
        !ghost::readAt(table,4*14,teleport) || teleport!=pedTeleport ||
        !ghost::readAt(ped,0x46D,flags) || (flags&1)) return false;
    const Vector point{where.x,where.y,where.z};
    reinterpret_cast<void(__cdecl*)(const Vector*)>(loadScene)(&point);
    reinterpret_cast<void(__thiscall*)(void*,Vector,bool)>(pedTeleport)(reinterpret_cast<void*>(ped),point,true);
    return true;
}

void practiceFrame(DWORD now)
{
    const auto start=lanGame.pendingPlacement();
    if (!start.available()) return;
    BYTE menu{},paused{},replayMode{};
    int busy{};
    float fade{};
    ghost::Sample player{};
    if (!ghost::readAt(0xBA67A4,0,menu) || menu || !ghost::readAt(0xB7CB49,0,paused) || paused ||
        !ghost::readAt(0xA43088,0,replayMode) || replayMode || !ghost::readAt(0xB6FC24,0,fade) || fade!=0 ||
        !ghost::readAt(0xA49960,4*409,busy) || busy || !ghost::sample(0xB7CD98,player) ||
        player.area || player.riding || player.health<=0) return;
    if (start.resetCamera)
    {
        // On the first playable frame after a verified BMX/NRG load discard
        // the cursor delta from the frontend and restore the follow camera.
        if (freezeFrame) return;
        auto* axis=reinterpret_cast<volatile float*>(0xB73420);
        axis[1]=0;
        axis[2]=0;
        constexpr uintptr_t restore=0x50BAB0;
        DWORD prologue{};
        if (ghost::readAt(restore,0,prologue) && prologue==0x56DB3353)
            reinterpret_cast<void(__thiscall*)(void*)>(restore)(reinterpret_cast<void*>(0xB6F028));
        lanGame.placementDone(now,true);
        return;
    }
    lanGame.placementDone(now,applyPracticeStart(start,placePlayer));
}

void raceLaunchFrame()
{
    using Launcher=ghost::tournament::CourseLauncher;
    const DWORD now=GetTickCount();
    practiceFrame(now);
    Launcher::Input in{ghost::tournament::autoLaunch ? lanGame.courseToLaunch() : -1,now};
    if (in.course<0 && !courseLauncher.active())
    {
        lanGame.preparing=nullptr;
        return;
    }
    if (in.course>=0)
    {
        BYTE menu{},paused{},replayMode{};
        float fade{};
        ghost::Sample player{};
        if (!ghost::readAt(0xA43088,0,replayMode) || replayMode) return;
        in.world=ghost::readAt(0xBA67A4,0,menu) && !menu && ghost::readAt(0xB7CB49,0,paused) && !paused &&
            ghost::readAt(0xB6FC24,0,fade) && fade==0.f && ghost::sample(0xB7CD98,player) && player.health>0;
        in.onFoot=in.world && !player.riding;
        in.area=player.area;
        ghost::Observation thread{};
        in.cprace=ghost::observe(ghost::activities[ghost::Tournament],thread) && thread.active;
        ghost::readAt(0xA49960,4*1398,in.gate);
        ghost::readAt(0xA49960,4*409,in.busy);
        ghost::readAt(0xA49960,4*ghost::native::tournamentGroup,in.group);
        ghost::readAt(0xA49960,4*ghost::native::tournamentCourse,in.selected);
        if (in.cprace) ghost::readAt(0xA48960,4*ghost::native::raceState,in.state);
    }
    auto act=courseLauncher.step(in);
    if (act.place && !placePlayer(act.where))
        act.failed="Cannot place the player";
    if (act.select>=0)
        *reinterpret_cast<volatile int*>(0xA49960+4*ghost::native::tournamentCourse)=act.select;
    // CPad 0 NewState: sticks at +0, d-pad +0x10-0x17, ButtonCross +0x20.
    auto* pad=reinterpret_cast<volatile short*>(0xB73458);
    if (act.neutral)
        for (int i : {0,1,8,9,10,11}) pad[i]=0;
    if (act.press) pad[0x20/2]=255;
    if (courseLauncher.stageChanged() || act.failed) logLaunch(in,act.failed);
    lanGame.preparing=courseLauncher.status();
    if (act.failed) lanGame.courseFailed(now,act.failed);
    else if (courseLauncher.started(in)) lanGame.retryAccepted();
}
void __cdecl padsFrame()
{
    reinterpret_cast<void(__cdecl*)()>(updatePads)();
    raceLaunchFrame();
}

// CPad::UpdateMouse, called by CPad::UpdatePads at the start of each game
// update. While the menu is open the frame's mouse input moves the menu
// pointer instead: the camera, aiming and firing see a still mouse. The
// pause menu (FrontEndMenuManager active) is left alone.
constexpr uintptr_t updateMouse = 0x53F3C0;
void __fastcall menuMouse(void* pad, void*)
{
    reinterpret_cast<void(__thiscall*)(void*)>(updateMouse)(pad);
    if (freezeFrame && lanGame.menu.selected.ringChallenge() && !ui.open() &&
        !*reinterpret_cast<volatile BYTE*>(0xBA67A4))
    {
        auto* axis=reinterpret_cast<volatile float*>(0xB73420);
        axis[1]=0;
        axis[2]=0;
    }
    if ((!ui.open() && !wheel.open) || *reinterpret_cast<volatile BYTE*>(0xBA67A4))
        return;
    // CMouseControllerState: seven buttons, then Z (wheel), X and Y.
    auto* state = reinterpret_cast<BYTE*>(0xB73418);
    auto* axis = reinterpret_cast<float*>(0xB73420);
    // Undo GTA's own invert options to get the raw direction.
    mouseX += *reinterpret_cast<volatile BYTE*>(0xBA6744) ? -axis[1] : axis[1];
    mouseY += *reinterpret_cast<volatile BYTE*>(0xBA6745) ? -axis[2] : axis[2];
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

void drawNewGameStart()
{
    const auto& plan=lanGame.menu.selected;
    if (!plan.newGame() || *reinterpret_cast<volatile BYTE*>(0xBA67A4)) return;
    const int step=lanGame.countdown(GetTickCount());
    if (step<0 && !lanGame.newGameStarting()) return;
    IDirect3DDevice9* device{};
    if (ghost::readAt(0xC97C28,0,device) && device)
        overlay.drawNewGame(device,plan,step);
}

// Both the normal and fully faded branches of GTA's Idle call this HUD
// pass after DoFade. Only draw here, never process the lobby a second time.
void __cdecl drawAfterFade()
{
    reinterpret_cast<void(__cdecl*)()>(hudAfterFade)();
    drawNewGameStart();
}

// Window wrappers can report GTA's virtual resolution to GetClientRect.
// Compare the actual client area with the grid used for the D3D overlay.
void updateDisplaySize(DWORD now,HWND window)
{
    static DWORD checked{};
    if (checked && now-checked<500) return;
    checked=now;
    WINDOWINFO info{};
    info.cbSize=sizeof(info);
    IDirect3DDevice9* device{};
    D3DVIEWPORT9 port{};
    if (!GetWindowInfo(window,&info) || IsIconic(window) ||
        !ghost::readAt(0xC97C28,0,device) || !device || FAILED(device->GetViewport(&port))) return;
    const int w=info.rcClient.right-info.rcClient.left,h=info.rcClient.bottom-info.rcClient.top;
    const auto shape=ghost::ui::pixelShape(port.Width,port.Height,w,h);
    overlay.setPixelShape(shape);

    // Keep only the latest dimensions for diagnosing windowed display issues.
    static DWORD lastW{},lastH{};
    static int lastClientW{},lastClientH{};
    if (lastW==port.Width && lastH==port.Height && lastClientW==w && lastClientH==h) return;
    lastW=port.Width; lastH=port.Height; lastClientW=w; lastClientH=h;
    wchar_t path[MAX_PATH]{};
    FILE* file{};
    if (!GetModuleHandleW(L"dxwnd.dll") ||
        !ghost::lan::RoomFiles::beside(moduleHandle,L"GhostRunSA-display.log",path) ||
        _wfopen_s(&file,path,L"w") || !file) return;
    fprintf(file,"viewport=%lux%lu client=%dx%d HUD scale=%.3fx%.3f\n",port.Width,port.Height,w,h,shape.x,shape.y);
    fclose(file);
}

void __cdecl drawFrame()
{
    reinterpret_cast<void(__cdecl*)()>(render2D)();
    readFlags();
    if (fadeStepped)
    {
        closeInput();
        if (!afterFadeHook) drawNewGameStart();
        return;
    }
    static unsigned previous = 0;
    DWORD pid{};
    const auto window=GetForegroundWindow();
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId())
    {
        previous = ~0u;
        closeInput();
        lanGame.backgroundFrame(GetTickCount());
        return;
    }
    auto down=[](int key) { return GetAsyncKeyState(key)<0; };
    using namespace ghost;
    const unsigned keys = (down(VK_F6) ? KeyMenu : 0) | (down(VK_UP) ? KeyUp : 0) |
        (down(VK_DOWN) ? KeyDown : 0) | (down(VK_LEFT) ? KeyLeft : 0) | (down(VK_RIGHT) ? KeyRight : 0) |
        (down(VK_RETURN) ? KeyEnter : 0) | (down(VK_BACK) ? KeyBack : 0) | (down(VK_DELETE) ? KeyDelete : 0) |
        (down(VK_INSERT) ? KeyInsert : 0) | (down(VK_F9) ? KeyReady : 0) | (down(VK_F10) ? KeyStart : 0);
    const unsigned pressed = keys & ~previous;
    const unsigned held = keys | (down(VK_SHIFT) ? KeyShift : 0);
    previous = keys;
    const DWORD now = GetTickCount();
    updateDisplaySize(now,window);
    // Never sample the temporary replay player. An already playing ghost
    // can still draw from its own data, using the last live area and position.
    static ghost::Sample lastLive{};
    BYTE nativeMode{};
    if (!ghost::readAt(0xA43088,0,nativeMode))
        return;
    ghost::Sample s{};
    if (nativeMode != 0)
    {
        closeInput();
        lanGame.menu.visible=false;
        ui.close();
        replay.nativePlayback(now);
        lanGame.frame(moduleHandle,now,0,lastLive,0,overlay,replay,false);
        if (lanGame.loadRequested()) lanGame.loadFailed(now);
        drawPlayback(now,lastLive,false);
        return;
    }
    uintptr_t entity{};
    if (!ghost::sample(0xB7CD98, s, &entity))
    {
        closeInput();
        return;
    }
    // The first player can also be created inside CGame::Process.
    lanGame.newGameFrame(now);
    lastLive = s;
    uiContext=lanGame.context(replay,hud,overlay.detailsOn());
    // A finished race list returns everyone to the lobby: the pause menu's
    // GhostRun page, or the F6 menu without the pause hooks.
    if (lanGame.takeLobbyRequest())
    {
        if (pauseHooks) lobbyPending=true;
        else if (!ui.open() && !*reinterpret_cast<volatile BYTE*>(0xBA67A4)) ui.page=ghost::MainMenu::Main;
    }
    const bool f7=down(VK_F7);
    const bool canGesture=(f7 || wheel.open || gesturePlayer.waiting()) && !ui.open() && !displayEditor.open && !lobbyPending && !lobbyOpening &&
        !(keys&(KeyMenu|KeyBack|KeyReady|KeyStart)) && !*reinterpret_cast<volatile BYTE*>(0xBA67A4) &&
        !freezeFrame && !lanGame.blockingMovement() && !lanGame.loadRequested() && !uiContext.preparing &&
        (!uiContext.racing || (uiContext.running && lanGame.feed.banner)) && freeToGesture(s);
    const int direction=(pressed&KeyRight) ? 1 : (pressed&KeyLeft) ? -1 : 0;
    const int pageStep=(pressed&KeyDown) ? 1 : (pressed&KeyUp) ? -1 : -mouseWheel;
    wheel.hideNsfw=!pauseMenu.look.showNsfw();
    const bool stopLoop=f7 && !wheel.held;
    const int gesture=wheel.update((f7 || wheel.open) && canGesture,f7,direction,mouseX,mouseY,pageStep);
    if (gesture>=0) gesturePlayer.select(gesture,entity,now);
    if (gesturePlayer.update(entity,canGesture,now)==GesturePlayer::Failed)
        lanGame.say(now,"This animation is not available.");
    if (gesturePlayer.active>=0)
        gesturePlayer.track(entity,(!uiContext.racing || (uiContext.running && lanGame.feed.banner)) &&
            freeToGesture(s),stopLoop,wheel.hideNsfw);
    lanGame.nsfwGesture=gesturePlayer.nsfw();
    // The editor takes the menu keys. F9 and F10 keep working.
    const unsigned menuKeys=displayEditor.open ? pressed&(KeyReady|KeyStart) : pressed;
    if (displayEditor.open)
    {
        if (!displayEditor.update(ui.repeat(pressed,held,now),pauseMenu.style,pauseMenu.opacity,pauseMenu.look)) closeEditor();
        applyDisplay();
    }
    static bool wasOpen{};
    if (ui.open())
        updatePointer(GetForegroundWindow(), !wasOpen);
    else
        mouseX = mouseY = 0, mouseWheel = 0;
    wasOpen = ui.open();
    const ghost::Pointer none{};
    const unsigned command=ui.update(menuKeys,held,now,uiContext,lanGame.menu,
        ui.open() ? pointer : none,ui.open() ? &hotspots : nullptr);
    if (command & CmdHud)
        hud = !hud;
    if (command & CmdDetails)
        overlay.toggleDetails();
    if (command & CmdAdjust)
        displayEditor.open=true;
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
    if (!pauseHooks && lanGame.loadRequested()) lanGame.loadFailed(now);
    if (ui.page==MainMenu::Main)
    {
        uiContext=lanGame.context(replay,hud,overlay.detailsOn());
        ui.build(uiContext);
    }
    IDirect3DDevice9* device{};
    if (displayEditor.previewsGhost() && readAt(0xC97C28,0,device) && device)
    {
        // The player's ghost beside them, as other runners will see it.
        static Models preview;
        Sample copy=s,other{};
        preview.beginLiveFrame();
        preview.capturePair(entity,copy,other);
        const auto offset=s.right*(s.riding ? 4.f : 2.f);
        auto drawCopy=[&](Sample& part) {
            lanGame.characterModels.dress(preview,part,lanGame.ghostCharacter);
            part.position=part.position+offset;
            overlay.draw(device,replay,now,s,&part,false,preview,nullptr,0,nullptr,nullptr,nullptr,
                lanGame.ghostColor ? lanGame.ghostColor : Overlay::runnerColor(1),
                displayEditor.row==DisplayEditor::Ghosts ? pauseMenu.opacity : GhostOpacity{});
        };
        if (other.riding || other.mesh) drawCopy(other);
        drawCopy(copy);
    }
    drawPlayback(now,s,hud || displayEditor.open);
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
    ghost::radar::draw(lanGame.radarMarkers(),GetTickCount());
}

// Both GTA front ends use the same menu table and text lookup sites.
using NativeMenu=void(__thiscall*)(void*);
constexpr uintptr_t titleEntries=0x8CE008 + 34*226 + 10;
auto pauseRoot=reinterpret_cast<ghost::NativeScreen*>(0x8CE008 + ghost::pauseScreen*226);
bool nativeEntry{},nativePages{},customMenus{};
const char* buildText()
{
    static const ghost::BuildLabel build(moduleHandle,ghost::lan::protocol);
    return build.text;
}
void __fastcall drawStandard(BYTE* manager,void*,int mode)
{
    using namespace ghost;
    const bool paused=pauseMenu.open();
    const int width=*reinterpret_cast<int*>(0xC17044),height=*reinterpret_cast<int*>(0xC17048);
    if (!customMenus || manager[0x15D]!=1 || (!paused && titleMenu.page==TitleMenu::Closed) ||
        width<=0 || height<=0)
    {
        reinterpret_cast<void(__thiscall*)(void*,int)>(0x5794A0)(manager,mode);
        return;
    }
    front::NativeCanvas canvas(width,height);
    const front::Page page(paused ? pauseMenu.form : titleMenu,paused ? &pauseMenu : nullptr);
    front::draw(canvas,page,buildText());
}
auto startScreen=reinterpret_cast<ghost::NativeScreen*>(0x8CE008 + 226);
int activated=-1;
using SwitchScreen=void(__thiscall*)(void*,int);
const auto switchScreen=reinterpret_cast<SwitchScreen>(0x573680);

// The draw and mouse measurement paths both ask CText for the row label.
const char* __fastcall menuText(void* text,void*,const char* key)
{
    if (nativeEntry && key==reinterpret_cast<const ghost::NativeMenuEntry*>(titleEntries)[3].key)
        return "GhostRun";
    if (pauseHooks && key==pauseRoot->items[ghost::pauseSlot].key) return "GhostRun";
    if (pauseMenu.open())
    {
        if (key==startScreen->heading) return pauseMenu.heading();
        if (key==startScreen->items[0].key) return pauseMenu.hint;
        for (int i=0;i<pauseMenu.rows();++i)
            if (key==startScreen->items[i+1].key) return pauseMenu.label(i);
    }
    if (nativePages && titleMenu.page!=ghost::TitleMenu::Closed)
    {
        if (key==startScreen->heading) return titleMenu.heading();
        if (key==startScreen->items[0].key) return titleMenu.prompt();
        for (int i=0;i<titleMenu.rows();++i)
            if (key==startScreen->items[i+1].key) return titleMenu.label(i);
    }
    return reinterpret_cast<const char*(__thiscall*)(void*,const char*)>(0x6A0050)(text,key);
}

float __fastcall menuRowTop(BYTE* manager,void*,float y)
{
    // The stock mouse loop checks only Y. Move the top beyond the bottom
    // for the fourth row when the cursor is outside the right column.
    if (nativeEntry && manager[0x15D]==34 && y==ghost::ghostEntry.y &&
        !ghost::titleMouseColumn(*reinterpret_cast<int*>(manager+0xBC),*reinterpret_cast<int*>(0xC17044)))
        y=449.f;
    return reinterpret_cast<float(__thiscall*)(void*,float)>(0x573410)(manager,y);
}

void __fastcall menuSwitch(BYTE* manager,void*,int target)
{
    const int selected=*reinterpret_cast<int*>(manager+0x54);
    if (nativeEntry && manager[0x15D]==34 && target==34 && selected==3)
    {
        titleMenu.open();
        switchScreen(manager,1);
        *reinterpret_cast<int*>(manager+0x54)=1;
        return;
    }
    if (pauseHooks && manager[0x15D]==ghost::pauseScreen && target==ghost::pauseScreen && selected==ghost::pauseSlot)
    {
        pauseMenu.show(ghost::PauseMenu::Home);
        switchScreen(manager,1);
        *reinterpret_cast<int*>(manager+0x54)=1;
        return;
    }
    if ((pauseMenu.open() || titleMenu.page!=ghost::TitleMenu::Closed) && manager[0x15D]==1 && target==1)
    {
        // Defer changes until GTA finishes iterating over this page.
        activated=selected-1;
        return;
    }
    switchScreen(manager,target);
}

void installTitleEntry()
{
    ghost::NativeScreen start{};
    if (!ghost::readAt(uintptr_t(startScreen),0,start) || memcmp(start.heading,"FEH_LOA",8) ||
        !replaceCall(0x579688,0x6A0050,uintptr_t(&menuText)) ||
        !replaceCall(0x579824,0x6A0050,uintptr_t(&menuText)) ||
        !replaceCall(0x579D73,0x6A0050,uintptr_t(&menuText)) ||
        !replaceCall(0x57FE2F,0x6A0050,uintptr_t(&menuText)) ||
        !replaceCall(0x577244,0x573680,uintptr_t(&menuSwitch))) return;
    nativePages=true;
    // Leave the stock row renderer and its input intact if another
    // frontend mod owns this call.
    customMenus=replaceCall(0x57BA58,0x5794A0,uintptr_t(&drawStandard));
    auto entries=reinterpret_cast<ghost::NativeMenuEntry*>(titleEntries);
    ghost::NativeMenuEntry original[4]{};
    if (!ghost::readAt(titleEntries,0,original) || !ghost::freeTitleSlot(original)) return;
    if (!replaceCall(0x57FE6B,0x573410,uintptr_t(&menuRowTop))) return;
    entries[3]=ghost::ghostEntry;
    nativeEntry=true;
}

// Use the original loading screen. ProcessFileActions checks the selected
// zero-based slot and sets up the restart on its next two frontend ticks.
bool dispatchLoad(BYTE* manager,bool fromTitle=false)
{
    using namespace ghost;
    if (!manager[0x5C] || !lanGame.takeLoadRequest(fromTitle)) return false;
    if (lanGame.menu.selected.newGame())
    {
        // US 1.0 "New Game / Yes" action at 0x577332. Never select a
        // save slot or dispatch a pending native file load as a fresh run.
        constexpr BYTE signature[]={0x56,0x8B,0xF1,0x57,0x33,0xC0,0xB9,0x0E};
        BYTE code[sizeof(signature)]{};
        if (!manager[0x60] && readAt(0x573330,0,code) && !memcmp(code,signature,sizeof(code)))
        {
            *reinterpret_cast<BYTE*>(0xB72910)=0; // CGame::bMissionPackGame
            reinterpret_cast<void(__thiscall*)(BYTE*)>(0x573330)(manager);
            manager[0x32]=1;
            awaitingNativeLoad=false;
            pauseMenu.show(PauseMenu::Closed);
            titleMenu.show(TitleMenu::Closed);
            ui.close();
            return true;
        }
        lanGame.loadFailed(GetTickCount());
        return false;
    }
    NativeScreen load{},confirm{},loading{};
    auto page=[](BYTE id,NativeScreen& out) {
        return readAt(0x8CE008+id*sizeof(NativeScreen),0,out);
    };
    wchar_t slot[MAX_PATH]{};
    if (lanGame.expectsLoad() && page(loadScreen,load) && page(confirmLoadScreen,confirm) &&
        page(loadingScreen,loading) && canAutoLoad(*startScreen,load,confirm,loading) &&
        saves::slotPath(slot) && saves::matchesSlot(slot,lanGame.menu.selected))
    {
        manager[0x15F]=practiceEntry-1;
        switchScreen(manager,loadingScreen);
        if (manager[0x15D]==loadingScreen)
        {
            awaitingNativeLoad=true;
            pauseMenu.show(PauseMenu::Closed);
            titleMenu.show(TitleMenu::Closed);
            ui.close();
            return true;
        }
    }
    lanGame.loadFailed(GetTickCount());
    return false;
}

void checkNativeLoad(BYTE* manager)
{
    if (awaitingNativeLoad && manager[0x5C] && manager[0x15D]!=ghost::loadingScreen && !manager[0x60])
    {
        awaitingNativeLoad=false;
        lanGame.loadFailed(GetTickCount());
    }
}

// Only capture keys while a lobby field is explicitly being edited. GTA
// would otherwise treat spaces and movement keys as native menu actions.
template<class Field>
bool editField(Field& browser,bool* cancelled=nullptr)
{
    static BYTE previous[256]{};
    static bool typing{},release{};
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    if (!browser.editing() && !release) { typing=false; return false; }
    if (pid!=GetCurrentProcessId()) { typing=false; return true; }
    BYTE keys[256]{};
    for (int i=VK_BACK;i<256;++i) keys[i]=GetAsyncKeyState(i)<0 ? 0x80 : 0;
    keys[VK_CAPITAL]|=GetKeyState(VK_CAPITAL)&1;
    if (release)
    {
        if (!keys[VK_ESCAPE] && !keys[VK_RETURN] && !keys[VK_DOWN]) release=false;
        return true;
    }
    if (typing)
    {
        for (int i=VK_BACK;i<256;++i)
        {
            if (!(keys[i]&0x80) || (previous[i]&0x80)) continue;
            if (i==VK_RETURN || i==VK_ESCAPE || (cancelled && i==VK_DOWN))
            {
                if (cancelled) *cancelled=i==VK_ESCAPE;
                browser.finishEdit(i!=VK_ESCAPE);
                typing=false;
                release=true;
                return true;
            }
            if (i==VK_BACK) browser.type('\b');
            else if (keys[VK_CONTROL] && i=='V')
            {
                std::string clip;
                if (ghost::lan::invite::readClipboard(clip))
                {
                    for (char c:clip) if (c>=' ' && c<='~') browser.type(c);
                    SecureZeroMemory(clip.data(),clip.size());
                }
            }
            else if (!keys[VK_CONTROL] && !keys[VK_MENU] && i>=VK_SPACE)
            {
                WCHAR text[4]{};
                if (ToUnicode(i,MapVirtualKeyW(i,MAPVK_VK_TO_VSC),keys,text,4,0)==1 &&
                    text[0]>=32 && text[0]<127) browser.type(char(text[0]));
            }
        }
    }
    memcpy(previous,keys,sizeof(keys));
    typing=true;
    return true;
}

bool editSearch(ghost::TitleMenu& menu,int& row)
{
    if (menu.page!=ghost::TitleMenu::Picker) return false;
    bool cancelled=false;
    const bool typing=menu.picker.typing;
    if (!editField(menu.picker,&cancelled)) return false;
    if (typing && !menu.picker.typing)
    {
        if (cancelled) menu.back();
        else menu.row=menu.picker.count ? 1 : 0;
        row=menu.row;
    }
    return true;
}

// While a GhostRun page is visible we own its input, just as when typing
// a field. In particular GTA must never evaluate its old Y-only hit boxes.
struct FrontInput
{
    ghost::front::Navigation nav;
    ghost::front::MenuExit exit;
    static unsigned actionKeys()
    {
        using N=ghost::front::Navigation;
        const auto buttons=reinterpret_cast<const BYTE*>(0xB73418);
        const auto down=[](int key) { return GetAsyncKeyState(key)<0; };
        return (down(VK_RETURN) || down(VK_SPACE) ? N::Accept : 0)|(down(VK_ESCAPE) ? N::Cancel : 0)|
            (down(VK_LBUTTON) || buttons[0] ? N::Click : 0)|(down(VK_RBUTTON) || buttons[2] ? N::Secondary : 0);
    }
    bool returningToRoot(bool root)
    {
        if (!root) exit={};
        return exit.held && exit.consume(actionKeys());
    }
    ghost::front::CursorMotion cursor;
    ghost::front::Event read(BYTE* manager,const ghost::front::Page& page)
    {
        using N=ghost::front::Navigation;
        const HWND window=GetForegroundWindow();
        DWORD pid{};
        GetWindowThreadProcessId(window,&pid);
        const int width=*reinterpret_cast<int*>(0xC17044),height=*reinterpret_cast<int*>(0xC17048);
        if (pid!=GetCurrentProcessId() || width<=0 || height<=0 || manager[0x1AEA] || manager[0x1AEB])
        {
            cursor={};
            manager[0xB8]=0;
            return {page.selected};
        }
        auto& x=*reinterpret_cast<int*>(manager+0xBC);
        auto& y=*reinterpret_cast<int*>(manager+0xC0);
        const auto buttons=reinterpret_cast<const BYTE*>(0xB73418);
        const auto axis=reinterpret_cast<const float*>(0xB73420);
        const auto down=[](int key) { return GetAsyncKeyState(key)<0; };
        unsigned keys=(down(VK_UP) ? N::Up : 0)|(down(VK_DOWN) ? N::Down : 0)|
            (down(VK_LEFT) ? N::Left : 0)|(down(VK_RIGHT) ? N::Right : 0)|
            actionKeys()|(down(VK_F10) ? N::Start : 0)|(down(VK_CONTROL) && down('V') ? N::Paste : 0)|
            (down(VK_PRIOR) ? N::Prior : 0)|(down(VK_NEXT) ? N::Next : 0);
        POINT pos{};
        RECT client{};
        const int oldX=x,oldY=y;
        if (!GetCursorPos(&pos) || !ScreenToClient(window,&pos) || !GetClientRect(window,&client))
            client={};
        const bool first=!cursor.sampled;
        if (first) nav={};
        cursor.update(x,y,width,height,int(axis[1]),int(axis[2]),pos.x,pos.y,client.right,client.bottom);
        const bool moved=!first && (x!=oldX || y!=oldY);
        const int scroll=first ? 0 : int(buttons[4]!=0)-int(buttons[3]!=0);
        if (moved || scroll || (keys&(N::Click|N::Secondary))) manager[0xB8]=1;
        else if (keys&(N::Up|N::Down|N::Left|N::Right)) manager[0xB8]=0;
        const ghost::front::Viewport v(width,height);
        return nav.input(page,keys,GetTickCount(),(x-v.offset)/v.sx,y/v.sy,moved,scroll);
    }
} frontInput;

ghost::front::Event menuEvent(BYTE* manager,ghost::TitleMenu& t,ghost::PauseMenu* pause=nullptr)
{
    const ghost::front::Page page(t,pause);
    auto e=frontInput.read(manager,page);
    auto& row=pause ? pause->row : t.row;
    if (page.editor>=0 && (e.commit || e.back))
    {
        if (page.profile)
        {
            t.profile.finishEdit(!e.back);
            if (t.profile.editing()) return {row}; // Invalid entry. Keep the error visible.
        }
        if (page.directory) t.browser.finishEdit(!e.back);
        if (page.missions) t.picker.finishEdit(!e.back);
        if (e.back) return {row};
    }
    else if ((page.profile && editField(t.profile)) || (page.directory && editField(t.browser)) ||
        (page.missions && editSearch(t,row)))
        return {row};
    row=e.row;
    if (page.directory)
    {
        auto& b=t.browser;
        b.row=row;
        if (e.direction && page.paged && row==page.back-1) e.turn=e.direction;
        else if (e.direction && page.rows[row].arrows) e.activate=true;
        e.direction=0;
        if (e.turn)
        {
            b.turn(e.turn);
            row=b.row;
            e.turn=0;
        }
    }
    if (page.missions && e.turn)
    {
        t.picker.turn(e.turn);
        row=t.row=1;
    }
    return e;
}

void __fastcall titleProcess(BYTE* manager,void*)
{
    readFlags();
    using namespace ghost;
    auto& screen=manager[0x15D];
    auto& selected=*reinterpret_cast<int*>(manager+0x54);
    static unsigned previous=~0u;
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const bool focus=pid==GetCurrentProcessId() && manager[0x5C];
    const unsigned keys=focus ? (GetAsyncKeyState(VK_F4)<0 ? KeyMenu : 0) |
        (GetAsyncKeyState(VK_F10)<0 ? KeyStart : 0) |
        (GetAsyncKeyState(VK_LEFT)<0 ? KeyLeft : 0) | (GetAsyncKeyState(VK_RIGHT)<0 ? KeyRight : 0) |
        (GetAsyncKeyState(VK_CONTROL)<0 && GetAsyncKeyState('V')<0 ? KeyInsert : 0) : ~0u;
    const unsigned pressed=focus ? keys & ~previous : 0;
    previous=keys;
    if (screen!=1 && titleMenu.page!=TitleMenu::Closed) titleMenu.show(TitleMenu::Closed);
    const auto before=titleMenu.page;
    const bool custom=customMenus && before!=TitleMenu::Closed;
    if (!custom) frontInput.cursor={};
    if (!custom && before==TitleMenu::Directory && editField(titleMenu.browser)) return;
    if (!custom && editSearch(titleMenu,titleMenu.row))
    {
        lanGame.titleFrame(moduleHandle,GetTickCount(),titleMenu,TitleMenu::None);
        selected=titleMenu.row+1;
        return;
    }
    activated=-1;
    const bool editingProfile=!custom && before==TitleMenu::Profile && editField(titleMenu.profile);
    if (!custom && !editingProfile && !frontInput.returningToRoot(screen==34 && manager[0x5C]))
    {
        ScopedTitleScreen layout(before!=TitleMenu::Closed ? startScreen : nullptr,titleMenu);
        reinterpret_cast<NativeMenu>(0x57B440)(manager);
    }
    auto action=TitleMenu::None;
    if (custom)
    {
        const auto e=menuEvent(manager,titleMenu);
        if (e.back) action=titleMenu.activate(titleMenu.rows()-1);
        else if (e.activate) action=titleMenu.activate(e.row);
        else if (e.direction && (before>=TitleMenu::Setup || before==TitleMenu::Profile))
            titleMenu.adjust(e.row,e.direction,GetAsyncKeyState(VK_SHIFT)<0,GetAsyncKeyState(VK_CONTROL)<0);
        else if (e.start && before==TitleMenu::Room && titleMenu.host)
            action=titleMenu.solo() ? TitleMenu::Solo : titleMenu.canStart ? TitleMenu::Start : TitleMenu::None;
        else if (e.paste && before==TitleMenu::Join && !titleMenu.waiting) action=TitleMenu::Paste;
    }
    else if (!editingProfile && before!=TitleMenu::Closed)
    {
        if (screen==34 && titleMenu.waiting) action=TitleMenu::Leave;
        else if (screen==34) titleMenu.back(); // Native Back row or Escape.
        else if (screen!=1) titleMenu.show(TitleMenu::Closed);
        else
        {
            titleMenu.row=selected-1;
            if (before==TitleMenu::Directory) titleMenu.browser.row=titleMenu.row;
            if ((pressed&(KeyLeft|KeyRight)) && (before>=TitleMenu::Setup || before==TitleMenu::Profile))
                titleMenu.adjust(titleMenu.row,(pressed&KeyRight) ? 1 : -1,
                    GetAsyncKeyState(VK_SHIFT)<0,GetAsyncKeyState(VK_CONTROL)<0);
            else if (activated>=0) action=titleMenu.activate(activated);
            else if (before==TitleMenu::Room && titleMenu.solo() && (pressed&KeyStart))
                action=TitleMenu::Solo;
            else if (before==TitleMenu::Room && titleMenu.host && titleMenu.canStart && (pressed&KeyStart))
                action=TitleMenu::Start;
            else if (!titleMenu.waiting && before==TitleMenu::Join && (pressed&KeyInsert)) action=TitleMenu::Paste;
        }
    }
    else if (nativePages && screen==34 && (pressed&KeyMenu)) titleMenu.open();
    applyLook();
    lanGame.titleFrame(moduleHandle,GetTickCount(),titleMenu,action);
    checkNativeLoad(manager);
    if (lanGame.loadRequested())
    {
        if (dispatchLoad(manager,true)) return;
        titleMenu.show(TitleMenu::Room);
        strcpy_s(titleMenu.status,lanGame.menu.selected.newGame() ? "Could not start New Game." :
            "Could not verify slot 8. Prepare the segment again.");
    }
    if (action==TitleMenu::Solo && titleMenu.page==TitleMenu::Closed) selected=1;
    else if (titleMenu.page!=TitleMenu::Closed)
    {
        // All GhostRun pages share GTA's screen 1. Re-entering it resets
        // native selection and transition state for no visible page change.
        if (screen!=1) switchScreen(manager,1);
        if (titleMenu.row<0 || titleMenu.row>=titleMenu.rows()) titleMenu.row=0;
        selected=titleMenu.row+1; // Item zero is the non-selectable prompt.
    }
    else if (before!=TitleMenu::Closed)
    {
        if (custom && screen==1)
        {
            frontInput.exit.begin(frontInput.nav.previous);
            switchScreen(manager,34);
        }
        if (screen==34 && nativeEntry) selected=3;
    }
}

void drawMenuVersion()
{
    IDirect3DDevice9* device{};
    if (!ghost::readAt(0xC97C28,0,device) || !device) return;
    overlay.drawVersion(device,buildText());
}

void __fastcall titleDraw(BYTE* manager,void*)
{
    readFlags();
    const bool open=manager[0x15D]==1 && titleMenu.page!=ghost::TitleMenu::Closed;
    ghost::ScopedTitleScreen layout(open ? startScreen : nullptr,titleMenu);
    reinterpret_cast<NativeMenu>(0x57C290)(manager);
    if (manager[0x5C] && ((open && !customMenus) || manager[0x15D]==34)) drawMenuVersion();
}

void __fastcall pauseProcess(BYTE* manager,void*)
{
    if (manager[0x5C]) closeInput();
    // Open the frontend for a finished race list like the load request
    // below, then move from GTA's pause screen to the GhostRun page.
    if (lobbyPending && !manager[0x5C] && !manager[0x32])
    {
        manager[0x33]=1;
        lobbyPending=false;
        lobbyOpening=true;
    }
    else if (lobbyOpening && manager[0x5C])
    {
        lobbyOpening=false;
        if (manager[0x15D]!=1)
        {
            ui.close();
            pauseMenu.show(ghost::PauseMenu::Home);
            switchScreen(manager,1);
            *reinterpret_cast<int*>(manager+0x54)=1;
        }
    }
    readFlags();
    using namespace ghost;
    auto& screen=manager[0x15D];
    auto& selected=*reinterpret_cast<int*>(manager+0x54);
    // A quick-menu command or a remote host can request a load while the
    // frontend is closed. Let GTA open it and perform normal pause setup.
    if (pauseHooks && lanGame.loadRequested() && !manager[0x5C] && !manager[0x32]) manager[0x33]=1;
    const bool before=pauseHooks && pauseMenu.open() && manager[0x5C] && screen==1;
    const bool custom=customMenus && before;
    if (!custom) frontInput.cursor={};
    if (before && !custom && ((pauseMenu.page==PauseMenu::Directory && editField(pauseMenu.form.browser)) ||
        (pauseMenu.page==PauseMenu::Setup && editSearch(pauseMenu.form,pauseMenu.row))))
    {
        // Keep the lobby alive while the text editor owns keyboard input.
        lanGame.frame(moduleHandle,GetTickCount(),0,{},0,overlay,replay,hud,lan::Live::Screen::GhostRun);
        if (lanGame.loadRequested() && dispatchLoad(manager)) return;
        selected=pauseMenu.row+1;
        pauseMenu.build(lanGame.context(replay,hud,overlay.detailsOn()),lanGame.menu,lanGame.feed,
            lanGame.label(),lanGame.raceLabel(),GetTickCount());
        return;
    }
    activated=-1;
    const bool editingProfile=before && !custom && pauseMenu.page==PauseMenu::Profile &&
        editField(pauseMenu.form.profile);
    if (!custom && !editingProfile && !frontInput.returningToRoot(screen==pauseScreen && manager[0x5C]))
    {
        ScopedTitleScreen layout(before ? startScreen : nullptr,pauseMenu.rows(),pauseScreen,pauseSlot,pauseMenu.page==PauseMenu::Home ? 380 : 490,pauseMenu.groupBreak());
        reinterpret_cast<NativeMenu>(0x57B440)(manager);
    }
    if (!pauseHooks) return;
    checkNativeLoad(manager);
    if (lanGame.loadRequested() && dispatchLoad(manager)) return;
    if (!manager[0x5C])
    {
        if (pauseMenu.open())
        {
            pauseMenu.show(PauseMenu::Closed);
            lanGame.menu.visible=false;
        }
        return;
    }
    if (ui.open()) { ui.close(); lanGame.menu.visible=false; }
    const DWORD now=GetTickCount();
    static unsigned previous=~0u;
    DWORD pid{};
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const auto down=[](int key) { return GetAsyncKeyState(key)<0; };
    const unsigned keys=pid==GetCurrentProcessId() ?
        (down(VK_LEFT) ? KeyLeft : 0) | (down(VK_RIGHT) ? KeyRight : 0) | (down(VK_F10) ? KeyStart : 0) : ~0u;
    const unsigned pressed=keys==~0u ? 0 : keys & ~previous;
    previous=keys;
    unsigned command=0;
    if (custom)
    {
        const auto e=menuEvent(manager,pauseMenu.form,&pauseMenu);
        if (e.back) command=pauseMenu.back();
        else if (e.activate || e.direction)
            command=pauseMenu.input(e.row,e.direction,down(VK_SHIFT),down(VK_CONTROL),lanGame.menu,now);
        else if (e.start && pauseMenu.page==PauseMenu::Home && pauseMenu.canStart) command=CmdStart;
        if (!pauseMenu.open())
        {
            frontInput.exit.begin(frontInput.nav.previous);
            switchScreen(manager,pauseScreen);
            selected=pauseSlot;
        }
    }
    else if (before && screen==pauseScreen)
    {
        command=pauseMenu.back();
        if (!pauseMenu.open()) selected=pauseSlot;
    }
    else if (before && !editingProfile && screen==1)
    {
        pauseMenu.row=selected-1;
        if (pauseMenu.page==PauseMenu::Directory) pauseMenu.form.browser.row=pauseMenu.row;
        const int direction=int(bool(pressed&KeyRight))-int(bool(pressed&KeyLeft));
        if (activated>=0 || direction)
            command=pauseMenu.input(activated>=0 ? activated : pauseMenu.row,activated>=0 ? 0 : direction,
                down(VK_SHIFT),down(VK_CONTROL),lanGame.menu,now);
        else if ((pressed&KeyStart) && pauseMenu.page==PauseMenu::Home && pauseMenu.canStart)
            command=CmdStart;
    }
    else if (pauseMenu.open() && screen!=1)
    {
        pauseMenu.show(PauseMenu::Closed);
        lanGame.menu.visible=false;
    }
    if (pauseMenu.page==PauseMenu::Profile) lanGame.settingsFrame(moduleHandle,pauseMenu.form.profile);
    if (pauseMenu.page==PauseMenu::Directory)
    {
        if (lanGame.browseFrame(moduleHandle,pauseMenu.form.browser)) pauseMenu.show(PauseMenu::Home);
        else pauseMenu.row=pauseMenu.form.browser.row;
    }
    if (command&CmdHud) hud=!hud;
    if (command&CmdDetails) overlay.toggleDetails();
    applyLook();
    if (pauseMenu.opacity.percent!=overlay.remoteOpacity.percent)
    {
        overlay.remoteOpacity=pauseMenu.opacity;
        wchar_t path[MAX_PATH]{};
        pauseMenu.displaySaveFailed=!lan::RoomFiles::beside(moduleHandle,L"GhostRunSA.ini",path) ||
            !pauseMenu.opacity.save(path);
    }
    for (int i=0;i<HudStyle::Count;++i)
    {
        if (pauseMenu.style.values[i]==overlay.style.values[i]) continue;
        overlay.style.values[i]=pauseMenu.style.values[i];
        wchar_t path[MAX_PATH]{};
        pauseMenu.displaySaveFailed=!lan::RoomFiles::beside(moduleHandle,L"GhostRunSA.ini",path) ||
            !pauseMenu.style.save(i,path);
    }
    // Paused GTA skips Render2dStuff. Run networking and setup here with
    // no world sample, model capture or rendering inside CGame::Process.
    lanGame.frame(moduleHandle,now,command,{},0,overlay,replay,hud,
        pauseMenu.open() ? lan::Live::Screen::GhostRun : lan::Live::Screen::Paused);
    if (lanGame.loadRequested() && dispatchLoad(manager)) return;
    if (command&CmdStop) pauseMenu.show(PauseMenu::Home);
    if (!pauseMenu.open()) return;
    if (pauseMenu.page==PauseMenu::Home || pauseMenu.page==PauseMenu::Players)
        lanGame.pausePlayers(now,pauseMenu.form,overlay.names);
    pauseMenu.build(lanGame.context(replay,hud,overlay.detailsOn()),lanGame.menu,lanGame.feed,
        lanGame.label(),lanGame.raceLabel(),now);
    if (screen!=1) switchScreen(manager,1);
    selected=pauseMenu.row+1;
}

void __fastcall pauseDraw(BYTE* manager,void*)
{
    readFlags();
    const bool open=manager[0x15D]==1 && pauseMenu.open();
    ghost::ScopedTitleScreen layout(open ? startScreen : nullptr,pauseMenu.rows(),ghost::pauseScreen,ghost::pauseSlot,
        pauseMenu.page==ghost::PauseMenu::Home ? 380 : 490,pauseMenu.groupBreak());
    reinterpret_cast<NativeMenu>(0x57C290)(manager);
    if (manager[0x5C] && ((open && !customMenus) || manager[0x15D]==ghost::pauseScreen)) drawMenuVersion();
}

void installPauseEntry()
{
    ghost::NativeScreen layout{};
    if (!nativePages || !ghost::readAt(uintptr_t(pauseRoot),0,layout) || !ghost::insertPauseEntry(layout) ||
        !replaceCall(0x53EB8C,0x57C290,uintptr_t(&pauseDraw)) ||
        !replaceCall(0x53BF44,0x57B440,uintptr_t(&pauseProcess))) return;
    pauseRoot->items[ghost::pauseSlot+1]=layout.items[ghost::pauseSlot+1];
    pauseRoot->items[ghost::pauseSlot]=layout.items[ghost::pauseSlot];
    pauseHooks=ui.quick=true;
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
        afterFadeHook=replaceCall(0x53EBA2,hudAfterFade,uintptr_t(&drawAfterFade));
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
    // Race list automatic launch: optional. Without it runners walk into
    // the marker and pick the course themselves.
    replaceCall(0x53BEE6, updatePads, uintptr_t(&padsFrame));
    // Menu mouse: optional. Without it the menu works from the keyboard.
    mouseHooked=replaceCall(0x541DD7, updateMouse, uintptr_t(&menuMouse));
    titleHooks=replaceCall(0x53E82D,0x57C290,uintptr_t(&titleDraw)) &&
        replaceCall(0x53E7A5,0x57B440,uintptr_t(&titleProcess));
    if (titleHooks) installTitleEntry();
    installPauseEntry();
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
