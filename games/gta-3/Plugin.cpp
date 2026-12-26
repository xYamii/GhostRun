#include "Overlay.h"
#pragma comment(lib,"user32.lib")

namespace
{
using namespace ghost;
using namespace ghost::iii;
HMODULE module{};
Live live;
Replay replay;
Overlay overlay;
std::unique_ptr<Reader> pack;
DWORD packScript{},selection{};
bool missionPassed{},hud=true,menuOpen{},hold{},inputBlocked{},hooksReady{};
DWORD lastFrame{};
int focus{};

enum Action { Record, Play, Practice, Create, Join, Connect, Copy, Stop, Hud, Count };
enum Key { MenuKey, Up, Down, Left, Right, Enter, Ready, Start, Finish };

unsigned keys(bool active)
{
    static unsigned previous{};
    constexpr int codes[]={VK_F6,VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT,VK_RETURN,VK_F9,VK_F10,VK_F11};
    unsigned down{};
    for (unsigned i=0;i<std::size(codes);++i)
        if (GetAsyncKeyState(codes[i])<0) down|=1u<<i;
    const unsigned pressed=active ? down&~previous : 0;
    previous=down;
    return pressed;
}

void openPack(DWORD script)
{
    if (pack && packScript==script) return;
    pack.reset();
    selection=0;
    if (script!=Format::stock && script!=Format::toughened) return;
    wchar_t file[MAX_PATH]{};
    auto next=std::make_unique<Reader>();
    const auto name=script==Format::stock ? L"Practice.gr3pack" : L"Toughened.gr3pack";
    if (live.beside(module,name,file) && next->open(file,"GR3PAK1"))
    {
        pack=std::move(next);
        packScript=script;
    }
}

void prepare(DWORD now,DWORD script)
{
    Publication entry;
    SaveHash hash{};
    char prefix[MAX_PATH]{};
    if (!pack || packScript!=script || !pack->load(selection,entry,hash) || !read(savePrefix,prefix))
    {
        live.say(now,"Missing or invalid practice pack.");
        return;
    }
    const int slot=stage(prefix,entry,script);
    if (!slot) live.say(now,"Check script version and available save slots.");
    else
    {
        char line[64]{};
        sprintf_s(line,"Practice ready. Load slot %d in the pause menu.",slot);
        live.say(now,line);
    }
}

void actions(DWORD now,DWORD script,const Sample& player,unsigned pressed,bool& stop)
{
    if (pressed&(1<<MenuKey))
    {
        menuOpen=!menuOpen;
        if (menuOpen) openPack(script);
    }
    if (!menuOpen) return;
    if (pressed&(1<<Up)) focus=(focus+Count-1)%Count;
    if (pressed&(1<<Down)) focus=(focus+1)%Count;
    if (focus==Practice && pack)
    {
        const auto count=pack->header.count;
        if (pressed&(1<<Left)) selection=(selection+count-1)%count;
        if (pressed&(1<<Right)) selection=(selection+1)%count;
    }
    if (!(pressed&(1<<Enter))) return;
    menuOpen=false;
    switch (focus)
    {
    case Record:
        if (replay.mode==Replay::Recording) replay.mode=Replay::Idle;
        else replay.record(now,player);
        break;
    case Play:
        if (replay.mode==Replay::Playing) replay.mode=Replay::Idle;
        else if (replay.mode==Replay::Recording || !replay.duration()) live.say(now,"Record and stop a take first.");
        else replay.play(now);
        break;
    case Practice:
        if (live.lobby.active()) live.say(now,"Stop the race before preparing a save.");
        else prepare(now,script);
        break;
    case Create: case Join:
        if (live.net.online() || live.pending) live.say(now,"Leave your room first.");
        else if (live.rooms<lan::invite::Clipboard>(module,now,focus==Create,L"GhostRunIII.ini"))
            live.connect(module,now);
        break;
    case Connect:
        if (live.net.online() || live.pending) live.leave();
        else live.connect(module,now);
        break;
    case Copy:
        if (live.net.online() && live.host()) live.copyCode<lan::invite::Clipboard>(module,now);
        else live.say(now,"Only the host can copy the code.");
        break;
    case Stop:
        if (live.host()) stop=true;
        else live.say(now,"Only the host can stop the race.");
        break;
    case Hud: hud=!hud; break;
    }
}

void frame()
{
    const DWORD now=GetTickCount();
    static bool initialized{};
    if (!initialized)
    {
        wchar_t file[MAX_PATH]{};
        if (live.beside(module,L"GhostRunIII.ini",file)) live.name=lan::invite::loadSettings(file).name;
        initialized=true;
    }
    DWORD pid{},script{};
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    BYTE mode{},paused{},frozen{};
    Sample player{};
    if (!read(scriptSpace+3,script)) return;
    const bool active=pid==GetCurrentProcessId() && read(replayMode,mode) && !mode &&
        read(userPause,paused) && !paused && read(codePause,frozen) && !frozen &&
        script && sample(players,player);
    const auto pressed=keys(active);
    bool stop=false;
    if (active) actions(now,script,player,pressed,stop);
    else
    {
        menuOpen=false;
        replay.nativePlayback(now);
    }
    live.tick(now,script,active ? &player : nullptr,pressed&(1<<Ready),pressed&(1<<Start),
        stop,missionPassed,pressed&(1<<Finish));
    missionPassed=false;
    lastFrame=now;
    if (!active) return;
    replay.capture(now,player);
    Sample take{};
    const bool playing=replay.pose(now,0,take);
    if (!overlay.begin()) return;
    if (playing) overlay.drawGhost(take,player,"GHOST",0xFFB648);
    for (int i=0;i<lan::capacity;++i)
    {
        const auto& track=live.net.tracks[i];
        if (!track.active(now) || track.current.holding) continue;
        char id[16];
        sprintf_s(id,"P%d",i+1);
        overlay.drawGhost(track.pose(now),player,track.current.name[0] ? track.current.name.data() : id,0x68D8FF);
    }
    overlay.status(live,replay,now,hud);
    if (menuOpen)
    {
        char practice[64]="Practice pack unavailable";
        if (pack) sprintf_s(practice,"<  %s  >",pack->records[selection].name);
        const char* rows[]={
            replay.mode==Replay::Recording ? "Stop recording" : "Record ghost",
            replay.mode==Replay::Playing ? "Stop playback" : "Play last take",
            practice,"Create room","Join copied room code",
            live.connecting() ? "Cancel connection" : live.net.online() ? "Leave room" : "Reconnect",
            "Copy room code","Stop race",hud ? "Hide HUD" : "Show HUD"
        };
        static_assert(std::size(rows)==Count);
        overlay.menu(focus,rows,Count,focus==Practice ? "Left / Right choose    Enter uses a free slot" :
            "F9 ready     F10 start     F11 manual finish");
    }
    overlay.flush();
}

void __cdecl onDisplay()
{
    reinterpret_cast<void(__cdecl*)()>(display)();
    if (!hooksReady) return;
    try { frame(); }
    catch (...) { menuOpen=false; missionPassed=false; }
}

void __cdecl onTimer()
{
    // The display callback can disappear during a fade or load. Do not
    // hold the engine indefinitely if the next frame never arrives.
    const DWORD now=GetTickCount();
    const bool recent=hooksReady && now-lastFrame<250;
    hold=recent && live.lobby.countdown(now,live.seat())>0;
    inputBlocked=recent && menuOpen;
    ScopedFlag pause(*reinterpret_cast<volatile BYTE*>(codePause),hold ? 1 : 0);
    reinterpret_cast<void(__cdecl*)()>(timerUpdate)();
}

void __cdecl onProcess()
{
    ScopedFlag controls(*reinterpret_cast<volatile BYTE*>(padControls),inputBlocked ? 8 : 0);
    ScopedFlag pause(*reinterpret_cast<volatile BYTE*>(codePause),hold ? 1 : 0);
    reinterpret_cast<void(__cdecl*)()>(gameProcess)();
}

// The mission-passed opcode calls this after incrementing CStats. Loading
// a more advanced save also changes the counter but never signals a finish.
void __cdecl onPassed()
{
    reinterpret_cast<void(__cdecl*)()>(checkpoint)();
    missionPassed=true;
}

bool replaceCall(uintptr_t site,uintptr_t original,uintptr_t hook)
{
    BYTE opcode{};
    DWORD delta{},old{};
    auto operand=reinterpret_cast<void*>(site+1);
    if (!read(site,opcode) || opcode!=0xE8 || !read(site+1,delta) || site+5+delta!=original ||
        !VirtualProtect(operand,4,PAGE_EXECUTE_READWRITE,&old)) return false;
    delta=DWORD(hook-(site+5));
    memcpy(operand,&delta,4);
    VirtualProtect(operand,4,old,&old);
    FlushInstructionCache(GetCurrentProcess(),operand,4);
    return true;
}
}

BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,LPVOID)
{
    static_assert(sizeof(void*)==4);
    if (reason!=DLL_PROCESS_ATTACH || uintptr_t(GetModuleHandleW(nullptr))!=base ||
        !matches([](uintptr_t at,auto& out){ return read(at,out); })) return TRUE;
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(self),&pinned)) return TRUE;
    module=self;
    hooksReady=replaceCall(displayCall,display,uintptr_t(&onDisplay)) &&
        replaceCall(passedCall,checkpoint,uintptr_t(&onPassed)) &&
        replaceCall(timerCall,timerUpdate,uintptr_t(&onTimer)) &&
        replaceCall(processCall,gameProcess,uintptr_t(&onProcess));
    return TRUE;
}
