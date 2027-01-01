#include "core/WindowsApi.h"
#include "Engine.h"
#include "Session.h"
#include "Canvas.h"
#include "Live.h"
#include "Menu.h"
#include "Settings.h"
#include "Version.h"
#include <atomic>
#include <cstdio>
#include <optional>
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")

// Installed as GhostRunHL.asi beside hl.exe. The game's Miles sound library
// loads every .asi file in that folder, so no second injector is needed.
namespace
{
using namespace ghost::hl;
using ghost::Position;
HMODULE self{};
FrameHook::Function originalEntities{}, originalHud{}, originalKeys{};
Engine engine;
FILE* logFile{};
std::atomic<bool> commandsNeeded{true};
std::optional<Session> session;                 // main thread only
std::optional<Settings> settings;
std::optional<Room> room;                       // the others, when online
Menu menu;
Canvas canvas;
std::optional<Routes> routes;
Segment launched;                               // for gr_restart
std::map<std::string,std::string> bestTimes;    // as shown in the menu
std::vector<Runner> runners;                    // as of this frame
bool showHud=true;
// Our part in the last race.
Gate gate;
struct { int64_t race; uint32_t runsBefore; Racing state; DWORD time; Foul foul; } mine{};
struct Notice { std::string title, text; double until; bool own; };
std::vector<Notice> notices;                    // in the middle of the screen for a few seconds
double tableUntil=0;                            // the results, shown after a race
int64_t tableShown=0;                           // the race they were shown for
constexpr double noticeTime=6, tableTime=20;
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

// A file or folder next to the plugin.
std::wstring beside(const wchar_t* name)
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self,path,MAX_PATH);
    return std::wstring(path,size_t(wcsrchr(path,L'\\')+1-path))+name;
}

std::wstring folder()
{
    wchar_t path[MAX_PATH]{};
    // Tests must not write to the player's own runs.
    if (GetEnvironmentVariableW(L"GHOSTRUN_HL_FOLDER",path,MAX_PATH)) return path;
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,path))) return L"";
    return std::wstring(path)+L"\\GhostRun\\Half-Life";
}

std::wstring segmentFolder()
{
    wchar_t path[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"GHOSTRUN_HL_SEGMENTS",path,MAX_PATH)) return path;     // for tests
    return beside(L"GhostRunSegments");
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

// A start that was called off, or a room that was left while holding still.
void leaveRace()
{
    if (gate.on()) { gate.cancel(); session->drop(); }
    mine={};
}

void enter(const ghost::topics::Code& code,const Segment* segment=nullptr,const Advert& advert={})
{
    leaveRace();
    room.emplace(code,settings->name(engine.setting("name")),settings->transport(),segment,advert);
    runners.clear();
}

// Work that could block the game: asking the relay, and deriving keys from passwords.
struct BrowseJob
{
    std::atomic<bool> done{};
    bool answered{};
    std::vector<ghost::topics::Listing> found;
};
struct JoinJob
{
    std::atomic<bool> done{};
    bool opened{};
    ghost::topics::Code code;
};
std::shared_ptr<BrowseJob> browsing;
std::shared_ptr<JoinJob> joining;
struct PackJob
{
    std::atomic<bool> done{};
    std::vector<std::string> said;
};
std::shared_ptr<PackJob> packing;
void makePacks()
{
    if (packing) return;
    packing=std::make_shared<PackJob>();
    tell("making packs, this takes a while");
    std::thread([job=packing] { job->said=Routes::makePacks(segmentFolder()); job->done=true; }).detach();
}
std::vector<ghost::topics::Listing> lobbies;
std::string lobbyNote;

void browseLobbies()
{
    ghost::topics::Code relay;
    if (browsing) return;
    if (!ghost::topics::parseRelay(settings->relay(),relay)) { lobbyNote="check the relay address"; return; }
    browsing=std::make_shared<BrowseJob>();
    lobbyNote="searching";
    std::thread([job=browsing,relay,transport=settings->transport()] {
        job->answered=ghost::topics::browse(relay,transport,listedGame,job->found);
        job->done=true;
    }).detach();
}
void joinLobby(const Ask& ask)
{
    if (joining) return;
    if (size_t(ask.index)>=lobbies.size() || ask.text!=lobbies[size_t(ask.index)].header.name) { menu.say("The list changed. Refresh it."); return; }
    auto job=std::make_shared<JoinJob>();
    if (!ghost::topics::parseRelay(settings->relay(),job->code)) return;
    joining=job;
    std::thread([job,listing=lobbies[size_t(ask.index)],password=ask.password]() mutable {
        job->opened=ghost::topics::protect(listing,job->code.secret,password,false);
        job->done=true;
    }).detach();
}

// The save of a segment. With a hash it must be that very save, whatever it is called here.
bool findSave(const Segment& s,SavePoint& out)
{
    const auto list=routes->get();
    const SavePoint* save=Routes::find(*list,s);
    if (save && (!s.hash || hashSave(*save)==s.hash)) { out=*save; return true; }
    if (!s.hash) return false;
    for (const auto& route:*list) for (const auto& other:route.saves)
        if (other.packed && shortHash(other.sum)==s.hash) { out=other; return true; }
    return false;
}
// Checked again only when something changed.
bool haveSegment(const Segment& s)
{
    static std::shared_ptr<const Routes::List> in;
    static bool have{};
    static uint64_t haveChecked{};
    if (s.newGame()) return true;
    const auto list=routes->get();
    if (haveChecked==s.id() && in==list) return have;
    haveChecked=s.id();
    in=list;
    SavePoint save;
    return have=findSave(s,save);
}
// Copies the save to where the game loads from, always under the same name, so
// nobody's own saves are touched. A translated game uses a second folder.
bool installSave(const Segment& s)
{
    SavePoint save;
    Bytes data;
    if (!findSave(s,save) || !loadSave(save,data) || !safeSave(data)) return false;
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    const std::wstring here(path,size_t(wcsrchr(path,L'\\')+1-path));
    std::string game=engine.gameFolder();
    game=game.substr(game.find_last_of("\\/")+1);
    if (game.empty()) return false;
    bool copied=false;
    WIN32_FIND_DATAW found{};
    const std::wstring wide(game.begin(),game.end());
    const HANDLE search=FindFirstFileW((here+wide+L"*").c_str(),&found);
    if (search==INVALID_HANDLE_VALUE) return false;
    do
    {
        const std::wstring name=found.cFileName;
        if (!(found.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || (name.size()>wide.size() && name[wide.size()]!=L'_')) continue;
        const std::wstring saves=here+name+L"\\SAVE";
        CreateDirectoryW(saves.c_str(),nullptr);
        if (writeFile(saves+L"\\gr_segment.sav",data)) copied=true;
    } while (FindNextFileW(search,&found));
    FindClose(search);
    return copied;
}
// A segment from the picker has no hash yet: reading every save would take long.
bool prepare(Segment& s)
{
    Bytes data;
    if (s.newGame()) return true;
    SavePoint save;
    Digest sum{};
    if (!findSave(s,save) || !loadSave(save,data) || !safeSave(data) || !digest(data.data(),data.size(),sum)) return false;
    s.hash=shortHash(sum);
    return true;
}
bool launch(const Segment& s,bool race=false)
{
    std::string command=settings->startCommand();
    if (!s.newGame())
    {
        if (!installSave(s)) { tell("could not prepare the save for "+s.title()); return false; }
        command="load gr_segment"+Settings::timer();
    }
    launched=s;
    menu.close();
    tableUntil=0;
    tell((race ? "loading the start: " : "GO: ")+s.title()+" ("+command+")");
    session->startAfterLoad({s.key(),s.finish,s.newGame() ? newGameMap : s.map,s.newGame(),race,race});
    engine.run((command+"\n").c_str());
    return true;
}

void createRoom(const ghost::topics::Code& relay,const Segment& segment,const Advert& advert)
{
    ghost::topics::Code code=relay;
    if (!ghost::lan::invite::random(code.secret.data(),code.secret.size())) { tell("no random numbers"); return; }
    const std::string text=ghost::topics::pack(code);
    settings->remember(code.address+":"+std::to_string(code.port),text);
    enter(code,&segment,advert);
    const bool copied=ghost::lan::invite::writeClipboard(text);
    menu.say(copied ? "Created. The room code is on the clipboard." : "Created.");
    tell(copied ? "room created. Its code is on the clipboard: paste it to your friends"
        : "room created, but the clipboard is busy. Use gr_code to copy the code");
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
    createRoom(code,{},{});
}

void joinRoom()
{
    ghost::topics::Code code;
    std::string text;
    if (!ghost::lan::invite::readClipboard(text) || !ghost::topics::unpack(text,code))
    { menu.say("Copy a room code first."); tell("copy the room code first, then use gr_join. gr_rejoin enters the last room again"); return; }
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

const Rule* unfair() { return brokenRule([](const char* name) { return engine.setting(name); }); }
std::string fix(const Rule& r)
{
    char text[80];
    sprintf_s(text,"%s must be %g in a race",r.name,r.value);
    return text;
}

void setReady(bool on)
{
    if (!room) { tell("enter a room first, with gr_host or gr_join"); return; }
    const Segment segment=room->segment();
    if (on && !haveSegment(segment)) { tell("you do not have the save for "+segment.title()+". Put its save pack in GhostRunSegments beside hl.exe"); return; }
    if (const Rule* r=on ? unfair() : nullptr) { menu.say(fix(*r)); tell(fix(*r)); return; }
    if (!room->ready(on)) tell("the relay's clock is not known yet. If this stays, the relay needs the new relay.py");
    else if (on && room->ready()) { menu.say(""); tell("ready. When everyone is, all games load the start and the countdown begins"); }
}

std::string roomStatus(bool inMenu=false)
{
    using State=ghost::topics::Client::State;
    switch (room->state())
    {
        case State::Online:
        {
            size_t here=1, ready=room->ready();
            for (const auto& r:runners) if (!r.lost) { ++here; ready+=r.ready; }
            std::string text=room->tcp() ? "ONLINE (TCP)" : "ONLINE";
            if (room->countdown()>=0) text+="   STARTING";
            else if (gate.held()) text+="   WAITING FOR THE OTHERS";
            else if (room->starting()) text+="   LOADING THE START";
            else if (ready) text+="   "+std::to_string(ready)+" OF "+std::to_string(here)+" READY"+(room->ready() || inMenu ? "" : "   F8 to get ready");
            return text;
        }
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
    if (r.awaited || r.loaded) return text+(r.lost ? "  no signal" : r.loaded ? "  loaded" : "  loading");
    if (r.ready && !r.lost) return text+"  READY";
    if (r.ownRun && (r.doing==Doing::Running || r.doing==Doing::Finished)) text+="  own run";
    if (r.doing==Doing::Finished) text+="  FINISHED "+raceTime(r.time);
    else if (r.lost) text+="  no signal";
    else if (r.doing==Doing::Loading) text+="  loading";
    else if (r.doing==Doing::Running) text+="  "+raceTime(r.time);
    if (r.foul!=Foul::None) return text+"  DOES NOT COUNT: "+describe(r.foul);
    const auto& ours=session->current().arrivals;
    for (auto a=ours.rbegin();a!=ours.rend() && r.doing!=Doing::Idle;++a)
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

std::string ghostChoice()
{
    switch (session->selected())
    {
        case Library::Choice::Automatic: return "best run";
        case Library::Choice::Last: return "last attempt";
        default: return "off";
    }
}
void leaveRoom()
{
    leaveRace();
    room.reset();
    runners.clear();
    tell("left the room");
}
void copyCode()
{
    const auto code=settings->room();
    const char* result=code.empty() ? "no room yet" : ghost::lan::invite::writeClipboard(code) ? "room code copied" : "the clipboard is busy";
    menu.say(result);
    tell(result);
}

MenuView menuView()
{
    MenuView v;
    v.routes=routes->get();
    v.name=settings->name(engine.setting("name")).data();
    v.relay=settings->relay();
    v.haveLastRoom=!settings->room().empty();
    v.ghost=ghostChoice();
    v.hud=showHud ? "on" : "off";
    v.lobbyNote=lobbyNote;
    for (const auto& l:lobbies) v.lobbies.push_back({l.header.name,l.segment,l.players,l.header.locked!=0});
    v.best=[](const Segment& s) {
        const std::string key=s.key();
        const auto known=bestTimes.find(key);
        if (known!=bestTimes.end()) return known->second;
        DWORD time{};
        return bestTimes[key]=session->best(key,time) ? raceTime(time) : "";
    };
    if (!room) return v;
    const Segment segment=room->segment();
    v.inRoom=true;
    v.ready=room->ready();
    v.mayChoose=room->mayChoose();
    v.starting=room->starting();
    v.haveSegment=haveSegment(segment);
    for (const auto& l:room->results().lines()) v.results.push_back({l.place+"   "+l.name,l.result,!l.mine && l.place=="-"});
    v.segment=segment.newGame() ? segment.title() : segment.title()+"   "+segment.route;
    v.status=roomStatus(true);
    v.runners.push_back(v.name+" (you)"+(v.ready ? "  READY" : ""));
    for (const auto& r:runners) v.runners.push_back(describe(r));
    return v;
}

void openMenu()
{
    if (!session) return;
    routes->refresh();
    bestTimes.clear();
    menu.open(menuView());
}

// Nothing may replace the race while it is about to start.
bool mayRun()
{
    if (!gate.on()) return true;
    tell("the race is about to start. gr_unready calls it off");
    return false;
}

// Does what was chosen in the menu. Runs between frames' drawing, not in the key event.
void serveMenu()
{
    const bool before=room.has_value();
    for (Ask& ask:menu.take()) switch (ask.kind)
    {
        case Ask::Create:
        {
            ghost::topics::Code relay;
            if (ghost::topics::parseRelay(settings->relay(),relay))
            {
                if (!prepare(ask.segment)) { menu.say("That save cannot be read."); break; }
                createRoom(relay,ask.segment,ask.listed ? Advert{ask.text,ask.password} : Advert{});
            }
            else menu.say("Check the relay address in Settings.");
            break;
        }
        case Ask::Browse: browseLobbies(); break;
        case Ask::Join: joinLobby(ask); break;
        case Ask::JoinCode: joinRoom(); break;
        case Ask::Rejoin: rejoinRoom(); break;
        case Ask::Leave: leaveRoom(); break;
        case Ask::CopyCode: copyCode(); break;
        case Ask::Ready: if (room) setReady(!room->ready()); break;
        case Ask::Go: if (room) room->startNow(); break;
        case Ask::Choose:
            if (!prepare(ask.segment)) menu.say("That save cannot be read.");
            else if (room && !room->choose(ask.segment)) menu.say("The run cannot be changed now.");
            break;
        case Ask::Practice: if (mayRun()) launch(ask.segment); break;
        case Ask::SetName: menu.say(settings->rename(ask.text) ? "Name saved." : "1 to 12 letters or digits."); break;
        case Ask::SetRelay: menu.say(settings->setRelay(ask.text) ? "Relay saved." : "Write it as address:port."); break;
        case Ask::NextGhost:
            session->select(session->selected()==Library::Choice::Automatic ? Library::Choice::Last :
                session->selected()==Library::Choice::Last ? Library::Choice::Off : Library::Choice::Automatic);
            break;
        case Ask::ToggleHud: showHud=!showHud; break;
    }
    if (packing && packing->done)
    {
        for (const auto& line:packing->said) tell(line);
        packing.reset();
        routes->refresh();
    }
    if (browsing && browsing->done)
    {
        lobbies=std::move(browsing->found);
        lobbyNote=!browsing->answered ? "the relay does not answer" : lobbies.empty() ? "no open lobbies" : "";
        browsing.reset();
    }
    if (joining && joining->done)
    {
        if (joining->opened)
        {
            settings->remember("",ghost::topics::pack(joining->code));
            enter(joining->code);
            menu.say("");
        }
        else menu.say("Wrong password, or the lobby changed.");
        joining.reset();
    }
    if (before!=room.has_value()) menu.roomChanged(menuView());
}

void printResults(const Results& results)
{
    tell("results of "+results.title);
    for (const auto& l:results.lines()) engine.print(("  "+l.place+"   "+l.name+"   "+l.result+"\n").c_str());
}

// Loads the start of a race, holds the player there, and lets go after the countdown.
void startRace(const Frame& f,Break reason)
{
    const int64_t race=room->race();
    if (gate.on() && race!=mine.race) { leaveRace(); notices.push_back({"START CANCELLED","",seconds()+noticeTime,true}); }
    const auto load=[&] {
        mine.runsBefore=session->runNumber();
        if (launch(room->segment(),true)) { gate.load(); mine.state=Racing::Loading; }
        else { gate.cancel(); mine.state=Racing::Out; }
    };
    if (!f.demo && room->takeLoad()) { mine={}; mine.race=race; notices.clear(); load(); return; }
    const int64_t since=mine.race==race ? room->sinceGo() : -1;
    const bool waited=gate.on();
    const bool broke=reason==Break::Start || reason==Break::Map || reason==Break::Load;
    switch (gate.update(session->racing() && session->runNumber()!=mine.runsBefore,broke,
        f.pose.place.x || f.pose.place.y || f.pose.place.z,f.clock,int64_t(f.wall*1000),since>=0))
    {
        case Gate::Do::Pause: engine.run("setpause\n"); break;
        case Gate::Do::Unpause: engine.run("unpause\n"); break;
        case Gate::Do::Reload: tell("too early, loading the start again"); load(); break;
        default: break;
    }
    if (waited && !gate.on() && since>=0)
    {
        session->release(DWORD(since));
        tell("GO");
        if (const auto timer=Settings::timer(); !timer.empty()) engine.run((timer.substr(1)+"\n").c_str());
    }
    if (!mine.race || mine.state==Racing::Finished || mine.state==Racing::Out) return;
    const Foul foul=session->foul();
    if (gate.on()) mine.state=gate.held() ? Racing::Loaded : Racing::Loading;
    else if (!session->racing()) mine.state=Racing::Out;                    // started something else
    else if (session->finished()) { mine.state=Racing::Finished; mine.time=session->time(); }
    else if (!session->active() || foul==Foul::Cheats || foul==Foul::Settings) { mine.state=Racing::Out; mine.foul=foul; }
    else mine.state=Racing::Running;
}

// Says who finished, and shows the table once everyone has.
void showRace()
{
    const double now=seconds();
    for (const auto& line:room->raceNews()) { tell(line); notices.push_back({"",line,now+noticeTime,false}); }
    const Results results=room->results();
    if (!results.over() || results.race==tableShown || results.race!=mine.race) return;
    tableShown=results.race;
    printResults(results);
    if (session->active()) notices.push_back({"","Race over. gr_results shows the times.",now+noticeTime,false});
    else tableUntil=now+tableTime;
}

void addCommands()
{
    engine.addCommand("gr_host",hostRoom);
    engine.addCommand("gr_join",joinRoom);
    engine.addCommand("gr_rejoin",rejoinRoom);
    engine.addCommand("gr_leave",leaveRoom);
    engine.addCommand("gr_ready",[] { setReady(true); });
    engine.addCommand("gr_unready",[] { setReady(false); });
    engine.addCommand("gr_go",[] { if (room) room->startNow(); });
    engine.addCommand("gr_startcmd",[] {
        if (engine.argumentCount()>1 && !settings->setStartCommand(engine.argument(1))) tell("that command is too long");
        else tell("the countdown ends with: "+settings->startCommand());
    });
    engine.addCommand("gr_code",copyCode);
    engine.addCommand("gr_menu",[] { if (menu.isOpen()) menu.close(); else openMenu(); });
    engine.addCommand("gr_makepacks",makePacks);
    engine.addCommand("gr_restart",[] { if (mayRun()) launch(launched); });
    engine.addCommand("gr_results",[] {
        const Results results=room ? room->results() : Results{};
        if (results.entries.empty()) { tell("no race has started in this room yet"); return; }
        tableUntil=tableUntil>seconds() ? 0 : seconds()+tableTime;
        printResults(results);
    });
    engine.addCommand("gr_name",[] {
        if (engine.argumentCount()>1 && settings->rename(engine.argument(1))) tell("name saved, used from the next room you enter");
        else tell("use gr_name Anna: 1 to 12 letters, digits or spaces, in quotes if it has spaces");
    });
    engine.addCommand("gr_start",[] { if (mayRun()) session->start(); });
    engine.addCommand("gr_stop",[] { if (mayRun()) session->stop(); });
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
        engine.print(("Room: "+roomStatus()+"\n").c_str());
        for (const auto& r:runners) engine.print((describe(r)+"\n").c_str());
    });
}

void frame()
{
    if (!session) { session.emplace(folder()); settings.emplace(folder()); routes.emplace(segmentFolder()); routes->refresh(); }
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
    const Rule* broken=unfair();
    if (broken) f.foul=broken==rules ? Foul::Cheats : Foul::Settings;
    const bool ran=session->active();
    const Break reason=session->update(f);
    if (ran && session->finished()) notices.push_back({"FINISHED   "+exactTime(session->time()),"",seconds()+noticeTime,true});
    if (reason!=Break::None)
        say("epoch %u %s: %s clock %.3f run %.3f at %.1f %.1f %.1f",session->epoch(),name(reason),map,f.clock,
            session->time()/1000.,f.pose.place.x,f.pose.place.y,f.pose.place.z);
    if (const auto news=session->news(); !news.empty()) { bestTimes.clear(); tell(news); }
    // BXT stops its timer by itself only at the end of the game.
    if (session->takeSegmentDone() && GetModuleHandleW(L"BunnymodXT.dll")) engine.run("bxt_timer_stop\n");
    serveMenu();
    Pose ghost;
    if (session->pose(map,ghost)) drawGhost(ownGhost,ghost,f.pose.place,f.clock);
    if (!room)
    {
        // Let go of a game that was held when the room was left.
        if (gate.update(true,false,true,f.clock,int64_t(f.wall*1000),true)==Gate::Do::Unpause) engine.run("unpause\n");
        return;
    }
    if (const int64_t left=room->countdown(); broken && room->ready() && (left<0 || left>RaceStart::unreadyLocked))
    {
        room->ready(false);
        if (!room->ready()) { menu.say(fix(*broken)); tell("no longer ready: "+fix(*broken)); }
    }
    if (const auto news=room->news(); !news.empty()) { menu.say(news); tell(news); }
    startRace(f,reason);
    Local local;
    if (!f.demo) local.map=map;                 // a demo is not where the player is
    local.epoch=session->epoch();
    local.pose=f.pose;
    local.run=session->runNumber();
    local.time=session->time();
    session->current().arrival(map,local.arrived);
    local.doing=session->active() ? Doing::Running : session->finished() ? Doing::Finished : Doing::Idle;
    local.foul=session->foul();
    local.racing=session->racing();
    local.race=mine.race;
    local.state=mine.state;
    local.raceTime=mine.time;
    local.raceFoul=mine.foul;
    room->update(local);
    showRace();
    runners=room->runners();
    for (size_t i=0;i<runners.size();++i) if (runners[i].visible) drawGhost(1+i,runners[i].pose,f.pose.place,f.clock);
}

void createEntities()
{
    originalEntities();
    frame();
}

// A large digit made of bars, readable without looking away from the crosshair.
void drawDigit(int digit,int x,int y,int size)
{
    constexpr BYTE shapes[]={0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
    const int bar=size/6, half=size/2;
    const int parts[7][4]={{0,0,half,bar},{half-bar,0,bar,half},{half-bar,half,bar,half},{0,size-bar,half,bar},
        {0,half,bar,half},{0,0,bar,half},{0,half-bar/2,half,bar}};
    for (int i=0;i<7;++i)
        if (shapes[digit]>>i&1) engine.fill(x-half/2+parts[i][0],y+parts[i][1],parts[i][2],parts[i][3],255,180,25,255);
}

void drawMenu(int width,int height)
{
    if (!canvas.begin(width,height)) return;
    const MenuView v=menuView();
    const MenuScreen s=menu.screen(v);
    constexpr Canvas::Color orange{1,.63f,.08f,1}, white{.93f,.93f,.9f,1}, gray{.55f,.55f,.52f,1}, dark{.04f,.05f,.05f,.88f},
        edge{1,.63f,.08f,.9f}, chosen{1,.63f,.08f,.22f};
    const int line=canvas.line(), step=line*5/4, pad=line*3/4;
    const int w=(std::min)(width*9/10,line*34), x=width/16, rows=(std::max)(Menu::visible,int(s.rows.size()+s.side.size())+2);
    const int h=pad*2+step*(rows+4), y=(std::max)(0,(height-h)/2);
    canvas.box(x,y,w,h,dark);
    canvas.box(x,y,(std::max)(2,line/8),h,edge);
    int at=y+pad;
    canvas.text(x+pad*2,at,canvas.fit(s.title,w-pad*4),orange);
    at+=step;
    if (s.above) canvas.text(x+pad*2,at,std::to_string(s.above)+" more above",gray);
    at+=step;
    for (size_t i=0;i<s.rows.size();++i,at+=step)
    {
        const auto& r=s.rows[i];
        const bool here=int(i)==s.selected;
        if (here) canvas.box(x+pad,at-line/8,w-pad*2,step,chosen);
        const auto color=r.dim ? gray : here ? orange : white;
        const int value=canvas.measure(r.value);
        canvas.text(x+w-pad*2-value,at,r.value,r.dim ? gray : white);
        canvas.text(x+pad*2,at,canvas.fit(r.label,w-pad*5-value),color);
    }
    if (s.below) canvas.text(x+pad*2,at,std::to_string(s.below)+" more below",gray);
    canvas.text(x+pad*2,y+h-pad-line,canvas.fit(s.notice.empty() ? s.hint : s.notice,w-pad*4),s.notice.empty() ? gray : orange);
    if (!s.side.empty())
    {
        at+=step;
        canvas.text(x+pad*2,at,"Runners",orange);
        for (const auto& runner:s.side) canvas.text(x+pad*2,at+=step,canvas.fit(runner,w-pad*4),white);
    }
    canvas.end();
}

constexpr Canvas::Color titleColor{1,.63f,.08f,1}, textColor{.93f,.93f,.9f,1}, grayColor{.55f,.55f,.52f,1}, panelColor{.04f,.05f,.05f,.8f};

// Without OpenGL there are no panels, so the engine writes plain lines.
void plainLine(int width,int& y,const std::string& text)
{
    int wide{}, line{};
    engine.measure(text.c_str(),wide,line);
    engine.color(1,.7f,.1f);
    engine.text((width-wide)/2,y,text.c_str());
    y+=line*5/4;
}

void drawResults(int width,int height)
{
    const Results results=room->results();
    const auto lines=results.lines();
    if (!canvas.begin(width,height))
    {
        int y=height/4;
        plainLine(width,y,"RESULTS   "+results.title);
        for (const auto& l:lines) plainLine(width,y,l.place+"   "+l.name+"   "+l.result);
        return;
    }
    const int line=canvas.line(), step=line*5/4, pad=line*3/4, w=(std::min)(width*9/10,line*24), x=(width-w)/2, y=height/4;
    canvas.box(x,y,w,pad*2+step*int(lines.size()+3),panelColor);
    canvas.box(x,y,w,(std::max)(2,line/8),titleColor);
    int at=y+pad;
    canvas.text(x+pad,at,"Results",titleColor);
    const std::string run=canvas.fit(results.title,w-pad*3-canvas.measure("Results"));
    canvas.text(x+w-pad-canvas.measure(run),at,run,grayColor);
    at+=step*3/2;
    for (const auto& l:lines)
    {
        if (l.mine) canvas.box(x+pad/2,at-line/8,w-pad,step,{1,.63f,.08f,.22f});
        const auto color=l.place=="-" ? grayColor : textColor;
        canvas.text(x+pad,at,l.place,l.place=="1st" ? titleColor : color);
        canvas.text(x+pad+line*2,at,l.name,color);
        canvas.text(x+w-pad-canvas.measure(l.result),at,l.result,color);
        at+=step;
    }
    canvas.text(x+pad,at+step/2,canvas.fit("The menu keeps them: F8, then Results",w-pad*2),grayColor);
    canvas.end();
}

// Who finished, and what everyone is waiting for.
void drawNotices(int width,int height)
{
    std::vector<Notice> show;
    if (gate.held() && room && room->countdown()<0)
    {
        std::string names;
        for (const auto& r:runners) if (r.awaited && !r.lost) names+=(names.empty() ? "" : ", ")+r.name;
        show.push_back({"LOADED",names.empty() ? "Get ready" : "Waiting for "+names,0,true});
    }
    for (Notice n:notices)
    {
        if (n.own && n.text.empty() && room && session->racing() && session->finished()) n.text=room->results().standing();
        show.push_back(std::move(n));
    }
    if (show.empty()) return;
    int y=height*3/10;                          // below the countdown
    if (!canvas.begin(width,height))
    {
        for (const auto& n:show) for (const auto& text:{n.title,n.text}) if (!text.empty()) plainLine(width,y,text);
        return;
    }
    const int line=canvas.line(), step=line*5/4, pad=line/2;
    for (const auto& n:show)
    {
        const int w=(std::max)(canvas.measure(n.title),canvas.measure(n.text))+pad*4, x=(width-w)/2;
        const int h=step*(int(!n.title.empty())+int(!n.text.empty()))+pad;
        canvas.box(x,y,w,h,panelColor);
        int at=y+pad/2+line/8;
        if (!n.title.empty()) { canvas.text((width-canvas.measure(n.title))/2,at,n.title,titleColor); at+=step; }
        canvas.text((width-canvas.measure(n.text))/2,at,n.text,textColor);
        y+=h+pad;
    }
    canvas.end();
}

// The viewport's KeyInput is a member function too. Zero means the key was used.
int __fastcall keyInput(void* viewport,void*,int down,int key,const char* binding)
{
    if (session)
    {
        const bool was=menu.isOpen();
        // One click can arrive as two. The second would select on the page just opened.
        static ULONGLONG clicked=0;
        if (was && down && (key==Menu::Mouse1 || key==Menu::Mouse2))
        {
            const ULONGLONG now=GetTickCount64(), before=clicked;
            clicked=now;
            if (now-before<200) return 0;
        }
        if (menu.key(key,down!=0,was ? menuView() : MenuView{},[] {
                std::string text;
                ghost::lan::invite::readClipboard(text);
                return text; })) return 0;
        // F8 unless the player uses it for something else. gr_menu always works.
        if (!was && down && key==Menu::F8 && (!binding || !*binding)) { openMenu(); return 0; }
    }
    return reinterpret_cast<int(__thiscall*)(void*,int,int,const char*)>(originalKeys)(viewport,down,key,binding);
}

// CHud::Redraw is a member function: its object arrives in ecx.
void __fastcall redraw(void* hud,void*,float time,int intermission)
{
    reinterpret_cast<void(__thiscall*)(void*,float,int)>(originalHud)(hud,time,intermission);
    if (!session) return;
    int width{}, height{}, wide{}, line{};
    engine.screen(width,height);
    const bool open=menu.isOpen();
    if (open) drawMenu(width,height);
    if (const int64_t left=room ? room->countdown() : -1; left>=0)     // above the menu when it is open
        drawDigit(int((std::min)(int64_t(9),(left+999)/1000)),width/2,open ? height/60 : height/6,open ? height/14 : height/8);
    const double now=seconds();
    notices.erase(std::remove_if(notices.begin(),notices.end(),[&](const Notice& n) { return n.until<=now; }),notices.end());
    if (open) { tableUntil=0; return; }
    const bool table=room && now<tableUntil;
    if (table) drawResults(width,height);
    if (!showHud) return;
    if (!table) drawNotices(width,height);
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
    GetEnvironmentVariableW(L"GHOSTRUN_HL_LOG",path,MAX_PATH);      // for tests with several games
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
            if (FrameHook::install(FrameHook::find(client,FrameHook::keys),
                reinterpret_cast<FrameHook::Function>(keyInput),originalKeys)) say("key hook installed");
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
