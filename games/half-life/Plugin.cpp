#include "core/WindowsApi.h"
#include "Engine.h"
#include "Session.h"
#include "Version.h"
#include <atomic>
#include <cstdio>
#include <optional>
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")

// Installed as GhostRunHL.asi beside hl.exe. The game's Miles sound library
// loads every .asi file in that folder, so no second injector is needed.
namespace
{
using namespace ghost::hl;
using ghost::Position;
HMODULE self{};
FrameHook::Function originalEntities{}, originalHud{};
Engine engine;
FILE* logFile{};
std::atomic<bool> commandsNeeded{true};
std::optional<Session> session;                 // main thread only
bool showHud=true;

void say(const char* format,...)
{
    char text[256];
    va_list values;
    va_start(values,format);
    vsnprintf(text,sizeof(text),format,values);
    va_end(values);
    if (!logFile) return;
    fprintf(logFile,"%10.3f  %s\n",double(GetTickCount64())/1000,text);
    fflush(logFile);
}

double seconds()
{
    LARGE_INTEGER now{},frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return double(now.QuadPart)/double(frequency.QuadPart);
}

std::wstring folder()
{
    wchar_t path[MAX_PATH]{};
    // Tests must not write to the player's own runs.
    if (GetEnvironmentVariableW(L"GHOSTRUN_HL_FOLDER",path,MAX_PATH)) return path;
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,path))) return L"";
    return std::wstring(path)+L"\\GhostRun\\Half-Life";
}

void drawGhost(const Pose& pose,Position viewer,float clock)
{
    static Entity e;
    static float since{};
    int index{};
    void* model=engine.loadModel("models/player.mdl",index);
    if (!model) return;
    // Fade out up close, so a ghost you overlap does not block the view.
    const Position apart=pose.place+viewer*-1;
    const float distance=sqrtf(dot(apart,apart));
    const int opacity=int(160*(std::min)(1.f,(std::max)(0.f,(distance-24)/72)));
    if (opacity<=0) return;
    if (e.state.sequence!=pose.body || clock<since) since=clock;    // restart the animation
    e={};
    e.model=model;
    e.origin=e.state.origin=pose.place;
    e.angles=e.state.angles={0,pose.yaw,0};
    e.state.modelIndex=index;
    e.state.sequence=pose.body;
    e.state.renderMode=2;                       // kRenderTransTexture
    e.state.renderAmount=opacity;
    e.state.animationTime=since;
    e.state.frameRate=1;
    memset(e.state.controller,127,sizeof(e.state.controller));
    memset(e.state.blending,127,sizeof(e.state.blending));
    engine.show(e);
}

void addCommands()
{
    engine.addCommand("gr_start",[] { session->start(); });
    engine.addCommand("gr_stop",[] { session->stop(); });
    engine.addCommand("gr_hud",[] { showHud=!showHud; });
    engine.addCommand("gr_ghost",[] {
        const char* wanted=engine.argumentCount()>1 ? engine.argument(1) : "";
        if (!strcmp(wanted,"auto")) session->select(Library::Choice::Automatic);
        else if (!strcmp(wanted,"last")) session->select(Library::Choice::Last);
        else if (!strcmp(wanted,"off")) session->select(Library::Choice::Off);
        else engine.print("gr_ghost auto: best full run, else the newest saved or last one\n"
            "gr_ghost last: the last abandoned run\ngr_ghost off\n");
    });
    engine.addCommand("gr_status",[] {
        const auto status=session->status();
        char text[256];
        sprintf_s(text,"GhostRun %s: %s\n",ghost::modVersion,status.empty() ? "no run in progress" : status.c_str());
        engine.print(text);
    });
}

void frame()
{
    if (!session) session.emplace(folder());
    if (commandsNeeded.exchange(false)) addCommands();
    char map[32];
    const Entity* player=engine.player();
    if (!player || !mapName(engine.level(),map)) return;
    Position view{};
    engine.viewAngles(view);
    Frame f;
    f.map=map;
    f.clock=engine.clock();
    f.wall=seconds();
    f.pose={player->origin,view.y,bodyAnimation(player->state.sequence,player->state.legs)};
    f.demo=engine.playingDemo();
    f.won=session->active() && !strcmp(map,"c4a3") && Server::nihilanthDying();
    const Break reason=session->update(f);
    if (reason!=Break::None)
        say("epoch %u %s: %s clock %.3f run %.3f at %.1f %.1f %.1f",session->epoch(),name(reason),map,f.clock,
            session->time()/1000.,f.pose.place.x,f.pose.place.y,f.pose.place.z);
    if (const auto news=session->news(); !news.empty())
    {
        say("%s",news.c_str());
        engine.print(("GhostRun: "+news+"\n").c_str());
    }
    Pose ghost;
    if (session->pose(map,ghost)) drawGhost(ghost,f.pose.place,f.clock);
}

void createEntities()
{
    originalEntities();
    frame();
}

// CHud::Redraw is a member function: its object arrives in ecx.
void __fastcall redraw(void* hud,void*,float time,int intermission)
{
    reinterpret_cast<void(__thiscall*)(void*,float,int)>(originalHud)(hud,time,intermission);
    if (!showHud || !session) return;
    const auto status=session->status();
    if (status.empty()) return;
    engine.color(1,.7f,.1f);
    engine.text(10,engine.screenHeight()*2/5,status.c_str());
}

// The engine loads client.dll after us and can load it again.
DWORD WINAPI watch(LPVOID)
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self,path,MAX_PATH);
    if (wchar_t* dot=wcsrchr(path,L'.')) wcscpy_s(dot,MAX_PATH-size_t(dot-path),L".log");
    logFile=_wfsopen(path,L"w",_SH_DENYWR);
    say("%s loaded, BXT %s",ghost::BuildLabel(self).text,GetModuleHandleW(L"BunnymodXT.dll") ? "present" : "absent");
    bool refused=false;
    for (;;Sleep(50))
    {
        HMODULE client{};
        if (!GetModuleHandleExW(0,L"client.dll",&client)) continue;    // holds it while we look
        if (!FrameHook::supported(client))
        {
            if (!refused) say("unsupported client.dll, GhostRun stays off");
            refused=true;
        }
        else if (const Engine found=FrameHook::engine(client); found.table)
        {
            engine=found;
            if (FrameHook::install(FrameHook::find(client,FrameHook::entities),createEntities,originalEntities))
            {
                commandsNeeded=true;
                say("frame hook installed, BXT %s",GetModuleHandleW(L"BunnymodXT.dll") ? "present" : "absent");
            }
            if (FrameHook::install(FrameHook::find(client,FrameHook::hud),
                reinterpret_cast<FrameHook::Function>(redraw),originalHud)) say("HUD hook installed");
        }
        FreeLibrary(client);
    }
}
}

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID)
{
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    self=module;
    DisableThreadLibraryCalls(module);
    // Miles unloads files that are not sound providers. Stay loaded.
    HMODULE pinned{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCWSTR>(module),&pinned);
    wchar_t host[MAX_PATH]{};
    GetModuleFileNameW(nullptr,host,MAX_PATH);
    const wchar_t* file=wcsrchr(host,L'\\');
    if (file && !_wcsicmp(file+1,L"hl.exe"))
        if (const HANDLE thread=CreateThread(nullptr,0,watch,nullptr,0,nullptr)) CloseHandle(thread);
    return TRUE;
}
