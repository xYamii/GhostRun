#pragma once
#include "Lobby.h"
#include "Overlay.h"
#include "Invite.h"
#include "Radar.h"
#include "Menu.h"
#include "Results.h"
#include <memory>
#include <thread>

namespace ghost::lan
{
// Vehicle geometry comes from a local car of that model, or from the model
// itself: a valid vehicle id (400-611) is loaded in the background like the
// game's own traffic, and only its template is read. A peer can never select
// an address or cause a game entity to be constructed.
inline bool modelTablesKnown()
{
    // The game's own reads of the streaming states and model infos, as in
    // 1.0 US. A limit adjuster that moved the tables changes these bytes.
    static const BYTE states[]={0x80,0x3C,0x95,0xD0,0x4C,0x8E,0x00,0x01};
    static const BYTE infos[]={0x8B,0x1C,0xB5,0xC8,0xB0,0xA9,0x00};
    static const BYTE request[]={0x53,0x8B,0x5C,0x24,0x0C,0x55,0x8B,0x6C,0x24,0x0C};
    BYTE a[sizeof(states)]{}, b[sizeof(infos)]{}, c[sizeof(request)]{};
    return readAt(0x47EFFF,0,a) && !memcmp(a,states,sizeof(a)) &&
        readAt(0x4089CF,0,b) && !memcmp(b,infos,sizeof(b)) &&
        readAt(0x4087E0,0,c) && !memcmp(c,request,sizeof(c));
}
inline uintptr_t localCar(WORD model, Sample& car)
{
    struct Pool { uintptr_t objects, flags; int size; };
    uintptr_t pool{};
    Pool p{};
    if (model<400 || model>611 || !readAt(0xB74494,0,pool) || !readAt(pool,0,p) ||
        p.size<1 || p.size>1024 || p.objects<0x10000 || p.objects>UINTPTR_MAX-1024*0xA18)
        return 0;
    BYTE flags[1024]{};
    SIZE_T bytes{};
    if (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(p.flags),
        flags,p.size,&bytes) || bytes!=SIZE_T(p.size))
        return 0;
    for (int i=0;i<p.size;++i)
    {
        if (flags[i]&0x80) continue;
        const uintptr_t entity=p.objects+0xA18*i;
        WORD id{};
        BYTE type{};
        if (readAt(entity,0x22,id) && id==model && readAt(entity,0x36,type) &&
            (type&7)==2 && readPose(entity,car))
        {
            car.riding=true;
            return entity;
        }
    }
    return 0;
}

// Connecting reads the room file on a worker thread: looking up a relay's DNS name
// can take seconds, and the game must keep running meanwhile. The thread
// only fills this job; the game thread opens the connection afterwards.
struct ConfigJob
{
    std::wstring path;
    Config cfg{};
    bool ok{};
    volatile LONG done{};
    ConfigJob()=default;
    ConfigJob(const ConfigJob&)=delete;
    ~ConfigJob() { SecureZeroMemory(&cfg,sizeof(cfg)); }
    bool finished() { return InterlockedCompareExchange(&done,0,0)!=0; }
    // Starts the load. A cancelled job is simply dropped: the thread keeps
    // its own reference and frees the job when it ends.
    static std::shared_ptr<ConfigJob> start(const wchar_t* path)
    {
        auto job=std::make_shared<ConfigJob>();
        job->path=path;
        std::thread([job] {
            job->ok=load(job->path.c_str(),job->cfg);
            InterlockedExchange(&job->done,1);
        }).detach();
        return job;
    }
};

// Remote players' models and tags are drawn within this many metres,
// about GTA's own draw distance for cars. Radar arrows have no limit.
constexpr float drawRange=300;

class Live
{
    Session net;
    Lobby lobby;
    MissionTracker tracker;
    Mirror mirror;
    Models cache;
    State outgoing{};
    bool haveState{}, failed{};
    DWORD scan{}, noticeAt{};
    const char* notice{};
    const char* copyStatus{};
    DWORD copyAt{};
    StartGrid grid;
    SplitLog splits;
    RunnerNames names{};
    bool loadingWeapons{};
    // The viewer's own door into the current interior (see doorOf).
    WORD viewerDoor{};
    // Connecting dropped a custom save. Block a checkpoint-free ready until the
    // user reapplies a segment or toggles the connection again.
    bool dropped{};
    char status[80]{};
    // Other players for the radar, refreshed every frame while online.
    radar::Markers markers;
    // This player's name from GhostRunSA.ini, sent with every update.
    RunnerName me{};
    DWORD joinStarted{};
    char noticeText[64]{};
    mutable char downloadLine[48]{};
    // GhostRunLAN.ini and GhostRunRoomCode.txt exist (checked once a second).
    bool roomFile{}, roomCode{};
    DWORD filesCheckedAt{};
    static bool beside(HMODULE self,const wchar_t* name,wchar_t (&file)[MAX_PATH])
    {
        const auto n=GetModuleFileNameW(self,file,MAX_PATH);
        auto slash=n && n<MAX_PATH ? wcsrchr(file,L'\\') : nullptr;
        return slash && !wcscpy_s(slash+1,MAX_PATH-size_t(slash-file)-1,name);
    }
    // A room member's packets are genuine but their Windows clock differs
    // by more than 10 s, so they are refused. Name the fix.
    void clockWarning(DWORD now,char* line)
    {
        const int off=net.clockSkew(now);
        char text[64];
        sprintf_s(text,"CLOCKS DIFFER BY %d S: SYNC WINDOWS TIME",off<0 ? -off : off);
        if (line) strcpy_s(line,80,text);
        else say(now,text);
    }
    void say(DWORD now,const char* text)
    {
        strcpy_s(noticeText,text);
        notice=noticeText;
        noticeAt=now;
    }
    // Join: save the copied room code, then connect. Create: make a new
    // room and copy its code. The host's own code on the clipboard never makes the host
    // a guest of its own room.
    template<class Clipboard>
    bool rooms(HMODULE self,DWORD now,bool create,const std::string* pasted=nullptr)
    {
        if (net.online() || pending) { say(now,"Leave the room first."); return false; }
        wchar_t lanFile[MAX_PATH]{}, settingsFile[MAX_PATH]{}, codeFile[MAX_PATH]{};
        if (!beside(self,L"GhostRunLAN.ini",lanFile) || !beside(self,L"GhostRunSA.ini",settingsFile) ||
            !beside(self,L"GhostRunRoomCode.txt",codeFile)) { say(now,"Plugin folder path too long."); return false; }
        filesCheckedAt=0;
        if (!create)
        {
            std::string clip, own;
            invite::Invite code{}, mine{};
            if ((!pasted && !Clipboard::read(clip)) || !invite::unpack(pasted ? *pasted : clip,code))
            {
                say(now,"Copy a room code first, then choose Join.");
                return false;
            }
            const bool same=invite::readFile(codeFile,own) && invite::unpack(own,mine) && mine.secret==code.secret;
            SecureZeroMemory(&mine.secret,sizeof(mine.secret));
            if (same)
            {
                SecureZeroMemory(&code.secret,sizeof(code.secret));
                say(now,"That is your own room. Choose Reconnect.");
                return false;
            }
            const bool saved=invite::writeFile(lanFile,invite::guestConfig(code));
            SecureZeroMemory(&code.secret,sizeof(code.secret));
            if (!saved) say(now,"Could not save the room code.");
            return saved;
        }
        invite::Room room;
        const char* error="";
        if (!invite::create(invite::loadSettings(settingsFile),room,error)) { say(now,error); return false; }
        if (!invite::writeFile(lanFile,room.hostConfig) ||
            !invite::writeFile(codeFile,"Room code: "+room.code+"\r\n"))
        {
            say(now,"Could not write the room files.");
            return false;
        }
        say(now,Clipboard::write(room.code) ? "Room code copied. Paste it to your friends." :
            "Room ready. Code in GhostRunRoomCode.txt");
        return true;
    }
    template<class Clipboard>
    bool copyCode(HMODULE self,DWORD now)
    {
        wchar_t codeFile[MAX_PATH]{};
        std::string text;
        invite::Invite code{};
        if (!beside(self,L"GhostRunRoomCode.txt",codeFile) || !invite::readFile(codeFile,text) ||
            !invite::unpack(text,code))
        {
            say(now,"No room code found.");
            return false;
        }
        std::string value=invite::pack(code);
        SecureZeroMemory(&code.secret,sizeof(code.secret));
        const bool ok=Clipboard::write(value);
        say(now,ok ? "Room code copied." : "Could not copy the room code.");
        SecureZeroMemory(value.data(),value.size());
        SecureZeroMemory(text.data(),text.size());
        return ok;
    }
    void checkFiles(HMODULE self,DWORD now)
    {
        if (filesCheckedAt && now-filesCheckedAt<1000) return;
        filesCheckedAt=now|1;
        wchar_t file[MAX_PATH]{};
        roomFile=beside(self,L"GhostRunLAN.ini",file) && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES;
        roomCode=beside(self,L"GhostRunRoomCode.txt",file) && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES;
    }
    std::shared_ptr<ConfigJob> pending;
    RelayConfig::Transport pendingTransport=RelayConfig::automatic;
    DWORD pendingSince{};
    // The game thread finishes what the worker loaded.
    void finishConnect()
    {
        auto& cfg=pending->cfg;
        failed=!pending->ok;
        // The player's own choice wins over the room file.
        if (!failed && pendingTransport!=RelayConfig::automatic) cfg.relay.transport=pendingTransport;
        failed=failed || !net.open(cfg);
        if (!failed) names=cfg.names;
        pending.reset();
    }
    void toggle(HMODULE self)
    {
        if (pending)
        {
            // Cancel while connecting drops the lookup.
            pending.reset();
            failed=false;
            return;
        }
        failed=false;
        // A custom save is published for one connection only. Never
        // share an offline selection when connecting to a new room.
        dropped=!net.online() && menu.selected.source;
        if (menu.selected.source || menu.draft.source) menu={};
        net.transfer={};
        lobby={};
        tracker={};
        if (!net.online()) { feed={}; splits={}; }
        gate={}; grid={}; notice=nullptr; loadingWeapons=false;
        names={};
        if (net.online())
        {
            mirror.close();
            net.close();
            cache.reset();
            outgoing={};
            haveState=false;
            return;
        }
        wchar_t file[MAX_PATH]{}, settings[MAX_PATH]{};
        if (!beside(self,L"GhostRunLAN.ini",file) || !beside(self,L"GhostRunSA.ini",settings))
        { failed=true; return; }
        const auto player=invite::loadSettings(settings);
        me=player.name;
        if (GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND)
        {
            failed=!mirror.open(net);
            return;
        }
        try
        {
            pending=ConfigJob::start(file);
            pendingTransport=player.transport;
            pendingSince=GetTickCount();
        }
        catch (...)
        {
            pending.reset();
            failed=true;
        }
    }

    void capture(uintptr_t entity, Sample actor)
    {
        outgoing={};
        outgoing.actor=encode(actor);
        if (actor.area) outgoing.door=doorOf(entity);
        Sample target{};
        if (entryTarget(entity,actor,target))
        {
            outgoing.entering=1;
            outgoing.target=encode(target);
        }
        if (!actor.riding)
        {
            cache.capture(entity,actor);
            const Transform *a{}, *b{};
            const auto* mesh=cache.resolve(actor,a,b);
            if (mesh && a && mesh->bind.size()<=maxBones)
            {
                outgoing.count=BYTE(mesh->bind.size());
                for (unsigned i=0;i<outgoing.count;++i)
                    if (!packBone(a[i],outgoing.bones[i])) outgoing.count=0;
            }
        }
        haveState=valid(outgoing);
    }

    // Per vehicle model: when it was last requested (0: never).
    DWORD requested[212]{};
    int tablesKnown=-1;
    unsigned modelMesh(WORD model, DWORD now)
    {
        if (model<400 || model>611) return 0;
        if (tablesKnown<0) tablesKnown=modelTablesKnown() ? 1 : 0;
        if (!tablesKnown) return 0;
        BYTE state{};
        uintptr_t info{}, clump{};
        if (!readAt(0x8E4CD0,model*0x14u,state)) return 0;
        if (state==1)
            return readAt(0xA9B0C8,model*4u,info) && readAt(info,0x1C,clump) && clump ?
                cache.captureModel(clump,model) : 0;
        auto& last=requested[model-400];
        if (!last || now-last>=2000)
        {
            // CStreaming::RequestModel(model, 0): an ordinary background load
            // the streamer may drop again once the mesh has been copied.
            reinterpret_cast<void(__cdecl*)(int,int)>(0x4087E0)(model,0);
            last=now|1;
        }
        return 0;
    }
    void prepare(Sample& s, const Track& peer, DWORD now, bool native)
    {
        if (s.riding)
        {
            s.mesh=cache.findMesh(true,s.model,0);
            if (!s.mesh && !native && now-scan>=300)
            {
                scan=now;
                Sample car{};
                if (auto local=localCar(s.model,car))
                {
                    cache.capture(local,car);
                    s.mesh=car.mesh;
                }
                if (!s.mesh) s.mesh=modelMesh(s.model,now);
            }
            return;
        }
        const unsigned count=peer.current.count;
        if (!count) return;
        s.mesh=cache.findMesh(false,s.model,count);
        if (!s.mesh) return;
        Transform pose[maxBones];
        for (unsigned i=0;i<count;++i)
            pose[i]=unpackBone(peer.current.bones[i]);
        s.palette=cache.storePose(pose,count);
        const float fraction=peer.fraction(now);
        if (fraction<1 && count==peer.previous.count && peer.previous.actor.area==s.area)
        {
            for (unsigned i=0;i<count;++i)
                pose[i]=unpackBone(peer.previous.bones[i]);
            s.nextPalette=s.palette;
            s.palette=cache.storePose(pose,count);
            s.blend=fraction;
        }
    }
public:
    Board standings;
    SegmentMenu menu;
    FinishFeed feed;
    StartGate gate;
    bool hooksReady{},loadHook{};
    template<class Clipboard=invite::Clipboard>
    void titleFrame(HMODULE self,DWORD now,TitleMenu& t,TitleMenu::Action action) noexcept
    {
        try
        {
            if (action==TitleMenu::Paste)
            {
                t.clearCode();
                invite::Invite parsed{};
                if (!Clipboard::read(t.code) || !invite::unpack(t.code,parsed))
                {
                    t.clearCode();
                    strcpy_s(t.status,"Copy a valid room code first.");
                }
                else { t.status[0]=0; t.row=1; }
                SecureZeroMemory(&parsed.secret,sizeof(parsed.secret));
            }
            if (action==TitleMenu::Create || action==TitleMenu::Connect)
            {
                const bool create=action==TitleMenu::Create;
                if (rooms<Clipboard>(self,now,create,&t.code))
                {
                    t.beginConnection(now);
                    toggle(self);
                }
                else if (notice) strcpy_s(t.status,notice);
            }
            if (action==TitleMenu::Leave)
            {
                if (pending || net.online()) toggle(self);
                t.show(TitleMenu::Home);
            }
            if (pending && pending->finished()) finishConnect();
            if (net.online()) net.poll(now);
            const bool wasBusy=t.busy;
            t.busy=bool(pending) || net.joining();
            t.connected=net.online() && !t.busy;
            const bool host=t.connected && net.slot==0;
            if (!t.waiting && (host!=t.host || wasBusy!=t.busy)) t.row=0;
            t.host=host;
            t.players=0;
            if (!net.joining()) joinStarted=0;
            else if (!joinStarted) joinStarted=now;
            if (t.deferLobby(now)) return;
            if (t.busy)
            {
                strcpy_s(t.status,net.joining() && net.relayQuiet(now) ? "Relay not answering" :
                    joinStarted && now-joinStarted>=10000 ? "No answer. Is the host online?" : "Connecting...");
            }
            else if (!t.connected && (t.page==TitleMenu::Room || t.page==TitleMenu::Players))
            {
                t.show(TitleMenu::Home);
                strcpy_s(t.status,"Connection failed. Check room and relay.");
            }
            if (!t.connected) return;
            if (action==TitleMenu::Copy && host)
            {
                copyCode<Clipboard>(self,now);
                strcpy_s(t.status,notice);
            }
            else if (net.clockSkew(now)) strcpy_s(t.status,"Clocks differ. Sync Windows time.");
            else if (net.relayQuiet(now)) strcpy_s(t.status,"Relay not answering");
            else if (!host && !net.tracks[0].active(now) && now-t.requestedAt>=300)
                strcpy_s(t.status,"Waiting for host...");
            else if (!host || now-noticeAt>=5000 || !notice || strcmp(t.status,notice)) t.status[0]=0;
            // Protocol 16 requires a valid pose even before a world exists.
            // Keep it outside the playable map and never advertise readiness.
            State idle{};
            idle.actor.position.z=19000.f;
            idle.actor.right.x=idle.actor.forward.y=idle.actor.up.z=1.f;
            idle.holding=1;
            idle.name=me;
            net.sendState(now,idle);
            RunnerNames roster=names;
            for (int i=0;i<capacity;++i)
            {
                if (i!=net.slot && !net.tracks[i].active(now)) continue;
                const auto& runner=i==net.slot ? me : net.tracks[i].current.name;
                if (runner[0]) roster[i]=runner;
            }
            uniqueNames(roster);
            for (int i=0;i<capacity;++i)
            {
                if (i!=net.slot && !net.tracks[i].active(now)) continue;
                char label[16]{};
                runnerLabel(roster,i,label);
                // GTA interprets tildes as font commands, including in names.
                for (auto& ch:label) if (ch=='~') ch='-';
                sprintf_s(t.roster[t.players++],"%s%s%s",label,i ? "" : " (host)",i==net.slot ? " (you)" : "");
            }
        }
        catch (...) { t.clearCode(); strcpy_s(t.status,"Room operation failed."); }
    }
    bool blockingMovement() const { return net.online() && grid.pending(); }
    bool frozen(DWORD now)
    {
        if (grid.expired(now))
        {
            grid={};
            gate={};
            lobby.withdraw(net.slot);
            notice=loadingWeapons ? "Weapon load timed out. Reload slot 8." :
                "Start timed out. Reload slot 8.";
            loadingWeapons=false;
            noticeAt=now;
        }
        return grid.held() || gate.frozen(now);
    }
    void restarting()
    {
        grid={};
        gate={};
        loadingWeapons=false;
        notice=nullptr;
        lobby.withdraw(net.slot);
        haveState=false;
        tracker={};
        menu.visible=false;
    }
    bool expectsLoad() const
    {
        return loadHook && !lobby.active() && menu.confirmed && menu.selected.first &&
            (net.online() || menu.selected.settings.custom());
    }
    void loaded(DWORD now,bool matched)
    {
        if (!expectsLoad()) return;
        if (matched) grid.begin(now,menu.selected);
        else
        {
            notice="Load did not match the selected slot 8.";
            noticeAt=now;
        }
    }
    bool needsApproval() const { return menu.selected.settings.custom() && !menu.confirmed; }

    // Escape can suppress Render2dStuff. Keep the last live pose and split,
    // but advance the host clock even when GTA's simulation is paused.
    void pausedFrame(DWORD now)
    {
        if (!net.online() || !haveState || !lobby.inRace()) return;
        net.poll(now);
        if (!net.due(now)) return;
        if (!net.slot) outgoing.control.elapsed=lobby.elapsedAt(now);
        outgoing.holding=1;
        net.sendState(now,outgoing);
        mirror.frame(now,outgoing);
    }

    const char* raceLabel() const
    {
        if (notice) return notice;
        if (grid.pending() && loadingWeapons) return "Loading starting weapons";
        if (!net.online()) return nullptr;
        if (!hooksReady) return "Countdown unavailable: hook conflict";
        if (dropped) return "Custom save cleared. Share it again in F4.";
        if (!lobby.active() && menu.autoApply && menu.downloaded>=0 && menu.downloaded<100)
        {
            sprintf_s(downloadLine,"Downloading host's save  %d%%",menu.downloaded);
            return downloadLine;
        }
        if (menu.mismatch) return "Route mismatch. Match host ASI and pack.";
        if (!lobby.active() && menu.selected.first)
        {
            if (!loadHook) return "Save hook unavailable";
            if (!menu.confirmed) return menu.selected.source ?
                (net.slot>0 ? "Host shared a save: F4 > Download host's save" : "F4 > Share my save + prepare slot 8") :
                "F4 > Prepare slot 8";
            if (grid.pending()) return "Waiting for the fade to clear";
            if (!grid.held()) return "Load slot 8 in GTA, then F9";
        }
        if (!lobby.active() && needsApproval()) return "F4 > Prepare slot 8 to accept the settings";
        if (gate.failed) return net.slot ? "Start missed. Wait for host reset." :
            "Start missed. Reset the race in F4.";
        return standings.finish[0] ? standings.finish : lobby.label();
    }
    const char* label() const { return status; }
    MenuContext context(const Replay& replay,bool hud,bool details) const
    {
        MenuContext c{};
        c.link=pending || net.joining() ? MenuContext::Connecting :
            net.online() ? MenuContext::Online : MenuContext::Offline;
        c.host=net.slot==0;
        c.roomFile=roomFile;
        c.roomCode=roomCode;
        c.copyStatus=copyStatus;
        c.racing=lobby.active();
        c.running=lobby.inRace();
        c.ready=lobby.isReady();
        c.canReady=hooksReady && !dropped && !menu.mismatch && !needsApproval() &&
            (!menu.selected.first || grid.held());
        c.canStart=lobby.startable();
        if (c.running && c.ready && !gate.failed && menu.selected.first)
        {
            const Route route(menu.selected);
            const auto p=tracker.current();
            c.finishable=!p.manual && ((!route.autoFinish && p.completed==route.count) ||
                (route.activity==RaceWin && !p.completed));
        }
        const auto& sel=menu.selected;
        c.canPrepare=sel.first && !lobby.active() && !menu.mismatch;
        c.download=net.online() && net.slot>0 && sel.source;
        c.sharing=net.online() && net.slot==0 && sel.source;
        c.prepared=menu.confirmed;
        if (c.canPrepare && menu.result!=saves::Result::None && menu.result!=saves::Result::Loaded &&
            menu.draft==sel) c.prepareError=menu.message();
        c.progress=menu.downloaded;
        c.results=feed.results;
        c.resultsShown=feed.results && feed.shown;
        c.recording=replay.mode==Replay::Recording;
        c.playing=replay.mode==Replay::Playing;
        c.take=replay.duration()!=0;
        c.hud=hud;
        c.details=details;
        const auto& s=menu.selected;
        if (s.order.count) sprintf_s(c.segment,"%u custom splits",unsigned(s.order.count));
        else if (s.activity==RaceWin)
        {
            const auto* event=raceEvent(s.last);
            strcpy_s(c.segment,event ? event->title : "Any race win");
        }
        else if (s.activity) sprintf_s(c.segment,"%s  %u",goals[s.activity].name,unsigned(s.last));
        else if (s.first) sprintf_s(c.segment,"%03u - %03u%s",unsigned(s.first),unsigned(s.last),s.satchel ? "  Satchel" : "");
        return c;
    }
    void drawRadar(DWORD now) const noexcept { radar::draw(markers,now); }
    template<class Calls=WeaponCalls,class Clipboard=invite::Clipboard>
    void frame(HMODULE self, DWORD now, unsigned pressed, const Sample& viewer, uintptr_t entity,
               Overlay& overlay, const Replay& replay, bool hud) noexcept
    {
        try
        {
            standings={};
            const bool native=!entity;
            checkFiles(self,now);
            // Join and Create connect at once; keep their message on screen.
            auto connect=[&] {
                const char* keep=notice;
                toggle(self);
                if (keep) { notice=keep; noticeAt=now; }
            };
            if (pressed & CmdJoin) { if (rooms<Clipboard>(self,now,false)) connect(); }
            else if (pressed & CmdCreate) { if (rooms<Clipboard>(self,now,true)) connect(); }
            else if (pressed & CmdConnect) toggle(self);
            if (pressed & CmdCopyCode)
            {
                copyStatus=copyCode<Clipboard>(self,now) ? "Copied" : "Copy failed";
                copyAt=now;
            }
            if (now-copyAt>=2000 || !net.online()) copyStatus=nullptr;
            if (pressed & CmdResults) feed.toggle();
            if (pending && pending->finished()) finishConnect();
            if (net.online()) net.poll(now);
            if (net.joining())
            {
                // Room code guest: nothing is sent until the host gives a seat.
                overlay.names={};
                if (!joinStarted) joinStarted=now;
                if (net.clockSkew(now))
                {
                    clockWarning(now,status);
                    return;
                }
                strcpy_s(status,net.relayQuiet(now) ? "RELAY NOT ANSWERING" :
                    now-joinStarted<10000 ? "JOINING ROOM..." : "NO ANSWER. IS THE HOST ONLINE?");
                return;
            }
            joinStarted=0;
            if (net.online() && net.clockSkew(now)) clockWarning(now,nullptr);
            // Each player's own name wins over a room roster; duplicates get (n).
            RunnerNames shown=names;
            if (net.online())
            {
                if (me[0]) shown[net.slot]=me;
                for (int i=0;i<capacity;++i)
                    if (i!=net.slot && net.tracks[i].active(now) && net.tracks[i].current.name[0])
                        shown[i]=net.tracks[i].current.name;
            }
            uniqueNames(shown);
            overlay.names=shown;
            const auto& host=net.tracks[0];
            const Segment remote=net.slot>0 && (host.active(now) || lobby.inRace() || grid.held() || grid.pending()) ?
                host.current.control.segment : Segment{};
            // If the host changes the selection on the exact keypress frame,
            // require a new local Enter press after the new checkpoint was drawn.
            if (net.slot>0 && !(remote==menu.selected))
            {
                pressed&=~unsigned(SegmentMenu::Apply|CmdPrepare);
                net.transfer={};
            }
            menu.update(pressed,net.slot,lobby.active(),remote);
            menu.mismatch=net.slot>0 && host.active(now) && host.current.control.setup!=setupId(remote);
            if (menu.mismatch) menu.confirmed=false;
            if (net.slot>0 && (!host.active(now) || host.current.control.runners))
                pressed&=~unsigned(SegmentMenu::Apply|CmdPrepare);
            // Prepare in the main menu: a host sharing a save confirms by
            // the row's own label, as Enter on "Share my save" does.
            const bool prepareSlot=(pressed&CmdPrepare)!=0;
            if (prepareSlot && menu.selected.source && net.online() && net.slot==0) pressed|=SegmentMenu::Ctrl;
            const bool changed=menu.apply(self,pressed,net.transfer,prepareSlot);
            if (menu.selected.first || net.slot>0) dropped=false;
            if (notice && (now-noticeAt>=5000 || changed)) notice=nullptr;
            loadingWeapons=false;
            if (!native && menu.confirmed && grid.matches(menu.selected) &&
                menu.selected.settings.items!=Loadout{})
            {
                uintptr_t ped{};
                const auto state=readAt(0xB7CD98,0,ped) ?
                    checkWeapons<Calls>(ped,menu.selected.settings.items,grid.pending()) :
                    WeaponStatus::Unavailable;
                if (state==WeaponStatus::Unavailable || (state==WeaponStatus::Loading && grid.held()))
                {
                    grid={};
                    gate={};
                    lobby.withdraw(net.slot);
                    notice="Weapons unavailable. Check setup and reload.";
                    noticeAt=now;
                }
                else loadingWeapons=state==WeaponStatus::Loading;
            }
            float fade{};
            const bool clear=!native && !loadingWeapons && (grid.pending() || grid.held()) &&
                readAt(0xB6FC24,0,fade) && fade==0.f;
            const bool arrived=grid.update(now,menu.selected,menu.confirmed,clear);

            if (!net.online())
            {
                if (arrived)
                {
                    grid={};
                    notice=applyConditions<Calls>(menu.selected.settings) ?
                        "Practice settings applied" : "Practice settings failed. Reload slot 8.";
                    noticeAt=now;
                }
                strcpy_s(status,pending ? (now-pendingSince<8000 ? "CONNECTING..." :
                    "RELAY LOOKUP SLOW. CHECK THE NAME") :
                    failed ? "CONNECT FAILED: CHECK ROOM FILE OR RELAY" : "");
                return;
            }
            cache.beginLiveFrame();
            // Native replay frames keep the last live door, like the last live pose.
            if (!native) viewerDoor=viewer.area ? doorOf(entity) : 0;
            const bool canReady=hooksReady && !native && !dropped && !menu.mismatch && !needsApproval() &&
                (!menu.selected.first || grid.held());
            const bool counting=lobby.active() && !lobby.inRace();
            const bool manual=(pressed&CmdFinish)!=0;
            auto control=lobby.update(now,net.slot,net.tracks,canReady && (pressed&CmdReady)!=0,
                canReady && (pressed&CmdStart)!=0,(pressed&CmdReset)!=0 || changed,canReady,menu.selected);
            if (counting && !lobby.active() && !notice)
            {
                notice="Start cancelled. Check roster and ready up.";
                noticeAt=now;
            }
            if (control.ready || lobby.active()) notice=nullptr;
            if (lobby.inRace()) grid={};
            const Route route(menu.selected);
            const auto elapsed=lobby.elapsedAt(now);
            const BYTE mask=lobby.participants();
            const bool participating=control.ready && (mask & (1<<net.slot));
            gate.update(now,control.epoch,elapsed,participating,
                control.ready!=0,!needsApproval(),menu.selected,!native,applyConditions<Calls>);
            const auto local=tracker.tick(now,control.epoch,menu.selected,route,elapsed,
                participating && !gate.failed,native,manual);
            if (mask && elapsed>=0) feed.begin(control.epoch);
            if (mask && elapsed>=0 && menu.selected.first)
            {
                standings.route=route;
                standings.names=shown;
                standings.local=net.slot;
                standings.early=tracker.passedEarly();
                for (int i=0;i<capacity;++i)
                {
                    if (!(mask & (1<<i))) continue;
                    if (i==net.slot)
                    {
                        const bool out=!participating || gate.failed;
                        if (!out) splits.record(control.epoch,i,local);
                        standings.add(i,local,out);
                    }
                    else
                    {
                        const auto& track=net.tracks[i];
                        const bool missing=!track.active(now) || !track.current.control.ready ||
                            track.current.control.setup!=control.setup ||
                            track.current.control.epoch!=control.epoch;
                        if (!missing) splits.record(control.epoch,i,track.current.progress);
                        standings.add(i,missing ? Progress{} : track.current.progress,missing);
                    }
                }
                feed.update(now,standings,control.epoch);
                standings.compare(splits,control.epoch);
                tracker.trace(standings.diagnostic);
            }
            if (net.due(now))
            {
                if (!native) capture(entity,viewer);
                if (haveState)
                {
                    outgoing.control=control;
                    if (net.slot>0 && !control.ready && control.epoch && !lobby.active() &&
                        !menu.mismatch && menu.selected.source && net.transfer.hash==menu.selected.hash)
                        outgoing.control.request=net.transfer.request();
                    if (gate.failed) outgoing.control.ready=0;
                    outgoing.progress=local;
                    outgoing.name=me;
                    outgoing.holding=BYTE(native);
                    net.sendState(now,outgoing);
                }
            }
            if (haveState) mirror.frame(now,outgoing);
            int online=1;
            markers.count=0;
            markers.updated=now;
            for (int i=0;i<capacity;++i)
            {
                auto& peer=net.tracks[i];
                if (!peer.active(now)) continue;
                ++online;
                // A title-screen runner has no world position or radar marker.
                if (peer.current.holding && peer.current.actor.position.z==19000.f) continue;
                // Hiding the HUD hides tags too; the radar arrows go with them.
                const bool here=sameRoom(viewer.area,viewerDoor,peer.current.actor.area,peer.current.door);
                if (hud && here) markers.add(peer.pose(now),i);
                if (!here ||
                    !bounded(peer.current.actor.position+viewer.position*-1,drawRange)) continue;
                IDirect3DDevice9* device{};
                if (!readAt(0xC97C28,0,device) || !device) continue;
                if (peer.current.entering)
                {
                    auto car=peer.pose(now,true);
                    prepare(car,peer,now,native);
                    overlay.draw(device,replay,now,viewer,&car,false,cache);
                }
                auto actor=peer.pose(now);
                prepare(actor,peer,now,native);
                overlay.draw(device,replay,now,viewer,&actor,false,cache,nullptr,hud ? i+1 : 0);
            }
            char label[16]{};
            runnerLabel(shown,net.slot,label);
            sprintf_s(status,"%s   %s   %d ONLINE",label,
                mirror.active() ? "DEMO" : net.slot==0 ? "HOST" : net.tracks[0].active(now) ? "JOINED" : "WAIT",online);
            if (net.overTcp()) strcat_s(status,"   TCP");
            else if (net.relayQuiet(now)) strcat_s(status,"   NO RELAY");
            if (menu.selected.first)
            {
                char range[16];
                if (menu.selected.order.count) sprintf_s(range," %u SPLITS",unsigned(menu.selected.order.count));
                else if (menu.selected.activity) sprintf_s(range," GOAL %u",unsigned(menu.selected.last));
                else sprintf_s(range," %03u-%03u",unsigned(menu.selected.first),unsigned(menu.selected.last));
                strcat_s(status,range);
            }
        }
        catch (...)
        {
            mirror.close();
            net.close();
            cache.reset();
            haveState=false;
            failed=true;
            gate={}; grid={};
            lobby={};
            strcpy_s(status,"LAN STOPPED");
        }
    }
};
}
