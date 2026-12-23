#include "Live.h"
#include "FrontNative.h"
#include "NativeMenu.h"
#include "Version.h"

static_assert(sizeof(void*)==4);

// GhostRun for GTA Vice City, Japanese retail executable. Every hook replaces
// the operand of one call instruction whose original target was checked.
namespace
{
namespace vc=ghost::vc;
ghost::Replay replay;
ghost::lan::Live lanGame;
ghost::MainMenu ui;
ghost::TitleMenu titleMenu;
ghost::PauseMenu pauseMenu;
bool menuHooks{},afterFadeHook{},introStepped{},hud=true;
ghost::MenuContext uiContext;
ghost::Hotspots hotspots;
ghost::Pointer pointer;
// Mouse movement GTA read while the F6 menu was open.
float mouseX{},mouseY{};
int mouseWheel{};
HMODULE moduleHandle{};
ghost::Overlay overlay;
ghost::Models models;

BYTE flagAt(uintptr_t address) { return *reinterpret_cast<volatile BYTE*>(address); }
bool menuActive() { return flagAt(vc::data::menu+vc::menu::active)!=0; }

void recordFrame(DWORD now,uintptr_t entity,ghost::Sample& s,bool first)
{
    ghost::Sample target{};
    models.capture(entity,s);
    if (auto car=ghost::entryTarget(entity,s,target)) models.capture(car,target);
    if (first) replay.record(now,s,target);
    else replay.capture(now,s,target);
}

void drawPlayback(DWORD now,const ghost::Sample& viewer,bool showHud)
{
    ghost::Sample pose{},target{},shared{};
    if (lanGame.referencePose(now,viewer.area,shared))
        overlay.draw(replay,now,viewer,&shared,false,models);
    const bool visible=replay.pose(now,viewer.area,pose,&target);
    const ghost::MenuView view{&ui,&uiContext,&lanGame.menu,&lanGame.feed,&hotspots,&pointer,
        afterFadeHook && lanGame.menu.selected.newGame() ? -1 : lanGame.countdown(now)};
    const bool shown=view.countdown>=0 || ui.open() || (lanGame.feed.results && lanGame.feed.shown);
    if (!showHud && !visible && !shown) return;
    if (visible && target.riding) overlay.draw(replay,now,viewer,&target,false,models);
    overlay.draw(replay,now,viewer,visible ? &pose : nullptr,showHud,models,lanGame.label(),0,
        lanGame.raceLabel(),&view,&lanGame.standings);
}

// The timer and simulation get the same decision for this frame. Code pause
// is restored before rendering, so input, the HUD and networking stay alive.
bool freezeFrame{},awaitingNativeLoad{};
ghost::saves::LoadCheck loadCheck;

void leaveWorld()
{
    introStepped=freezeFrame=awaitingNativeLoad=false;
    pauseMenu.show(ghost::PauseMenu::Closed);
    titleMenu.show(ghost::TitleMenu::Closed);
    ui.close();
    lanGame.restarting();
}
// Load Game reinitialises the running world and passes here before
// GenericLoad. New Game instead shuts the whole world down first.
void __cdecl restartTimer()
{
    leaveWorld();
    reinterpret_cast<void(__cdecl*)()>(vc::code::timerInitialise)();
}
void __cdecl shutdownForNewGame()
{
    leaveWorld();
    reinterpret_cast<void(__cdecl*)()>(vc::code::gameShutdown)();
}
bool __cdecl loadGame()
{
    char path[260]{};
    if (lanGame.expectsLoad() && ghost::readAt(vc::data::loadName,0,path) && memchr(path,0,sizeof(path)))
        loadCheck.begin(path);
    const bool ok=reinterpret_cast<bool(__cdecl*)()>(vc::code::genericLoad)();
    lanGame.loaded(GetTickCount(),loadCheck.finish(ok,lanGame.menu.selected));
    return ok;
}
void __cdecl updateGameTimer()
{
    const auto now=GetTickCount();
    if (lanGame.awaitingNewGame())
    {
        ghost::Sample player{};
        if (ghost::sample(vc::data::players,player)) lanGame.newGameFrame(now);
    }
    freezeFrame=lanGame.frozen(now);
    ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(vc::data::codePause),
        reinterpret_cast<void(__cdecl*)()>(vc::code::timerUpdate));
}
void __cdecl processGame()
{
    // The open F6 menu takes the arrow keys and Enter from the game.
    ghost::blockMovement(lanGame.blockingMovement() || ui.open(),
        *reinterpret_cast<volatile WORD*>(vc::data::padControls),[] {
            ghost::pausedStep(freezeFrame,*reinterpret_cast<volatile BYTE*>(vc::data::codePause),
                reinterpret_cast<void(__cdecl*)()>(vc::code::gameProcess));
        });
    // Do not wait for Render2dStuff. A frozen black camera would prevent
    // that callback, which in turn would prevent the countdown releasing it.
    introStepped=false;
    const bool paused=flagAt(vc::data::userPause)!=0;
    if (!menuHooks && paused) lanGame.pausedFrame(GetTickCount());
    if (paused || menuActive() || flagAt(vc::data::replayMode)==1 || !lanGame.needsIntroStep()) return;
    ghost::Sample player{};
    uintptr_t entity{};
    if (ghost::sample(vc::data::players,player,&entity))
    {
        lanGame.introStep(moduleHandle,GetTickCount(),player,entity,overlay,replay);
        introStepped=true;
    }
}

// CPad::UpdateMouse. While the F6 menu is open the frame's mouse input moves
// its pointer instead: the camera, aiming and firing see a still mouse.
void __fastcall menuMouse(void* pad,void*)
{
    reinterpret_cast<void(__thiscall*)(void*)>(vc::code::updateMouse)(pad);
    if (!ui.open() || menuActive()) return;
    // CMouseControllerState: seven buttons, then X and Y.
    auto* state=reinterpret_cast<BYTE*>(vc::data::mouse);
    auto* axis=reinterpret_cast<float*>(vc::data::mouse+8);
    // Undo GTA's own invert options to get the raw direction.
    mouseX+=flagAt(vc::data::invertMouse) ? -axis[0] : axis[0];
    mouseY+=flagAt(vc::data::invertMouse+1) ? -axis[1] : axis[1];
    if (state[3]) ++mouseWheel;
    if (state[4]) --mouseWheel;
    memset(state,0,7);
    axis[0]=axis[1]=0;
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
    if (!plan.newGame() || menuActive()) return;
    const int step=lanGame.countdown(GetTickCount());
    if (step<0 && !lanGame.newGameStarting()) return;
    overlay.drawNewGame(plan,step);
}
// Idle draws this HUD pass after the fade, on black frames too. Only draw
// here, never process the lobby a second time.
void __cdecl drawAfterFade()
{
    reinterpret_cast<void(__cdecl*)()>(vc::code::afterFade)();
    drawNewGameStart();
}
void __cdecl radarBlips()
{
    reinterpret_cast<void(__cdecl*)()>(vc::code::drawBlips)();
    if (!menuActive()) overlay.drawRadar(lanGame.radarMarkers(),GetTickCount());
}

bool gameHudDrawn{};
void drawGameHud()
{
    if (gameHudDrawn) return;
    gameHudDrawn=true;
    reinterpret_cast<void(__cdecl*)()>(vc::code::render2d)();
}
void processFrame()
{
    if (introStepped)
    {
        drawGameHud();
        if (!afterFadeHook) drawNewGameStart();
        return;
    }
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
    const unsigned keys = (down(VK_F6) ? KeyMenu : 0) | (down(VK_UP) ? KeyUp : 0) |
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
    if (!ghost::readAt(vc::data::replayMode,0,nativeMode))
        return;
    ghost::Sample s{};
    if (nativeMode != 0)
    {
        lanGame.menu.visible=false;
        ui.close();
        replay.nativePlayback(now);
        lanGame.frame(moduleHandle,now,0,lastLive,0,overlay,replay,false);
        if (lanGame.loadRequested()) lanGame.loadFailed(now);
        drawPlayback(now,lastLive,false);
        return;
    }
    uintptr_t entity{};
    if (!ghost::sample(vc::data::players, s, &entity))
        return;
    // The first player can also be created inside CGame::Process.
    lanGame.newGameFrame(now);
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
    if (!menuHooks && lanGame.loadRequested()) lanGame.loadFailed(now);
    if (ui.page==MainMenu::Main)
    {
        uiContext=lanGame.context(replay,hud,overlay.detailsOn());
        ui.build(uiContext);
    }
    drawPlayback(now,s,hud);
}
// The overlay draws the game's HUD between the ghosts and its own panels.
// Frames without an overlay draw it here.
void __cdecl drawFrame()
{
    gameHudDrawn=false;
    overlay.gameHud=drawGameHud;
    processFrame();
    drawGameHud();
}

// Leave calls redirected by another mod alone.
bool replaceCall(uintptr_t site, uintptr_t expected, uintptr_t target)
{
    BYTE opcode{};
    DWORD original{};
    if (!ghost::readAt(site,0,opcode) || opcode != 0xE8 ||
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

// ---- The game's menus. Our pages replace a native page while they are
// open: its input is skipped and its rows are blanked, but the game still
// draws the backdrop and stays on the page the player came from.
using NativeMenu=void(__thiscall*)(BYTE*);
using SwitchScreen=void(__thiscall*)(BYTE*,int);
const auto switchScreen=reinterpret_cast<SwitchScreen>(vc::code::menuSwitch);
const auto screens=reinterpret_cast<ghost::NativeScreen*>(vc::data::menuTable);

int& field(BYTE* manager,unsigned offset) { return *reinterpret_cast<int*>(manager+offset); }
const char* buildText()
{
    static const ghost::BuildLabel build(moduleHandle,ghost::lan::protocol);
    return build.text;
}
const wchar_t* __fastcall menuText(void* text,void*,const char* key)
{
    if (!memcmp(key,ghost::ghostKey,sizeof(ghost::ghostKey))) return L"GhostRun";
    return reinterpret_cast<const wchar_t*(__thiscall*)(void*,const char*)>(vc::code::getText)(text,key);
}
void __fastcall menuTarget(BYTE* manager,void*,int target)
{
    if (target!=ghost::ghostTarget) { switchScreen(manager,target); return; }
    if (field(manager,vc::menu::screen)==vc::menu::startPage) titleMenu.open();
    else pauseMenu.show(ghost::PauseMenu::Home);
}

// Start a load or a New Game the way the native pages do.
bool dispatchLoad(BYTE* manager,bool fromTitle)
{
    using namespace ghost;
    if (!manager[vc::menu::active] || manager[vc::menu::shutdownRequested] || !lanGame.takeLoadRequest(fromTitle))
        return false;
    const auto closeAll=[] {
        pauseMenu.show(PauseMenu::Closed);
        titleMenu.show(TitleMenu::Closed);
        ui.close();
    };
    if (lanGame.menu.selected.newGame())
    {
        // "New Game / Yes", action 23 at 0x499B38.
        const auto audio=reinterpret_cast<void*>(vc::data::audio);
        const auto simple=[&](uintptr_t fn) { reinterpret_cast<void(__thiscall*)(void*)>(fn)(audio); };
        const auto value=[&](uintptr_t fn,int v) { reinterpret_cast<void(__thiscall*)(void*,int)>(fn)(audio,v); };
        simple(vc::code::audioDestroy);
        simple(vc::code::audioService);
        manager[vc::menu::shutdownRequested]=1;
        manager[vc::menu::wantRestart]=1;
        value(vc::code::audioEffects,0);
        value(vc::code::audioMusic,0);
        memset(reinterpret_cast<void*>(vc::code::favouriteRadio),0,10*sizeof(float));
        reinterpret_cast<NativeMenu>(vc::code::menuToggle)(manager);
        value(vc::code::audioReset,*reinterpret_cast<int*>(vc::data::timer));
        awaitingNativeLoad=false;
        closeAll();
        return true;
    }
    wchar_t slot[MAX_PATH]{};
    if (lanGame.expectsLoad() && saves::slotPath(slot) && saves::matchesSlot(slot,lanGame.menu.selected))
    {
        // The loading page checks the zero-based slot on its next update,
        // then restarts the game exactly as Load Game does.
        field(manager,vc::menu::saveSlot)=7;
        switchScreen(manager,vc::menu::loadingPage);
        if (field(manager,vc::menu::screen)==vc::menu::loadingPage)
        {
            awaitingNativeLoad=true;
            closeAll();
            return true;
        }
    }
    lanGame.loadFailed(GetTickCount());
    return false;
}
void checkNativeLoad(BYTE* manager)
{
    if (awaitingNativeLoad && manager[vc::menu::active] && !manager[vc::menu::shutdownRequested] &&
        field(manager,vc::menu::screen)!=vc::menu::loadingPage)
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

// While a GhostRun page is visible we own its input.
struct FrontInput
{
    ghost::front::Navigation nav;
    ghost::front::MenuExit exit;
    ghost::front::CursorMotion cursor;
    int x=-1,y=-1;
    bool mouse{};
    static const BYTE* buttons() { return reinterpret_cast<const BYTE*>(vc::data::mouse); }
    static bool down(int key) { return GetAsyncKeyState(key)<0; }
    static unsigned actionKeys()
    {
        using N=ghost::front::Navigation;
        return (down(VK_RETURN) || down(VK_SPACE) ? N::Accept : 0)|(down(VK_ESCAPE) ? N::Cancel : 0)|
            (down(VK_LBUTTON) || buttons()[0] ? N::Click : 0)|(down(VK_RBUTTON) || buttons()[1] ? N::Secondary : 0);
    }
    // The key that closed our page must not also act on the native one.
    bool leaving() { return exit.held && exit.consume(actionKeys()); }
    ghost::front::Event read(const ghost::front::Page& page)
    {
        using N=ghost::front::Navigation;
        const HWND window=GetForegroundWindow();
        DWORD pid{};
        GetWindowThreadProcessId(window,&pid);
        const int width=*reinterpret_cast<int*>(vc::data::width),height=*reinterpret_cast<int*>(vc::data::height);
        if (pid!=GetCurrentProcessId() || width<=0 || height<=0)
        {
            cursor={};
            mouse=false;
            return {page.selected};
        }
        const auto axis=reinterpret_cast<const float*>(vc::data::mouse+8);
        const unsigned keys=(down(VK_UP) ? N::Up : 0)|(down(VK_DOWN) ? N::Down : 0)|
            (down(VK_LEFT) ? N::Left : 0)|(down(VK_RIGHT) ? N::Right : 0)|
            actionKeys()|(down(VK_F10) ? N::Start : 0)|(down(VK_CONTROL) && down('V') ? N::Paste : 0)|
            (down(VK_PRIOR) ? N::Prior : 0)|(down(VK_NEXT) ? N::Next : 0);
        POINT pos{};
        RECT client{};
        const int oldX=x,oldY=y;
        if (!GetCursorPos(&pos) || !ScreenToClient(window,&pos) || !GetClientRect(window,&client)) client={};
        const bool first=!cursor.sampled;
        if (first) nav={};
        cursor.update(x,y,width,height,int(axis[0]),int(axis[1]),pos.x,pos.y,client.right,client.bottom);
        const bool moved=!first && (x!=oldX || y!=oldY);
        const int wheel=first ? 0 : int(buttons()[4]!=0)-int(buttons()[3]!=0);
        if (moved || wheel || (keys&(N::Click|N::Secondary))) mouse=true;
        else if (keys&(N::Up|N::Down|N::Left|N::Right)) mouse=false;
        const ghost::front::Viewport v(width,height);
        return nav.input(page,keys,GetTickCount(),(x-v.offset)/v.sx,y/v.sy,moved,wheel);
    }
} frontInput;

ghost::front::Event menuEvent(ghost::TitleMenu& t,ghost::PauseMenu* pause=nullptr)
{
    const ghost::front::Page page(t,pause);
    auto e=frontInput.read(page);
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
    using namespace ghost;
    const DWORD now=GetTickCount();
    const auto before=titleMenu.page;
    auto action=TitleMenu::None;
    if (before==TitleMenu::Closed || !manager[vc::menu::active])
    {
        frontInput.cursor={};
        if (!frontInput.leaving()) reinterpret_cast<NativeMenu>(vc::code::menuProcess)(manager);
    }
    else
    {
        const auto e=menuEvent(titleMenu);
        if (e.back) action=titleMenu.activate(titleMenu.rows()-1);
        else if (e.activate) action=titleMenu.activate(e.row);
        else if (e.direction && before>=TitleMenu::Setup)
            titleMenu.adjust(e.row,e.direction,GetAsyncKeyState(VK_SHIFT)<0,GetAsyncKeyState(VK_CONTROL)<0);
        else if (e.start && before==TitleMenu::Room && titleMenu.host)
            action=titleMenu.solo() ? TitleMenu::Solo : titleMenu.canStart ? TitleMenu::Start : TitleMenu::None;
        else if (e.paste && before==TitleMenu::Join && !titleMenu.waiting) action=TitleMenu::Paste;
    }
    lanGame.titleFrame(moduleHandle,now,titleMenu,action);
    checkNativeLoad(manager);
    if (lanGame.loadRequested() && !dispatchLoad(manager,true) && !lanGame.loadRequested())
    {
        titleMenu.show(TitleMenu::Room);
        strcpy_s(titleMenu.status,lanGame.menu.selected.newGame() ? "Could not start New Game." :
            "Could not verify slot 8. Prepare the segment again.");
    }
    if (titleMenu.page!=TitleMenu::Closed)
    {
        if (titleMenu.row<0 || titleMenu.row>=titleMenu.rows()) titleMenu.row=0;
    }
    else if (before!=TitleMenu::Closed) frontInput.exit.begin(frontInput.nav.previous);
}

void __fastcall pauseProcess(BYTE* manager,void*)
{
    using namespace ghost;
    const auto active=[&] { return manager[vc::menu::active]!=0; };
    // A quick-menu command or a remote host can request a load while the
    // menu is closed. Let GTA open it and perform its normal pause setup.
    if (lanGame.loadRequested() && !active() && !manager[vc::menu::shutdownRequested])
        manager[vc::menu::startRequested]=1;
    const bool open=pauseMenu.open() && active();
    if (!open)
    {
        frontInput.cursor={};
        if (!frontInput.leaving()) reinterpret_cast<NativeMenu>(vc::code::menuProcess)(manager);
    }
    checkNativeLoad(manager);
    if (lanGame.loadRequested() && dispatchLoad(manager,false)) return;
    if (!active())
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
    const auto down=[](int key) { return GetAsyncKeyState(key)<0; };
    unsigned command=0;
    if (open)
    {
        const auto e=menuEvent(pauseMenu.form,&pauseMenu);
        if (e.back) command=pauseMenu.back();
        else if (e.activate || e.direction)
            command=pauseMenu.input(e.row,e.direction,down(VK_SHIFT),down(VK_CONTROL),lanGame.menu,now);
        else if (e.start && pauseMenu.page==PauseMenu::Home && pauseMenu.canStart) command=CmdStart;
        if (!pauseMenu.open()) frontInput.exit.begin(frontInput.nav.previous);
    }
    if (pauseMenu.page==PauseMenu::Profile) lanGame.settingsFrame(moduleHandle,pauseMenu.form.profile);
    if (pauseMenu.page==PauseMenu::Directory)
    {
        if (lanGame.browseFrame(moduleHandle,pauseMenu.form.browser)) pauseMenu.show(PauseMenu::Home);
        else pauseMenu.row=pauseMenu.form.browser.row;
    }
    if (command&CmdHud) hud=!hud;
    if (command&CmdDetails) overlay.toggleDetails();
    // A paused game skips Render2dStuff. Run networking and setup here with
    // no world sample, model capture or rendering inside CGame::Process.
    lanGame.frame(moduleHandle,now,command,{},0,overlay,replay,hud,
        pauseMenu.open() ? lan::Live::Screen::GhostRun : lan::Live::Screen::Paused);
    if (lanGame.loadRequested() && dispatchLoad(manager,false)) return;
    if (command&CmdStop)
    {
        pauseMenu.show(PauseMenu::Closed);
        manager[vc::menu::shutdownRequested]=1;
        return;
    }
    if (!pauseMenu.open()) return;
    if (pauseMenu.page==PauseMenu::Home || pauseMenu.page==PauseMenu::Players)
        lanGame.pausePlayers(now,pauseMenu.form,overlay.names);
    pauseMenu.build(lanGame.context(replay,hud,overlay.detailsOn()),lanGame.menu,lanGame.feed,
        lanGame.label(),lanGame.raceLabel(),now);
}

void __fastcall menuDraw(BYTE* manager,void*)
{
    using namespace ghost;
    const bool paused=pauseMenu.open(),open=manager[vc::menu::active] && (paused || titleMenu.page!=TitleMenu::Closed);
    const int page=field(manager,vc::menu::screen);
    {
        ScopedBlankPage blank(open && page>=0 && page<33 ? &screens[page] : nullptr);
        reinterpret_cast<NativeMenu>(vc::code::menuDraw)(manager);
    }
    const int width=*reinterpret_cast<int*>(vc::data::width),height=*reinterpret_cast<int*>(vc::data::height);
    if (width<=0 || height<=0) return;
    if (open)
    {
        {
            front::NativeCanvas canvas(width,height);
            front::draw(canvas,front::Page(paused ? pauseMenu.form : titleMenu,paused ? &pauseMenu : nullptr),buildText());
        }
        if (frontInput.mouse) overlay.drawCursor(frontInput.x,frontInput.y);
    }
    else if (page==vc::menu::startPage || page==vc::menu::pausePage)
    {
        front::NativeCanvas::flush();
        overlay.drawVersion(buildText());
    }
}

bool installMenus()
{
    ghost::NativeScreen start{},pause{};
    if (!ghost::readAt(uintptr_t(&screens[vc::menu::startPage]),0,start) ||
        !ghost::readAt(uintptr_t(&screens[vc::menu::pausePage]),0,pause) ||
        !ghost::insertGhostRow(start,"FEM_MM") || !ghost::insertGhostRow(pause,"FET_PAU")) return false;
    // Take every hook before showing a row that depends on them.
    if (!replaceCall(0x499BDF,vc::code::menuSwitch,uintptr_t(&menuTarget))) return false;
    for (const uintptr_t site:{0x49B5F7,0x49C1C4,0x49E1F6,0x49E2B5,0x49E42C,0x49E4AD,0x49E4CA,0x49E96A,
        0x49EC04,0x49ECCF,0x49EDD4,0x49EE54,0x49EEC5,0x49EF6C,0x49F009})
        if (!replaceCall(site,vc::code::getText,uintptr_t(&menuText))) return false;
    if (!replaceCall(0x4A5653,vc::code::menuDraw,uintptr_t(&menuDraw)) ||
        !replaceCall(0x4A5A4E,vc::code::menuDraw,uintptr_t(&menuDraw)) ||
        !replaceCall(0x4A55A8,vc::code::menuProcess,uintptr_t(&titleProcess)) ||
        !replaceCall(0x4A3D53,vc::code::menuProcess,uintptr_t(&pauseProcess))) return false;
    DWORD old{};
    if (!VirtualProtect(screens,33*sizeof(*screens),PAGE_READWRITE,&old)) return false;
    screens[vc::menu::startPage]=start;
    screens[vc::menu::pausePage]=pause;
    return true;
}

void install(HMODULE self)
{
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(self),&pinned)) return;
    if (!replaceCall(0x4A59AE,vc::code::render2d,uintptr_t(&drawFrame))) return;
    lanGame.hooksReady=replaceCall(0x4A56A7,vc::code::timerUpdate,uintptr_t(&updateGameTimer)) &&
        replaceCall(0x4A56C0,vc::code::gameProcess,uintptr_t(&processGame));
    if (lanGame.hooksReady)
    {
        afterFadeHook=replaceCall(0x4A5A58,vc::code::afterFade,uintptr_t(&drawAfterFade));
        lanGame.loadHook=replaceCall(0x4A3FB1,vc::code::timerInitialise,uintptr_t(&restartTimer)) &&
            replaceCall(0x60036D,vc::code::gameShutdown,uintptr_t(&shutdownForNewGame)) &&
            replaceCall(0x4A402F,vc::code::genericLoad,uintptr_t(&loadGame));
        menuHooks=ui.quick=installMenus();
    }
    // Optional. Without these the menu works from the keyboard and other
    // players have no radar arrows.
    replaceCall(0x4AAFEA,vc::code::updateMouse,uintptr_t(&menuMouse));
    replaceCall(0x55AC7E,vc::code::drawBlips,uintptr_t(&radarBlips));
}
}

BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,LPVOID)
{
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    if (uintptr_t(GetModuleHandleW(nullptr))!=0x400000 || !vc::matches()) return TRUE;
    moduleHandle=self;
    install(self);
    return TRUE;
}
