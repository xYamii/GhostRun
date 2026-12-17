#pragma once
#include "Lobby.h"
#include "Overlay.h"
#include "Invite.h"
#include "Radar.h"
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

// F8 reads the room file on a worker thread: looking up a relay's DNS name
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
    StartGrid grid;
    SplitLog splits;
    RunnerNames names{};
    bool loadingWeapons{};
    // F8 dropped a custom save. Block a checkpoint-free ready until the
    // user reapplies a segment or toggles the connection again.
    bool dropped{};
    char status[80]{};
    // Other players for the radar, refreshed every frame while online.
    radar::Markers markers;
    // This player's name from GhostRunSA.ini, sent with every update.
    RunnerName me{};
    // Ctrl+Shift+F8 (new room) needs a second press within three seconds.
    DWORD armedAt{}, joinStarted{};
    bool armed{};
    char noticeText[64]{};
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
    // Shift+F8 (guest): save the copied room code for joining.
    // Ctrl+Shift+F8 twice (host): create a new room and copy its code.
    // Separate keys: the host's own code on the clipboard must never turn
    // the host into a guest of its own room.
    void rooms(HMODULE self,DWORD now,bool create)
    {
        if (net.online() || pending) { say(now,"Press F8 to leave before changing rooms."); return; }
        wchar_t lanFile[MAX_PATH]{}, settingsFile[MAX_PATH]{}, codeFile[MAX_PATH]{};
        if (!beside(self,L"GhostRunLAN.ini",lanFile) || !beside(self,L"GhostRunSA.ini",settingsFile) ||
            !beside(self,L"GhostRunRoomCode.txt",codeFile)) { say(now,"Plugin folder path too long."); return; }
        if (!create)
        {
            armed=false;
            std::string clip, own;
            invite::Invite code{}, mine{};
            if (!invite::readClipboard(clip) || !invite::unpack(clip,code))
            {
                say(now,"Copy a room code first. Host: CTRL+SHIFT+F8");
                return;
            }
            const bool same=invite::readFile(codeFile,own) && invite::unpack(own,mine) && mine.secret==code.secret;
            SecureZeroMemory(&mine.secret,sizeof(mine.secret));
            if (same)
            {
                SecureZeroMemory(&code.secret,sizeof(code.secret));
                say(now,"That is your own room code. F8 to host.");
                return;
            }
            const bool saved=invite::writeFile(lanFile,invite::guestConfig(code));
            SecureZeroMemory(&code.secret,sizeof(code.secret));
            say(now,saved ? "Room code saved. Press F8 to join." : "Could not save the room code.");
            return;
        }
        if (!armed || now-armedAt>3000)
        {
            armed=true;
            armedAt=now;
            say(now,"CTRL+SHIFT+F8 again: new room, old code stops");
            return;
        }
        armed=false;
        invite::Room room;
        const char* error="";
        if (!invite::create(invite::loadSettings(settingsFile),room,error)) { say(now,error); return; }
        if (!invite::writeFile(lanFile,room.hostConfig) ||
            !invite::writeFile(codeFile,"Room code: "+room.code+"\r\n"))
        {
            say(now,"Could not write the room files.");
            return;
        }
        say(now,invite::writeClipboard(room.code) ? "Room code copied. Paste it to friends, F8 to host." :
            "Room ready. Code in GhostRunRoomCode.txt");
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
            // F8 while connecting cancels the lookup.
            pending.reset();
            failed=false;
            return;
        }
        failed=false;
        // A custom save is published for one connection only. Never
        // share an offline selection when F8 connects to a new room.
        dropped=!net.online() && menu.selected.source;
        if (menu.selected.source || menu.draft.source) menu={};
        net.transfer={};
        lobby={};
        tracker={};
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
    StartGate gate;
    bool hooksReady{},loadHook{};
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
        if (dropped) return "F8 cleared custom save. F4, CTRL+F11";
        if (menu.mismatch) return "Route mismatch. Match host ASI and pack.";
        if (!lobby.active() && menu.selected.first)
        {
            if (!loadHook) return "Save hook unavailable";
            if (!menu.confirmed) return menu.selected.source ?
                (net.slot>0 ? "Host shared a save: F4 then F11 to download" : "F4 to review the selected save") :
                "F4 then F11 to prepare slot 8";
            if (grid.pending()) return "Waiting for the fade to clear";
            if (!grid.held()) return "Load slot 8 before F9";
        }
        if (!lobby.active() && needsApproval()) return "F4 then F11 to accept settings";
        if (gate.failed) return net.slot ? "Start missed. Wait for host reset." :
            "Start missed  CTRL+F10 RESET";
        return standings.finish[0] ? standings.finish : lobby.label();
    }
    const char* label() const { return status; }
    void drawRadar(DWORD now) const noexcept { radar::draw(markers,now); }
    template<class Calls=WeaponCalls>
    void frame(HMODULE self, DWORD now, unsigned pressed, const Sample& viewer, uintptr_t entity,
               Overlay& overlay, const Replay& replay, bool hud) noexcept
    {
        try
        {
            standings={};
            const bool native=!entity;
            if (pressed & 8)
            {
                if (pressed & SegmentMenu::Fast) rooms(self,now,(pressed & SegmentMenu::Ctrl)!=0);
                else toggle(self);
            }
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
                strcpy_s(status,net.relayQuiet(now) ? "RELAY NOT ANSWERING   F8 CANCEL" :
                    now-joinStarted<10000 ? "JOINING ROOM...   F8 CANCEL" : "NO ANSWER. HOST ONLINE? F8 CANCEL");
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
            // require a new local F11 press after the new checkpoint was drawn.
            if (net.slot>0 && !(remote==menu.selected))
            {
                pressed&=~unsigned(SegmentMenu::Apply);
                net.transfer={};
            }
            menu.update(pressed,net.slot,lobby.active(),remote);
            menu.mismatch=net.slot>0 && host.active(now) && host.current.control.setup!=setupId(remote);
            if (menu.mismatch) menu.confirmed=false;
            if (net.slot>0 && (!host.active(now) || host.current.control.runners))
                pressed&=~unsigned(SegmentMenu::Apply);
            const bool changed=menu.apply(self,pressed,net.transfer);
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
                strcpy_s(status,pending ? (now-pendingSince<8000 ? "CONNECTING...   F8 CANCEL" :
                    "RELAY LOOKUP SLOW. CHECK NAME   F8 CANCEL") :
                    failed ? "F8 FAILED: CHECK ROOM FILE OR RELAY" : "");
                return;
            }
            cache.beginLiveFrame();
            const bool ctrl=(pressed&32) && GetAsyncKeyState(VK_CONTROL)<0;
            const bool canReady=hooksReady && !native && !dropped && !menu.mismatch && !needsApproval() &&
                (!menu.selected.first || grid.held());
            const bool counting=lobby.active() && !lobby.inRace();
            const bool manual=(pressed&SegmentMenu::Ctrl) && (pressed&16);
            auto control=lobby.update(now,net.slot,net.tracks,canReady && !manual && (pressed&16)!=0,
                canReady && (pressed&32)!=0 && !ctrl,ctrl || changed,canReady,menu.selected);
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
                standings.rank();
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
                // F7 hides tags and the HUD; the radar arrows go with them.
                if (hud && peer.current.actor.area==viewer.area) markers.add(peer.pose(now),i);
                if (peer.current.actor.area!=viewer.area ||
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
            sprintf_s(status,"%s   %s   %d ONLINE   F4",label,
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
