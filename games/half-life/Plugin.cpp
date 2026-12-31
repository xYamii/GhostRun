#include "core/WindowsApi.h"
#include "Engine.h"
#include "Session.h"
#include "Live.h"
#include "Settings.h"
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
std::optional<Settings> settings;
std::optional<Room> room;                       // the others, when online
std::vector<Runner> runners;                    // as of this frame
bool showHud=true;
constexpr size_t ownGhost=0;                    // figures: the recorded ghost, then the runners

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

void drawGhost(size_t figure,const Pose& pose,Position viewer,float clock)
{
    // The engine keeps the address until it has drawn the frame.
    static Entity entities[1+ghost::lan::capacity];
    static float started[1+ghost::lan::capacity];
    if (figure>=std::size(entities)) return;
    Entity& e=entities[figure];
    float& since=started[figure];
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

void tell(const std::string& text)
{
    say("%s",text.c_str());
    engine.print(("GhostRun: "+text+"\n").c_str());
}

void enter(const ghost::topics::Code& code)
{
    room.emplace(code,settings->name(engine.setting("name")),settings->transport());
}

// The console splits "host:port", so join the pieces again.
std::string argumentsFrom(int first)
{
    std::string text;
    for (int i=first;i<engine.argumentCount();++i) text+=engine.argument(i);
    return text;
}

void hostRoom()
{
    ghost::topics::Code code;
    const std::string given=argumentsFrom(1);
    if (!ghost::topics::parseRelay(given.empty() ? settings->relay() : given,code))
    { tell("use gr_host relay.example.com:29571 once, then just gr_host"); return; }
    if (!ghost::lan::invite::random(code.secret.data(),code.secret.size())) { tell("no random numbers"); return; }
    const std::string text=ghost::topics::pack(code);
    settings->remember(code.address+":"+std::to_string(code.port),text);
    enter(code);
    tell(ghost::lan::invite::writeClipboard(text) ? "room created. Its code is on the clipboard: paste it to your friends"
        : "room created, but the clipboard is busy. Use gr_code to copy the code");
}

void joinRoom()
{
    ghost::topics::Code code;
    std::string text;
    if (!ghost::lan::invite::readClipboard(text) || !ghost::topics::unpack(text,code))
    { tell("copy the room code first, then use gr_join. gr_rejoin enters the last room again"); return; }
    settings->remember("",ghost::topics::pack(code));
    enter(code);
    tell("joining");
}

void rejoinRoom()
{
    ghost::topics::Code code;
    if (!ghost::topics::unpack(settings->room(),code)) { tell("no earlier room"); return; }
    enter(code);
    tell("joining the last room");
}

const char* roomStatus()
{
    using State=ghost::topics::Client::State;
    switch (room->state())
    {
        case State::Online: return room->tcp() ? "ONLINE (TCP)" : "ONLINE";
        case State::Full: return "ROOM FULL";
        case State::Unreachable: return "RELAY DOES NOT ANSWER";
        default: return "CONNECTING";
    }
}

std::string raceTime(DWORD t)
{
    char text[32];
    if (t>=3600000) sprintf_s(text,"%lu:%02lu:%02lu.%lu",t/3600000,t/60000%60,t/1000%60,t/100%10);
    else sprintf_s(text,"%lu:%02lu.%lu",t/60000,t/1000%60,t/100%10);
    return text;
}

// "Anna   c2a5  12:34.5   +0.4". The gap compares when you both first reached the
// latest map you share. A minus means you were ahead.
std::string describe(const Runner& r)
{
    std::string text=r.name+"   "+(r.map.empty() ? "-" : r.map);
    if (r.doing==Doing::Finished) text+="  FINISHED "+raceTime(r.time);
    else if (r.lost) text+="  no signal";
    else if (r.doing==Doing::Loading) text+="  loading";
    else if (r.doing==Doing::Running) text+="  "+raceTime(r.time);
    const auto& mine=session->current().arrivals;
    for (auto a=mine.rbegin();a!=mine.rend() && r.doing!=Doing::Idle;++a)
    {
        const auto theirs=r.arrivals.find(a->map);
        if (theirs==r.arrivals.end() || (!a->time && !theirs->second)) continue;
        const int gap=int(a->time)-int(theirs->second);
        char part[32];
        sprintf_s(part,"   %c%.1f",gap<0 ? '-' : '+',abs(gap)/1000.);
        return text+part;
    }
    return text;
}

void addCommands()
{
    engine.addCommand("gr_host",hostRoom);
    engine.addCommand("gr_join",joinRoom);
    engine.addCommand("gr_rejoin",rejoinRoom);
    engine.addCommand("gr_leave",[] { room.reset(); runners.clear(); tell("left the room"); });
    engine.addCommand("gr_code",[] {
        const auto code=settings->room();
        tell(code.empty() ? "no room yet" : ghost::lan::invite::writeClipboard(code) ? "room code copied" : "the clipboard is busy");
    });
    engine.addCommand("gr_name",[] {
        if (engine.argumentCount()>1 && settings->rename(engine.argument(1))) tell("name saved, used from the next room you enter");
        else tell("use gr_name Anna: 1 to 12 letters, digits or spaces, in quotes if it has spaces");
    });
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
        if (!room) return;
        engine.print((std::string("Room: ")+roomStatus()+"\n").c_str());
        for (const auto& r:runners) engine.print((describe(r)+"\n").c_str());
    });
}

void frame()
{
    if (!session) { session.emplace(folder()); settings.emplace(folder()); }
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
    if (const auto news=session->news(); !news.empty()) tell(news);
    Pose ghost;
    if (session->pose(map,ghost)) drawGhost(ownGhost,ghost,f.pose.place,f.clock);
    if (!room) return;
    Local local;
    if (!f.demo) local.map=map;                 // a demo is not where the player is
    local.epoch=session->epoch();
    local.pose=f.pose;
    local.run=session->runNumber();
    local.time=session->time();
    session->current().arrival(map,local.arrived);
    local.doing=session->active() ? Doing::Running : session->finished() ? Doing::Finished : Doing::Idle;
    room->update(local);
    runners=room->runners();
    for (size_t i=0;i<runners.size();++i) if (runners[i].visible) drawGhost(1+i,runners[i].pose,f.pose.place,f.clock);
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
    int width{}, height{}, wide{}, line{};
    engine.screen(width,height);
    int y=height*2/5;
    const auto write=[&](int x,int at,const std::string& text) {
        engine.color(1,.7f,.1f);                // reset by the engine after each line
        engine.text(x,at,text.c_str());
    };
    if (const auto status=session->status(); !status.empty()) write(10,y,status);
    if (!room) return;
    engine.measure("Ay",wide,line);
    y+=line*3/2;
    write(10,y,roomStatus());
    for (const auto& r:runners)
    {
        write(10,y+=line,describe(r));
        Position at{};
        if (!r.visible || !engine.project(r.pose.place+Position{0,0,46},at) || std::abs(at.x)>1 || std::abs(at.y)>1) continue;
        engine.measure(r.name.c_str(),wide,line);
        write(int((1+at.x)*float(width)/2)-wide/2,int((1-at.y)*float(height)/2)-line,r.name);
    }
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
