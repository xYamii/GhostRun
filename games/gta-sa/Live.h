#pragma once
#include "Lobby.h"
#include "core/lobby/Leaderboard.h"
#include "Overlay.h"
#include "core/network/Rooms.h"
#include "Radar.h"
#include "Menu.h"
#include "Pack.h"
#include "RaceList.h"
#include "RaceLaunch.h"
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


// Remote players' models and tags are drawn within this many metres,
// about GTA's own draw distance for cars. Radar arrows have no limit.
constexpr float drawRange=300;

struct LobbyStorage
{
    static bool currentReplay(share::Bytes& bytes)
    {
        wchar_t path[MAX_PATH]{};
        return share::replayPath(path) && share::readNative(path,bytes);
    }
    static saves::Result prepare(Segment& plan,saves::Transfer& snapshot)
    {
        return saves::stageLocal(plan,false,snapshot);
    }
    static saves::Result install(share::Publication& files,const Segment& plan)
    {
        wchar_t slot[MAX_PATH]{},path[MAX_PATH]{};
        return saves::slotPath(slot) && share::replayPath(path) ?
            files.install(slot,plan,path) : saves::Result::Failed;
    }
};

class Live : private RoomFiles
{
    Session net;
    bool editingSetup{},hostOnly{},mayLaunch{},finishPending{},advancePending{};
    // Set when a race list ends complete: the plugin opens the F6 lobby once.
    bool lobbyRequested{};
    Lobby lobby;
    MissionTracker tracker;
    // US 1.0 increments stat 137 at 0x438565 for every accepted code,
    // before dispatching either a one-shot effect or a toggle.
    int startingCheats=-1;
    bool cheatDnf{};
    void sampleCheats(bool loading=false)
    {
        int count{};
        if (loading) startingCheats=-1;
        if (!activityStat(137,count)) return;
        if (startingCheats>=0 && count>startingCheats) cheatDnf=true;
        startingCheats=count;
    }
    Mirror mirror;
    Models cache;
    State outgoing{};
    bool haveState{}, failed{};
    DWORD scan{},retryRound{},resultsAt{};
    const char* copyStatus{};
    DWORD copyAt{};
    StartGrid grid;
    tournament::PracticeStart placement{};
    int retryCourse=-1;
    bool practiceRace() const
    {
        const auto& plan=menu.selected;
        if (plan.source!=packSource) return false;
        if (plan.ringChallenge()) return tournament::practiceStart(plan).resetCamera;
        return (plan.activity==RaceWin || plan.activity==Tournament || plan.activity==Trucking) &&
            practiceSave(plan.hash)==Practice::Race;
    }
    unsigned legIndex() const { return inSeries() ? series.leg-1u : 0u; }
    void queuePractice(bool retry)
    {
        placement=tournament::practiceStart(menu.selected,retry,retry ? tracker.current().completed : 0);
        retryCourse=retry && tournament::autoLaunch ? menu.selected.leg(legIndex()) : -1;
        if (retry && tournament::autoLaunch && practiceRace() && menu.selected.activity==RaceWin && !raceEvent(menu.selected.last))
            retryCourse=tracker.lastCourse();
        if (retryCourse>=0)
        {
            placement={};
            courseLauncher.resetForRetry();
            preparing=nullptr;
        }
    }
    SplitLog splits;
    RunnerNames names{};
    bool loadingWeapons{};
    // The viewer's own door into the current interior (see doorOf).
    WORD viewerDoor{};
    BYTE viewerArea{};
    // Connecting dropped a custom save. Block a checkpoint-free ready until the
    // user reapplies a segment or toggles the connection again.
    bool dropped{},pauseVote{};
    char status[80]{};
    // Other players for the radar, refreshed every frame while online.
    radar::Markers markers;
    // This player's name from GhostRunSA.ini, sent with every update.
    RunnerName me{};
    DWORD joinStarted{};
    mutable char downloadLine[48]{};
    template<class Clipboard>
    bool rooms(HMODULE self,DWORD now,bool create,const std::string* pasted=nullptr)
    {
        if (net.online() || pending) { say(now,"Leave the room first."); return false; }
        return RoomFiles::rooms<Clipboard>(self,now,create,L"GhostRunSA.ini",pasted);
    }
    std::shared_ptr<ConfigJob> pending;
    RelayConfig::Transport pendingTransport=RelayConfig::automatic;
    DWORD pendingSince{};
    // The game thread finishes what the worker loaded.
    char lobbyName[25]{};
    void finishConnect()
    {
        auto& cfg=pending->cfg;
        failed=!pending->ok;
        // The player's own choice wins over the room file.
        if (!failed && pendingTransport!=RelayConfig::automatic) cfg.relay.transport=pendingTransport;
        failed=failed || !net.open(cfg);
        if (!failed && pending->listing.players)
        {
            if (!cfg.join && !net.advertise(pending->listing))
            {
                net.close();
                failed=true;
            }
            else strcpy_s(lobbyName,pending->listing.header.name);
        }
        if (!failed) names=cfg.names;
        // A built-in start prepared offline has no publication in a new room.
        // Keep the route but require the host to share it before readying.
        if (!failed && net.slot==0 && menu.selected.first) menu.confirmed=menu.selected.newGame();
        pending.reset();
    }
    bool canChangeRole() const
    {
        return net.online() && net.slot==0 && !mirror.active() && !lobby.active() && !launch.mask;
    }
    void toggleRole()
    {
        if (!canChangeRole()) return;
        hostOnly=!hostOnly;
        launch={};
        series={};
        lobby.withdraw(0);
        grid={};
        gate={};
        loadingWeapons=false;
        haveState=false;
        notice=nullptr;
    }
    void toggle(HMODULE self,std::shared_ptr<ConfigJob> listed={})
    {
        lobbyName[0]=0;
        markers={};
        placement={};
        retryCourse=-1;
        retryRound=0;
        editingSetup=hostOnly=mayLaunch=finishPending=advancePending=pauseVote=false;
        launch={};
        series={};
        referee={};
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
        cheatDnf=false;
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
        if (listed)
        {
            pending=std::move(listed);
            pendingTransport=player.transport;
            pendingSince=GetTickCount();
            return;
        }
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

    void sign(State& s) const
    {
        s.name=me;
        setWireColor(s,ghostColor,nsfwGesture);
        setWireCharacter(s,ghostCharacter);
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
        characterModels.dress(cache,s,peer.character);
    }
    static void listReferences(HMODULE self,TitleMenu& t)
    {
        const auto previous=t.reference ? t.references[t.reference-1] : std::wstring{};
        t.references.clear();
        t.reference=0;
        wchar_t pattern[MAX_PATH]{};
        if (!beside(self,L"GhostRun-????????-??????.grr",pattern)) return;
        WIN32_FIND_DATAW entry{};
        HANDLE search=FindFirstFileW(pattern,&entry);
        if (search==INVALID_HANDLE_VALUE) return;
        do
        {
            const auto* name=entry.cFileName;
            if (entry.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT) ||
                wcslen(name)!=28 || wcsspn(name+9,L"0123456789")!=8 ||
                wcsspn(name+18,L"0123456789")!=6) continue;
            t.references.emplace_back(name);
        } while (FindNextFileW(search,&entry));
        FindClose(search);
        std::sort(t.references.rbegin(),t.references.rend());
        for (size_t i=0;i<t.references.size();++i) if (previous==t.references[i]) t.reference=int(i)+1;
    }
    // Both pack types supply their own F3 replay. A built-in save also accepts an
    // explicitly selected reference ghost from the title lobby.
    template<class Storage>
    bool applyPack(HMODULE self,SegmentMenu& editor,const share::Bytes& reference={})
    {
        share::Publication next;
        Segment plan=editor.draft;
        wchar_t path[MAX_PATH]{};
        if (plan.source==packSource) editor.result=packs::prepare(editor.packed(),plan,next);
        else editor.result=beside(self,packs::builtinName(plan.first),path) ?
            packs::prepareBuiltin(path,plan,next,reference) : saves::Result::Missing;
        if (editor.result==saves::Result::Loaded) editor.result=Storage::install(next,plan);
        if (editor.result!=saves::Result::Loaded)
        {
            if (next.nativeError) editor.result=saves::Result::ReplayFailed;
            editor.confirmed=false;
            return false;
        }
        editor.draft=plan;
        menu.draft=menu.selected=plan;
        menu.packs=editor.packs;
        menu.choice=menu.selectedChoice=editor.choice;
        menu.confirmed=true;
        menu.result=saves::Result::Loaded;
        net.transfer={};
        if (net.online()) net.publication=std::move(next);
        dropped=editingSetup=false;
        return true;
    }
    bool selectNewGame(Segment plan)
    {
        if (!plan.newGame() || !plan.valid()) return false;
        net.transfer={};
        net.publication={};
        menu.draft=menu.selected=plan;
        menu.choice=menu.selectedChoice=-1;
        menu.confirmed=true;
        menu.autoApply=dropped=editingSetup=false;
        menu.result=saves::Result::None;
        return true;
    }
    template<class Storage>
    bool publish(HMODULE self,TitleMenu& t)
    {
        auto& editor=t.editor;
        if (editor.draft.newGame())
        {
            if (!selectNewGame(editor.draft)) return false;
            menu.packs=editor.packs;
            menu.savedDraft=editor.savedDraft;
            menu.savedChoice=editor.savedChoice;
            t.reference=0;
            t.dirty=false;
            t.show(TitleMenu::Room);
            return true;
        }
        share::Bytes reference,nativeReplay;
        wchar_t path[MAX_PATH]{};
        if (editor.draft.source!=packSource && t.reference &&
            (!beside(self,t.references[t.reference-1].c_str(),path) || !share::read(path,reference)))
        {
            strcpy_s(t.status,"Replay unavailable or invalid");
            return false;
        }
        if (!editor.draft.source || editor.draft.source==packSource)
        {
            if (!applyPack<Storage>(self,editor,reference)) { strcpy_s(t.status,editor.message()); return false; }
            t.dirty=false;
            t.show(TitleMenu::Room);
            return true;
        }
        if (!Storage::currentReplay(nativeReplay))
        {
            strcpy_s(t.status,"Cannot read replay.rep. Check file and retry.");
            return false;
        }
        saves::Transfer snapshot;
        editor.result=Storage::prepare(editor.draft,snapshot);
        if (editor.result!=saves::Result::Loaded)
        {
            strcpy_s(t.status,editor.message());
            return false;
        }
        share::Publication next;
        if (!snapshot.block || !next.publish(*snapshot.block,reference,nativeReplay))
        {
            strcpy_s(t.status,"Could not verify the shared files");
            return false;
        }
        menu.draft=menu.selected=editor.draft;
        menu.choice=menu.selectedChoice=-1;
        menu.confirmed=true;
        menu.result=saves::Result::Loaded;
        net.transfer={};
        net.publication=std::move(next);
        dropped=editingSetup=t.dirty=false;
        t.show(TitleMenu::Room);
        return true;
    }
    void updateStandings(DWORD now,const Control& control,const RunnerNames& shown,const Route& route,
                         Progress local={},bool participating=false)
    {
        if (!lobby.inRace()) return;
        feed.begin(control.epoch);
        if (!menu.selected.first) return;
        standings.route=route;
        standings.names=shown;
        standings.local=net.slot;
        standings.early=tracker.passedEarly();
        for (int i=0;i<capacity;++i)
        {
            standings.sub[i]=i==net.slot ? tracker.currentSub() : net.tracks[i].current.sub;
            if (route.school)
                standings.schoolTest[i]=i==net.slot ? tracker.currentTest() : net.tracks[i].schoolTest;
        }
        const bool hadResults=feed.results;
        updateBoard(standings,splits,feed,now,control,net,lobby.participants(),local,
            participating && !gate.failed,menu.selected.ringChallenge(),loadTimeout);
        tracker.trace(standings.diagnostic);
        if (inSeries())
        {
            // A race list advances on its own roster, never on the feed,
            // which may finalize with offline runners.
            judgeLeg(now,control,route,local,participating && !gate.failed);
            if (net.slot==0)
            {
                const auto decision=referee.decide();
                if (decision==RaceListReferee::Decision::Complete) finishPending=true;
                if (decision==RaceListReferee::Decision::Advance) advancePending=true;
            }
        }
        else if (net.slot==0 && feed.results)
        {
            // Stop replaces the current snapshot with a new epoch. Give
            // guests several 50 ms updates to see the last runner's time.
            if (!hadResults) resultsAt=now;
            if (standings.count==1 || now-resultsAt>=150) finishPending=true;
        }
    }
    // Accept finishes only from the fixed roster, for this setup, revision,
    // race epoch and leg. The referee latches each seat once.
    void judgeLeg(DWORD now,const Control& control,const Route& route,Progress local,bool participating)
    {
        referee.race(series.leg,control.epoch);
        for (int i=0;i<capacity;++i)
        {
            if (!(series.runners & (1<<i))) continue;
            if (i==net.slot)
            {
                if (participating) referee.accept(i,control.epoch,series.leg,local,route.count);
                continue;
            }
            const auto& t=net.tracks[i];
            const auto& c=t.current.control;
            if (!t.active(now) || !c.ready || c.epoch!=control.epoch || c.setup!=control.setup ||
                c.revision!=control.revision || t.leg!=series.leg) continue;
            referee.accept(i,control.epoch,series.leg,t.current.progress,route.count);
        }
    }
    void listPlayers(DWORD now,TitleMenu& t,const RunnerNames& roster,const State& idle) const
    {
        const auto& files=net.publication;
        const auto& clock=net.tracks[0].current.control;
        const bool host=net.slot==0;
        t.players=0;
        int votes=0,syncedPlayers=0,runners=0,inWorld=0;
        bool hostReady=false,organizing=false;
        char preview[36]{};
        strcpy_s(t.lobbyName,lobbyName);
        for (int i=0;i<capacity;++i)
        {
            if (i!=net.slot && !net.tracks[i].active(now)) continue;
            char label[16]{};
            runnerLabel(roster,i,label);
            // GTA interprets tildes as font commands, including in names.
            for (auto& ch:label) if (ch=='~') ch='-';
            const auto& state=i==net.slot ? idle : net.tracks[i].current;
            const auto& vote=state.control;
            const bool organizer=state.presence==Presence::Organizer;
            if (!organizer) ++runners;
            if (state.presence==Presence::World) ++inWorld;
            const bool current=vote.epoch==idle.control.epoch && !vote.files.request &&
                vote.files.same(files.offer) &&
                vote.revision==idle.control.revision && vote.setup==idle.control.setup &&
                (i==net.slot || now-net.tracks[i].arrived<500);
            if (current && !organizer) ++syncedPlayers;
            const bool ready=current && vote.ready;
            if (!i) { hostReady=ready; organizing=organizer; }
            if (ready) ++votes;
            if (t.players<2)
            {
                if (t.players) strcat_s(preview,", ");
                strcat_s(preview,label);
                if (ready && !t.running) strcat_s(preview,"+");
            }
            auto& player=t.people[t.players];
            player={{},i,net.latency(i,now),i==net.slot,organizer,ready,current,
                (lobby.participants() & (1<<i))!=0};
            strcpy_s(player.name,label);
            auto& row=t.roster[t.players++];
            sprintf_s(row,"%s%s%s%s",label,organizer ? " (host only)" : i ? "" : " (host)",
                i==net.slot ? " (you)" : "",ready && !t.running ? " +" : "");
            if (hostOnly && (t.running || (feed.results && !ready && launch.stopped)) && i)
            {
                if (!t.running && feed.results)
                {
                    for (unsigned j=0;j<feed.lineCount;++j)
                    {
                        const auto& line=feed.lines[j];
                        if (line.slot!=i) continue;
                        char time[16]{};
                        if (line.dnf) strcpy_s(time,"DNF");
                        else formatTime(line.time,time);
                        sprintf_s(row,"%s   %s",line.name,time);
                    }
                    continue;
                }
                if (!(lobby.participants() & (1<<i))) strcat_s(row," (watching)");
                for (unsigned j=0;j<standings.count;++j)
                {
                    const auto& result=standings.rows[j];
                    if (result.slot!=i) continue;
                    char time[16]{};
                    if (result.progress.dnf) strcpy_s(time,"DNF");
                    else if (FinishFeed::finished(standings,result)) formatTime(result.progress.split,time);
                    else continue;
                    sprintf_s(row,"%s   %s",label,time);
                }
            }
        }
        sprintf_s(t.playerSummary,"Players   %d/8   %.30s%s",t.players,preview,t.players>2 ? "..." : "");
        const auto& plan=menu.selected;
        if (!plan.first) strcpy_s(t.routeName,"Free roam");
        else if (plan.customChiliad()) plan.chiliadLabel(t.routeName);
        else if (plan.activity==Challenges) strcpy_s(t.routeName,challenge::title(plan.last));
        else if (plan.activity==Trucking && plan.source==packSource && practiceSave(plan.hash)==Practice::Race)
            sprintf_s(t.routeName,"Trucking L%u (%u)",1u+plan.settings.truckOffset,unsigned(plan.last));
        else if (const auto* start=plan.schoolStart()) strcpy_s(t.routeName,start->save.name);
        else if (plan.bigSmoke() && plan.last==1) strcpy_s(t.routeName,"Big Smoke");
        else if (plan.activity && plan.newGame() && !plan.fullGoal())
            sprintf_s(t.routeName,"%s (%u)",plan.activityName(),unsigned(plan.last));
        else if (plan.activity || plan.order.count) strcpy_s(t.routeName,plan.activityName());
        else sprintf_s(t.routeName,"%.34s  -  %.34s",checkpointName(plan,plan.first),checkpointName(plan,plan.last));
        const char* action=host ? "Segment setup" : "View segment";
        if (!plan.first) strcpy_s(t.segmentSummary,action);
        else if (plan.activity) sprintf_s(t.segmentSummary,"%s   %.34s",action,t.routeName);
        else if (plan.order.count) sprintf_s(t.segmentSummary,"%s   %d splits",action,plan.order.count);
        else sprintf_s(t.segmentSummary,"%s   %03d - %03d",action,plan.first,plan.last);
        // For an automatic start the host starts with F10 instead of voting.
        const bool guestsOnly=plan.first && !organizing && t.players>1;
        const char* heading=*lobbyName ? lobbyName : host ? "Hosting" : "Joined";
        if (plan.first && !organizing && t.players==1 && host)
            sprintf_s(t.roomSummary,"%s   Solo",heading);
        else sprintf_s(t.roomSummary,"%s   %d/%d %s",heading,votes-int(guestsOnly && hostReady),
            runners-int(guestsOnly),guestsOnly ? "guests ready" : "ready");
        t.showRoomSummary=!lobby.active() && !launch.mask && !(hostOnly && (!runners || (feed.results && launch.stopped && !votes))) &&
            (!plan.first || menu.confirmed);
        if (hostOnly && feed.results && launch.stopped && !votes && !lobby.active()) strcpy_s(t.readiness,"Race over. See Players for times.");
        else if (hostOnly && lobby.active()) strcpy_s(t.readiness,lobby.label());
        else if (hostOnly && !runners) strcpy_s(t.readiness,"For solo, choose Host and runner");
        else if (hostOnly) sprintf_s(t.readiness,"%d/%d synced   %d in game   %d ready",syncedPlayers,runners,inWorld,votes);
        else if (!host && clock.phase==Phase::Loading) strcpy_s(t.readiness,"Host is loading");
        else if (!host && clock.runners) strcpy_s(t.readiness,"Run in progress");
        else if (plan.newGame()) sprintf_s(t.readiness,"New Game   %d/%d synced   %d ready",syncedPlayers,runners,votes);
        else if (files.installed) sprintf_s(t.readiness,"%s   %d/%d synced   %d ready",
            files.offer.native ? "Save + replay.rep" : "Save (no replay.rep)",syncedPlayers,runners,votes);
        else if (menu.selected.first || (!host && clock.segment.first))
            strcpy_s(t.readiness,host ? "Share the segment before starting" : "Waiting for host to share the save");
        else sprintf_s(t.readiness,"%d of %d ready",votes,runners);
    }
    template<class Storage>
    void receive(const Control& clock,bool retry,bool defer)
    {
        auto& files=net.publication;
        if (!clock.files.length)
        {
            if (files.offer.length) { files={}; menu.confirmed=false; }
            if (clock.segment.newGame())
            {
                menu.confirmed=!menu.mismatch && clock.segment==menu.selected && clock.segment.valid();
                menu.autoApply=false;
                net.transfer={};
            }
            return;
        }
        if (clock.revision!=files.revision || !files.offer.same(clock.files) || (retry && files.failed))
        {
            files.begin(clock.files,clock.revision);
            menu.confirmed=false;
            menu.autoApply=false;
            menu.result=saves::Result::None;
            net.transfer={};
            grid={};
        }
        if (menu.mismatch || files.failed || !files.verified || defer) return;
        if (!files.installed)
        {
            menu.result=Storage::install(files,clock.segment);
            files.failed=menu.result!=saves::Result::Loaded;
        }
        menu.confirmed=files.installed;
    }
    // A load is scoped to one lobby epoch and one published segment. Keep
    // announcing the roster while a runner is blocked inside GenericLoad.
    struct Launch
    {
        BYTE mask{};
        DWORD since{},epoch{};
        Segment plan{};
        bool pending{},dispatched{},freshWorld{},failed{},stopped{};
        // When this PC's world first held for a race list leg. Loading and
        // native race preparation have separate deadlines.
        DWORD prepared{};
    } launch;
    // Manual marker selection is still possible with RaceAutoLaunch=0.
    static constexpr DWORD loadTimeout=30000, preparationTimeout=180000;
    // A race list: one fixed set of runners and seat
    // identities for every leg. It survives releaseStart() and each leg's
    // feed.begin(). Every leg reloads the same verified slot 8 in a fresh
    // load epoch. Stop, a new setup or leaving the room ends it.
    struct Series
    {
        Segment plan{};
        BYTE leg{};          // one-based leg being prepared or raced, 0 idle
        BYTE runners{};      // organizer excluded
        RunnerName seats[capacity]{};
        bool active() const { return leg!=0; }
    } series;
    // The leg whose native grid this PC verified, held just before GO.
    BYTE armedLeg{};
    char seriesLine[64]{};
    mutable char legLine[64]{};
    RaceListReferee referee;
    bool listSelected() const { return menu.selected.activity==Tournament; }
    bool inSeries() const { return series.active() && series.plan==menu.selected; }
    // Hosts report the current leg; runners echo it once their grid is armed.
    BYTE reportedLeg() const
    {
        if (!inSeries()) return 0;
        return !net.slot || armedLeg==series.leg ? series.leg : 0;
    }
    void beginSeries(BYTE mask,BYTE leg)
    {
        series={menu.selected,leg,mask};
        if (listSelected()) referee.begin(mask,BYTE(menu.selected.legs()));
        else referee={};
        for (int i=0;i<capacity;++i)
            if (mask & (1<<i)) series.seats[i]=i==net.slot ? me : net.tracks[i].current.name;
    }
    // A series runner whose seat stayed empty past the grace period, or was
    // taken by someone else, cannot continue: a replacement never inherits it.
    int lostRunner(DWORD now) const
    {
        if (net.slot || !inSeries()) return -1;
        for (int i=1;i<capacity;++i)
        {
            if (!(series.runners & (1<<i))) continue;
            const auto& t=net.tracks[i];
            if (!t.stamp || now-t.arrived>=loadTimeout) return i;
            if (t.active(now) && t.current.name!=series.seats[i]) return i;
        }
        return -1;
    }

    void releaseStart()
    {
        retryRound=0;
        placement={};
        retryCourse=-1;
        cheatDnf=false;
        startingCheats=-1;
        grid={};
        gate={};
        loadingWeapons=false;
        tracker={};
        haveState=false;
        armedLeg=0;
        lobby.withdraw(net.slot);
    }
    void stopRun(DWORD now,const char* message)
    {
        // A runner leaving a race list keeps its times in the notice.
        char summary[80]{};
        if (series.active() && (referee.runners() & (1<<net.slot)))
        {
            unsigned count{};
            char time[16]{};
            formatTime(referee.total(net.slot,count),time);
            sprintf_s(summary,"%.30s   %u/%u races   %.12s",message,count,unsigned(referee.legs()),time);
            message=summary;
        }
        if (cheatDnf) message="DNF   Cheat used";
        releaseStart();
        launch={};
        series={};
        referee.stop();
        advancePending=false;
        launch.stopped=true;
        say(now,message);
    }
    BYTE roster(DWORD now) const
    {
        BYTE mask=hostOnly ? 0 : 1;
        for (int i=1;i<capacity;++i)
            if (net.tracks[i].active(now)) mask|=BYTE(1<<i);
        return mask;
    }
    bool canLoad() const
    {
        return !editingSetup && !dropped && !menu.mismatch && menu.confirmed &&
            menu.selected.first && menu.selected.valid() && (hostOnly || (hooksReady && loadHook)) &&
            (!net.publication.offer.length || net.publication.installed);
    }
    bool canLaunch(DWORD now) const
    {
        if (net.slot || launch.mask || lobby.active() || !canLoad() || !roster(now)) return false;
        for (int i=1;i<capacity;++i)
        {
            const auto& peer=net.tracks[i];
            if (!peer.active(now)) continue;
            const auto& vote=peer.current.control;
            if (!vote.ready || now-peer.arrived>=500 || vote.epoch!=lobby.round() ||
                vote.revision!=lobby.selection() || vote.setup!=setupId(menu.selected) ||
                vote.files.request || !vote.files.same(net.publication.offer)) return false;
        }
        return true;
    }
    bool needsLoad(DWORD now,bool title) const
    {
        if (!menu.selected.first) return false;
        if (menu.selected.newGame() || menu.selected.legs() || (!hostOnly && (title || !grid.held()))) return true;
        for (int i=1;i<capacity;++i)
        {
            const auto& peer=net.tracks[i];
            if (peer.active(now) && (peer.current.presence!=Presence::World ||
                peer.current.signal==RunSignal::NeedsLoad)) return true;
        }
        return false;
    }
    void beginLaunch(DWORD now,BYTE mask,DWORD epoch)
    {
        releaseStart();
        launch={};
        launch.mask=mask;
        launch.plan=menu.selected;
        launch.since=now;
        launch.epoch=epoch;
        launch.pending=!hostOnly;
        notice=nullptr;
    }
    void followHost(DWORD now)
    {
        if (net.slot<=0 || !net.tracks[0].active(now)) return;
        const auto& state=net.tracks[0].current;
        const auto& clock=state.control;
        if (state.signal==RunSignal::Stop)
        {
            if (clock.epoch!=launch.epoch || !launch.stopped)
            {
                const bool complete=inSeries() && listSelected() && referee.leg()==referee.legs() && !referee.waiting();
                stopRun(now,complete ? "Race list over. See results." : "Race stopped. Free roam.");
                lobbyRequested=lobbyRequested || complete;
                launch.epoch=clock.epoch;
            }
        }
        else if (state.loadMask && (state.loadMask & (1<<net.slot)) && launch.epoch!=clock.epoch)
        {
            // A late join or reassigned seat must never trigger a load. A
            // later leg of a race list loads only its original runners.
            const BYTE leg=net.tracks[0].leg;
            const bool list=clock.segment.legs()!=0;
            const bool member=list && leg>1 ?
                inSeries() && (series.runners & (1<<net.slot)) && (leg==series.leg || leg==series.leg+1) :
                lobby.isReady() || (lobby.participants() & (1<<net.slot));
            if (!member || (list && !leg) || !canLoad() || !(clock.segment==menu.selected) ||
                clock.setup!=setupId(menu.selected) || !clock.files.same(net.publication.offer)) return;
            beginLaunch(now,state.loadMask,clock.epoch);
            if (list && leg==1) beginSeries(state.loadMask,1);
            else if (list)
            {
                series.leg=leg;
                referee.follow(leg);
            }
        }
        else if (launch.mask && !state.loadMask && !clock.runners && clock.epoch!=launch.epoch)
        {
            stopRun(now,"Start cancelled. Free roam.");
        }
    }
    // A host-only organizer has no world of its own to hold.
    bool everyoneInWorld(DWORD now) const
    {
        for (int i=1;i<capacity;++i)
        {
            if (!(launch.mask & (1<<i))) continue;
            const auto& peer=net.tracks[i];
            if (!peer.active(now) || peer.current.presence!=Presence::World ||
                peer.current.control.epoch!=launch.epoch) return false;
        }
        return launch.mask!=0;
    }
    bool everyoneLoaded(DWORD now) const
    {
        if (net.slot || !launch.mask || (!hostOnly && !grid.held())) return false;
        // Watchers may come and go during a race list. Runners may not.
        const BYTE present=roster(now);
        const bool list=inSeries();
        if (list ? (present & launch.mask)!=launch.mask : present!=launch.mask) return false;
        // A loaded save is not a start: every runner needs the selected
        // native grid for this leg, held just before GO.
        if (list && !hostOnly && armedLeg!=series.leg) return false;
        for (int i=1;i<capacity;++i)
        {
            if (!(launch.mask & (1<<i))) continue;
            const auto& peer=net.tracks[i].current;
            if (peer.presence!=Presence::World || peer.signal!=RunSignal::None ||
                peer.control.epoch!=launch.epoch || !peer.control.ready ||
                (list && net.tracks[i].leg!=series.leg)) return false;
        }
        return true;
    }
    Control raceTick(DWORD now,unsigned command,Presence presence,bool eligible,bool changed,bool title)
    {
        const bool host=net.slot==0;
        bool start=host && (command&CmdStart);
        bool reset=changed;
        bool vote=(command&CmdReady)!=0;
        if (changed) { launch={}; series={}; }
        if (series.active() && !(series.plan==menu.selected)) series={};
        if (!host) followHost(now);
        const bool retry=host && (command&CmdReset) && lobby.active();
        // Send the final split before returning the room to setup. The feed
        // survives the transition and is cleared by the next race epoch.
        const bool finished=finishPending;
        const bool advance=advancePending;
        finishPending=advancePending=false;
        const int lost=lostRunner(now);
        if (host && lost>0 && !finished && !(command&CmdStop))
        {
            sprintf_s(seriesLine,"P%d left. Race list stopped.",lost+1);
            stopRun(now,seriesLine);
            menu.locked=false;
            reset=true;
            start=vote=false;
        }
        else if (host && (finished || (command&CmdStop)))
        {
            stopRun(now,finished ? (listSelected() ? "Race list over. See results." : "Race over. Choose a segment.") :
                "Race stopped. Free roam.");
            lobbyRequested=lobbyRequested || (finished && listSelected());
            menu.locked=false;
            reset=true;
            start=vote=false;
        }
        else if (host && advance && inSeries() && referee.next())
        {
            // Everyone finished this leg: keep the setup locked, load the
            // next leg for the same runners in a fresh epoch. Sealed once,
            // so repeated reports never launch twice.
            series.leg=referee.leg();
            beginLaunch(now,series.runners,0);
            reset=true;
            start=vote=false;
        }
        else if (retry || (start && !lobby.active() && needsLoad(now,title)))
        {
            start=false;
            // Reset restarts only the current leg of a race list.
            const BYTE mask=retry ? (inSeries() ? series.runners : lobby.participants()) : roster(now);
            if (!changed && mask && canLoad() && (retry || canLaunch(now)))
            {
                beginLaunch(now,mask,0);
                if (menu.selected.legs() && !(retry && inSeries())) beginSeries(mask,1);
                reset=true;
            }
            else if (!launch.mask) say(now,"Waiting for runners and the selected route.");
        }
        if (launch.mask)
        {
            if (inSeries() && !launch.prepared && (hostOnly ? everyoneInWorld(now) : grid.held()))
                launch.prepared=now;
            const bool expired=launch.prepared ? now-launch.prepared>preparationTimeout : now-launch.since>loadTimeout;
            bool abortLoad=launch.failed || expired || !(launch.plan==menu.selected) || !canLoad();
            if (host)
            {
                for (int i=1;i<capacity;++i)
                {
                    const auto& peer=net.tracks[i];
                    if ((launch.mask&(1<<i)) && peer.active(now) && peer.current.control.epoch==launch.epoch &&
                        peer.current.signal==RunSignal::Failed) abortLoad=true;
                }
                if (!inSeries() && (roster(now) & ~launch.mask)) abortLoad=true;
            }
            if (abortLoad)
            {
                stopRun(now,expired ? (launch.prepared ? "Race preparation timed out. Free roam." : "Start timed out. Free roam.") :
                    menu.selected.newGame() ? "New Game failed. Start the route again." : "Load failed. Check slot 8 and retry.");
                launch.failed=!host;
                reset=host;
            }
            else
            {
                eligible=hostOnly || (presence==Presence::World && grid.held() && eligible);
                vote=!hostOnly && eligible && !lobby.isReady();
                start=!reset && everyoneLoaded(now);
            }
        }
        if (launch.failed) vote=eligible=false;
        auto control=lobby.update(now,net.slot,net.tracks,vote,start,reset,eligible,menu.selected,
            presence,changed,net.publication.offer,launch.mask!=0,inSeries() ? series.runners : 0);
        if (host && launch.mask) launch.epoch=control.epoch;
        if (lobby.active()) launch={};
        // Keep the native countdown synchronized through GO, then score
        // a single named goal at the finish line, without a list referee.
        if (lobby.inRace() && series.active() && !listSelected()) series={};
        return control;
    }
    void signal(State& state) const
    {
        state.loadMask=net.slot ? 0 : launch.mask;
        setWireLeg(state,reportedLeg());
        state.signal=net.slot==0 ? (launch.stopped ? RunSignal::Stop : RunSignal::None) :
            launch.failed ? RunSignal::Failed :
            menu.confirmed && menu.selected.first && !grid.held() && !lobby.active() ?
                RunSignal::NeedsLoad : RunSignal::None;
    }
public:
    using RoomFiles::say;
    // Your own ghost colour for other runners, or 0 for the seat colour.
    DWORD ghostColor{};
    // Your own character for other runners, or 0 for CJ.
    int ghostCharacter{};
    CharacterStore characterModels;
    // Your current gesture is marked Nsfw, and whether you see those of others.
    bool nsfwGesture{},showNsfw{};
    Board standings;
    mutable ListProgress progress;
    SegmentMenu menu;
    FinishFeed feed;
    StartGate gate;
    bool hooksReady{},loadHook{};
    void prepareChiliad() const
    {
        const auto& plan=menu.selected;
        if (!plan.downhill() || cheatDnf || !net.online() || hostOnly || !lobby.inRace() ||
            !lobby.isReady() || !gate.applied() || retryRound || !(lobby.participants() & (1<<net.slot))) return;
        const auto done=tracker.current().completed;
        if (const auto next=plan.downhillCourse(done)) selectChiliadCourse(next);
    }
    bool loadRequested() const { return launch.pending && !launch.failed; }
    bool takeLoadRequest(bool fromTitle=false)
    {
        if (!loadRequested()) return false;
        launch.pending=false;
        launch.dispatched=true;
        // First boot goes directly from the frontend into the world.
        // In the pause menu we must first see GTA restart the old world.
        launch.freshWorld=fromTitle && launch.plan.newGame();
        return true;
    }
    void loadFailed(DWORD now)
    {
        if (!launch.mask) return;
        releaseStart();
        launch.failed=true;
        launch.pending=false;
        say(now,menu.selected.newGame() ? "Cannot start New Game." : "Cannot load the selected slot 8.");
    }
    void settingsFrame(HMODULE self,PlayerSettings& profile)
    {
        if (!profile.initialized())
        {
            wchar_t path[MAX_PATH]{};
            const bool found=beside(self,L"GhostRunSA.ini",path);
            profile.load(found ? path : nullptr);
            developmentFlags(self);
        }
        profile.applyNickname(me);
    }
    // Read once at startup: the setup menus need them before any profile page.
    static void developmentFlags(HMODULE self)
    {
        wchar_t path[MAX_PATH]{};
        const bool found=beside(self,L"GhostRunSA.ini",path);
        // Development only until the native launch and finish are verified.
        tournamentsEnabled=found && GetPrivateProfileIntW(L"Development",L"RaceTournaments",0,path)==1;
        tournament::autoLaunch=!found || GetPrivateProfileIntW(L"Development",L"RaceAutoLaunch",1,path)!=0;
    }
    bool browseFrame(HMODULE self,LobbyBrowser& browser)
    {
        if (!browser.open() || net.online() || pending) return false;
        wchar_t settings[MAX_PATH]{};
        if (!beside(self,L"GhostRunSA.ini",settings)) return false;
        auto job=browser.pump<Session>(settings,protocol);
        if (!job) return false;
        toggle(self,std::move(job));
        return true;
    }
    void pausePlayers(DWORD now,TitleMenu& t,const RunnerNames& roster) const
    {
        t.players=0;
        if (!net.online() || net.joining())
        {
            t.playerSummary[0]=t.roomSummary[0]=t.segmentSummary[0]=0;
            t.showRoomSummary=false;
            return;
        }
        t.host=!net.slot;
        t.hostOnly=hostOnly;
        t.running=lobby.inRace();
        listPlayers(now,t,roster,outgoing);
    }
    template<class Clipboard=invite::Clipboard,class Storage=LobbyStorage>
    void titleFrame(HMODULE self,DWORD now,TitleMenu& t,TitleMenu::Action action) noexcept
    {
        try
        {
            if (t.page==TitleMenu::Profile) settingsFrame(self,t.profile);
            // Read other runners' characters here, not during a race.
            for (const auto& peer:net.tracks)
                if (peer.active(now)) characterModels.get(peer.character);
            if (t.page==TitleMenu::Directory)
            {
                if (!browseFrame(self,t.browser))
                {
                    t.row=t.browser.row;
                    return;
                }
                t.show(TitleMenu::Room);
                t.beginConnection(now);
            }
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
            strcpy_s(t.lobbyName,lobbyName);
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
            else if (net.relayQuiet(now)) strcpy_s(t.status,"Relay not answering");
            else if (!host && !net.tracks[0].active(now) && now-t.requestedAt>=300)
                strcpy_s(t.status,"Waiting for host...");
            else if (t.page==TitleMenu::Room && (!host || now-noticeAt>=5000 || !notice || strcmp(t.status,notice))) t.status[0]=0;
            const auto& leader=net.tracks[0];
            const auto& clock=leader.current.control;
            auto& files=net.publication;
            if (!host && leader.active(now))
            {
                menu.update(0,net.slot,clock.runners!=0,clock.segment);
                menu.mismatch=clock.setup!=setupId(clock.segment);
                receive<Storage>(clock,action==TitleMenu::Retry,clock.runners!=0);
                t.editor.draft=menu.selected;
                t.editor.guest=true;
                t.hasReference=clock.files.hasReference();
            }
            if (action==TitleMenu::ToggleRole) toggleRole();
            if (action==TitleMenu::Edit && (!host || (!lobby.active() && !launch.mask)))
            {
                if (host)
                {
                    if (!t.dirty && menu.selected.first)
                    {
                        t.editor.draft=menu.selected;
                        t.editor.packs=menu.packs;
                        t.editor.choice=menu.selectedChoice;
                        t.editor.savedDraft=menu.savedDraft;
                        t.editor.savedChoice=menu.savedChoice;
                    }
                    packs::refresh(self,t.editor);
                    listReferences(self,t);
                }
                if (host || menu.selected.first) t.show(TitleMenu::Setup);
            }
            bool republish=false;
            if (host && !lobby.active() && !launch.mask && t.edited)
            {
                t.edited=false;
                editingSetup=true;
                t.editor.result=saves::Result::None;
                files={};
                net.transfer={};
                menu={};
                republish=true;
            }
            if (host && !lobby.active() && !launch.mask && action==TitleMenu::Publish && t.page==TitleMenu::Setup)
                republish=publish<Storage>(self,t) || republish;
            t.describeSetup();
            t.retry=!host && files.failed;
            t.progress[0]=0;
            t.shareRequired=host && (editingSetup || dropped || (menu.selected.first && !menu.confirmed));
            if (t.shareRequired) strcpy_s(t.progress,t.editor.result==saves::Result::Protected ?
                "Slot 8 protected. Back up your save before sharing again." : "Share the segment before starting.");
            else if (!host && menu.mismatch) strcpy_s(t.progress,"Setup mismatch. Check your build");
            else if (t.retry && files.nativeError) strcpy_s(t.progress,"Check replay.rep and retry download.");
            else if (t.retry) strcpy_s(t.progress,menu.result==saves::Result::Protected ?
                "Slot 8 protected. Back it up before retrying." : "Transfer failed. Choose Retry download.");
            else if (files.offer.length && !files.installed)
            {
                if (files.verified) strcpy_s(t.progress,"Files verified. Waiting for the run to end.");
                else sprintf_s(t.progress,"Receiving %s   %lu%%",files.offer.native || t.hasReference ? "save and replay" : "save",
                    100*files.received/files.offer.count());
            }
            const bool synced=host || (leader.active(now) && clock.epoch && clock.phase==Phase::Lobby &&
                clock.segment==menu.selected && clock.setup==setupId(menu.selected));
            const bool eligible=synced && !editingSetup && !dropped && (!menu.selected.first ||
                (menu.confirmed && (hostOnly || menu.selected.newGame() || files.installed)));
            State idle{};
            idle.presence=hostOnly ? Presence::Organizer : Presence::Title;
            idle.holding=1;
            sign(idle);
            const bool solo=action==TitleMenu::Solo && t.page==TitleMenu::Room && !lobby.active() && !launch.mask &&
                !hostOnly && host && roster(now)==1 && eligible;
            const unsigned command=action==TitleMenu::ToggleReady ? CmdReady :
                action==TitleMenu::Stop ? CmdStop : action==TitleMenu::Reset ? CmdReset :
                (action==TitleMenu::Start || (solo && menu.selected.first)) ? CmdStart : 0;
            idle.control=raceTick(now,command,idle.presence,eligible,republish,true);
            signal(idle);
            if (host && files.installed) files.revision=idle.control.revision;
            t.hostOnly=hostOnly;
            t.racing=lobby.active();
            t.running=lobby.inRace();
            t.preparing=launch.mask!=0;
            t.canStart=lobby.startable() || canLaunch(now);
            t.canReady=!hostOnly && eligible && !t.racing && !t.preparing;
            if (t.preparing) strcpy_s(t.progress,"Loading segment. Waiting for all runners.");
            t.ready=idle.control.ready!=0;
            outgoing=idle;
            haveState=true;
            net.sendState(now,idle,idle.control.phase==Phase::Returning || (host && (command&(CmdStart|CmdReset|CmdStop))));
            RunnerNames roster=names;
            for (int i=0;i<capacity;++i)
            {
                if (i!=net.slot && !net.tracks[i].active(now)) continue;
                const auto& runner=i==net.slot ? me : net.tracks[i].current.name;
                if (runner[0]) roster[i]=runner;
            }
            uniqueNames(roster);
            if (hostOnly)
            {
                standings={};
                if (t.running) updateStandings(now,idle.control,roster,Route(menu.selected,legIndex()));
            }
            listPlayers(now,t,roster,idle);
            t.soloSlot=menu.confirmed && menu.selected.first;
            if (loadRequested() || (solo && !menu.selected.first)) t.show(TitleMenu::Closed);
            else if (solo && !t.preparing) strcpy_s(t.status,"Cannot start. Check game hooks and segment.");
            else if (notice && now-noticeAt<5000 && launch.stopped) strcpy_s(t.status,notice);
        }
        catch (...) { t.clearCode(); strcpy_s(t.status,"Room operation failed."); }
    }
    int countdown(DWORD now) const { return gate.failed ? -1 : lobby.countdown(now,net.slot); }
    bool blockingMovement() const { return net.online() && grid.pending(); }
    bool frozen(DWORD now)
    {
        if (grid.expired(now))
        {
            if (launch.mask) launch.failed=true;
            grid={};
            gate={};
            lobby.withdraw(net.slot);
            notice=menu.selected.newGame() ? "New Game timed out. Start again." : loadingWeapons ? "Weapon load timed out. Reload slot 8." :
                "Start timed out. Reload slot 8.";
            loadingWeapons=false;
            noticeAt=now;
        }
        // A race list leg releases the native countdown early by the game
        // time it has left, so its 3-2-1 runs with the shared one and its GO
        // lands on the shared GO on every PC.
        if (gate.frozen(now) && nativeLead && inSeries() && armedLeg==series.leg &&
            lobby.elapsedAt(now)>=-LONG(nativeLead)) return false;
        return (grid.held() && courseToPrepare()<0) || gate.frozen(now);
    }
    // For the phase 1 tournament adapter: the native course this PC must
    // prepare now, or -1. The world runs (scripts and streaming) until the
    // adapter holds the grid just before native GO and calls courseArmed.
    int courseToPrepare() const
    {
        if (hostOnly || !inSeries() || !launch.mask || !grid.held() || armedLeg==series.leg) return -1;
        return series.plan.leg(series.leg-1);
    }
    // Retries run on the original clock and never arm another shared grid.
    bool canPractice() const
    {
        if (!net.online()) return menu.confirmed && practiceRace() && !grid.pending();
        return lobby.inRace() && lobby.isReady() && gate.applied() && !cheatDnf;
    }
    int courseToLaunch() const
    {
        if (retryCourse<0) return courseToPrepare();
        return canPractice() ? retryCourse : -1;
    }
    void retryAccepted() { retryCourse=-1; }
    tournament::PracticeStart pendingPlacement() const
    {
        // Wait for GO so an automatic stadium fade cannot stall grid setup.
        return canPractice() ? placement : tournament::PracticeStart{};
    }
    void placementDone(DWORD now,bool success)
    {
        placement={};
        if (!success) say(now,"Cannot move CJ. Reload the practice save.");
    }
    // True once after a race list ends complete: the plugin opens the lobby.
    bool takeLobbyRequest() { const bool r=lobbyRequested; lobbyRequested=false; return r; }
    // lead: game ms from now to the native GO, at most the 3 s countdown.
    void courseArmed(BYTE leg,DWORD lead=0)
    {
        if (courseToPrepare()>=0 && leg==series.leg) { armedLeg=leg; nativeLead=(std::min)(lead,DWORD(3100)); }
    }
    DWORD nativeLead{};
    // The automatic launch's status for the race label (null when the
    // runner goes to the marker by hand), and its failure.
    tournament::CourseLauncher courseLauncher;
    const char* preparing{};
    void courseFailed(DWORD now,const char* why)
    {
        if (retryCourse>=0)
        {
            retryCourse=-1;
            say(now,why);
            return;
        }
        if (courseToPrepare()<0) return;
        char message[48]{};
        sprintf_s(message,"%.30s. Free roam.",why);
        stopRun(now,message);
        if (net.slot>0) launch.failed=true;
    }
    BYTE currentLeg() const { return inSeries() ? series.leg : 0; }
    // Races each seat has finished in the current list, the current one
    // counting once its finish shows on the board. Null outside a list.
    const ListProgress* listProgress() const
    {
        if (!inSeries()) return nullptr;
        progress={};
        progress.total=BYTE(series.plan.legs());
        for (int slot=0;slot<capacity && slot<8;++slot)
            for (unsigned leg=1;leg<=progress.total;++leg)
                if (const DWORD t=referee.time(leg,slot)) { ++progress.done[slot]; progress.time[slot]+=t-1; }
        // The current race counts from its finish on the board, before the
        // referee accepts it.
        for (unsigned i=0;i<standings.count;++i)
        {
            const auto& row=standings.rows[i];
            if (row.slot<8 && row.progress.completed && !row.progress.manual && !referee.time(series.leg,row.slot) &&
                progress.done[row.slot]<progress.total)
            {
                ++progress.done[row.slot];
                progress.time[row.slot]+=row.progress.split;
            }
        }
        return &progress;
    }
    // Per-leg times of the current or last race list, kept for results.
    const RaceListReferee& raceList() const { return referee; }
    void restarting(DWORD now=GetTickCount())
    {
        placement={};
        retryCourse=-1;
        courseLauncher={};
        preparing=nullptr;
        if (launch.dispatched && launch.plan.newGame()) launch.freshWorld=true;
        retryRound=!menu.selected.newGame() && net.online() && !hostOnly && lobby.inRace() && lobby.isReady() &&
            gate.applied() && canLoad() ? lobby.round() : 0;
        if (retryRound && haveState)
        {
            // The game does no networking while reading the save.
            State retry=outgoing;
            retry.signal=RunSignal::Retrying;
            retry.sub={};
            retry.holding=1;
            if (!net.slot) retry.control.elapsed=lobby.elapsedAt(now);
            try { net.sendState(now,retry,true); }
            catch (...) { /* The local load still needs verification. */ }
        }
        grid={};
        if (!retryRound) { gate={}; tracker={}; armedLeg=0; }
        loadingWeapons=false;
        notice=nullptr;
        lobby.withdraw(net.slot);
        haveState=false;
        menu.visible=false;
        // GenericLoad can block the main thread. Withdraw before the stall
        // even when a regular snapshot was sent less than 50 ms ago.
        if (net.online() && !net.joining() && !lobby.active())
        {
            try
            {
                State loading{};
                loading.presence=hostOnly ? Presence::Organizer : Presence::Loading;
                loading.holding=1;
                sign(loading);
                loading.control=lobby.update(now,net.slot,net.tracks,false,false,false,
                    false,menu.selected,loading.presence,false,net.publication.offer,false,
                    inSeries() ? series.runners : 0);
                signal(loading);
                net.sendState(now,loading,true);
            }
            catch (...) { notice="Could not announce loading."; noticeAt=now; }
        }
    }
    bool awaitingNewGame() const
    {
        return launch.mask && launch.dispatched && launch.freshWorld && !launch.failed;
    }
    void newGameFrame(DWORD now)
    {
        if (!awaitingNewGame()) return;
        // GTA creates CJ while the frontend is still closing. Code pause
        // would block the very update that dismisses it and clears user
        // pause. Take the hold at the first world tick after both clear.
        BYTE menuActive{},userPause{};
        if (!readAt(0xBA67A4,0,menuActive) || menuActive ||
            !readAt(0xB7CB49,0,userPause) || userPause) return;
        if (!canLoad() || !(launch.plan==menu.selected)) { loadFailed(now); return; }
        launch.dispatched=false;
        sampleCheats(true);
        grid.hold(now,menu.selected);
    }
    bool expectsLoad() const
    {
        return !menu.selected.newGame() && loadHook && !hostOnly && (!lobby.active() || retryRound) && menu.confirmed && menu.selected.first &&
            (net.online() || menu.selected.settings.custom() || practiceRace());
    }
    void loaded(DWORD now,bool matched)
    {
        if (retryRound)
        {
            if (matched && expectsLoad() && lobby.resumeRunner(retryRound,net.slot))
            {
                sampleCheats(true); // Reload the baseline, retain any DNF.
                tracker.retry(DWORD(lobby.elapsedAt(now)));
                if (!cheatDnf && tracker.current().completed<Route(menu.selected,legIndex()).count) queuePractice(true);
            }
            else
            {
                gate={};
                tracker={};
                say(now,"Different save. Watching this race.");
            }
            retryRound=0;
            return;
        }
        if (launch.mask && (!launch.dispatched || !matched || !expectsLoad()))
        {
            loadFailed(now);
            return;
        }
        launch.dispatched=false;
        if (!expectsLoad()) return;
        if (matched)
        {
            sampleCheats(true);
            if (net.online()) queuePractice(false);
            grid.begin(now,menu.selected);
        }
        else
        {
            notice="Load did not match the selected slot 8.";
            noticeAt=now;
        }
    }
    bool needsApproval() const { return menu.selected.settings.custom() && !menu.confirmed; }

    // Driven by the game thread's message pump even when GTA stops
    // rendering on Alt-Tab. Never sample game memory or synthesize input.
    void backgroundFrame(DWORD now) noexcept
    {
        if (!net.online()) return;
        try
        {
            net.poll(now);
            if (!haveState || !net.due(now)) return;
            State idle=outgoing;
            if (!net.slot && lobby.inRace()) idle.control.elapsed=lobby.elapsedAt(now);
            idle.holding=1;
            net.sendState(now,idle);
            mirror.frame(now,idle);
        }
        catch (...) { /* Retry on the next timer or world frame. */ }
    }

    // Escape can suppress Render2dStuff. Keep the last live pose and split,
    // but advance the host clock even when GTA's simulation is paused.
    void pausedFrame(DWORD now)
    {
        if (lobby.inRace()) backgroundFrame(now);
    }

    const char* raceLabel() const
    {
        if (cheatDnf && lobby.inRace()) return "DNF   Cheat used";
        if (notice) return notice;
        if (launch.mask && inSeries())
        {
            const auto* course=tournament::course(series.plan.leg(series.leg-1));
            // Longest: "Race 25/25   " + 18 + "   " + 13 = 47 of 47.
            const bool drive=courseToPrepare()>=0 && course;
            char where[16]{};
            if (drive) sprintf_s(where,"%.13s",preparing ? preparing : "");
            if (drive && !preparing) sprintf_s(where,"%s marker",tournament::venueShort[course->venue]);
            sprintf_s(downloadLine,"Race %u/%u   %.18s%s%s",unsigned(series.leg),series.plan.legs(),
                course ? course->name : "",drive ? "   " : "",where);
            return downloadLine;
        }
        if (retryCourse>=0 && preparing && courseLauncher.current()!=tournament::CourseLauncher::Waiting)
        {
            sprintf_s(downloadLine,"Retry   %.18s   %.13s",tournament::course(retryCourse)->name,preparing);
            return downloadLine;
        }
        const auto start=pendingPlacement();
        if (start.truckLevel)
        {
            sprintf_s(downloadLine,"Trucking L%u   Exit vehicle to return",unsigned(start.truckLevel));
            return downloadLine;
        }
        if (start.where.z!=0 || retryCourse>=0) return "Return to start. Exit your vehicle.";
        if (launch.mask) return "Loading segment. Waiting for all runners.";
        if (grid.pending() && loadingWeapons) return "Loading starting weapons";
        if (!net.online()) return nullptr;
        if (net.publication.nativeError) return "Check replay.rep and retry in GhostRun.";
        if (net.publication.failed) return menu.result==saves::Result::Protected ?
            "Slot 8 protected. Back it up and retry." : "Transfer failed. Retry with Download host's save.";
        if (net.publication.offer.length && !net.publication.installed)
            return net.publication.verified ? "Files verified. Waiting for the run to end." : "Receiving shared files...";
        if (!hostOnly && !hooksReady) return "Countdown unavailable: hook conflict";
        if (dropped) return "Custom save cleared. Share it again in setup.";
        if (!lobby.active() && menu.autoApply && menu.downloaded>=0 && menu.downloaded<100)
        {
            sprintf_s(downloadLine,"Downloading host's save  %d%%",menu.downloaded);
            return downloadLine;
        }
        if (menu.mismatch) return "Route mismatch. Match host ASI and pack.";
        if (!lobby.active() && menu.selected.first)
        {
            if (!hostOnly && !loadHook) return "Game start hook unavailable";
            if (!menu.confirmed && menu.selected.newGame()) return "Waiting for the New Game route.";
            if (!menu.confirmed) return menu.selected.source ?
                (net.slot>0 ? "GhostRun > Download host's save" : "GhostRun > Share my save + prepare slot 8") :
                "GhostRun > Prepare slot 8";
            if (grid.pending()) return "Waiting for the fade to clear";
            if (menu.selected.newGame() && !hostOnly && !grid.held())
                return net.slot ? (lobby.isReady() ? "READY   Waiting for host" : "F9 READY   New Game") :
                    "F10   Start New Game";
            if (!hostOnly && !grid.held()) return net.slot ? (lobby.isReady() ?
                "READY   Waiting for host" : "F9 READY   Host starts the load") : "F10   Load and start segment";
        }
        if (!lobby.active() && needsApproval()) return "Prepare slot 8 to accept the settings";
        if (gate.failed) return net.slot ? "Start missed. Wait for host reset." :
            "Start missed. Reset the race in F6.";
        if (const char* list=listLabel()) return list;
        return standings.finish[0] ? standings.finish : lobby.label();
    }
    // "1/3   Waiting for 2 runners   Next up Dam Rider" once this runner
    // finished a leg.
    const char* listLabel() const
    {
        if (inSeries() && lobby.inRace() && referee.leg()==series.leg &&
            (hostOnly || (referee.finished() & (1<<net.slot))))
        {
            const int waiting=referee.waiting();
            char wait[32]{};
            if (waiting) sprintf_s(wait,"   Waiting for %d runner%s",waiting,waiting==1 ? "" : "s");
            const auto* next=series.leg<series.plan.legs() ? tournament::course(series.plan.leg(series.leg)) : nullptr;
            sprintf_s(legLine,"%u/%u%s%s%.24s",unsigned(series.leg),series.plan.legs(),wait,
                next ? "   Next up " : "",next ? next->name : "");
            return legLine;
        }
        return nullptr;
    }
    const char* label() const { return status; }
    MenuContext context(const Replay& replay,bool hud,bool details) const
    {
        MenuContext c{};
        c.link=pending || net.joining() ? MenuContext::Connecting :
            net.online() ? MenuContext::Online : MenuContext::Offline;
        c.host=net.slot==0;
        c.canChangeRole=canChangeRole();
        c.hostOnly=hostOnly;
        c.roomFile=roomFile;
        c.roomCode=roomCode && !*lobbyName;
        c.copyStatus=copyStatus;
        c.racing=lobby.active();
        c.running=lobby.inRace();
        c.ready=lobby.isReady();
        c.canReady=!hostOnly && hooksReady && !editingSetup && !dropped && !menu.mismatch && !needsApproval() &&
            (!menu.selected.first || grid.held() || (net.slot>0 && canLoad()));
        c.autoLoad=canLoad();
        c.preparing=launch.mask!=0;
        c.canStop=grid.held() || grid.pending() || c.preparing || (c.host && !launch.stopped && c.autoLoad && !mayLaunch);
        c.canStart=!c.preparing && (lobby.startable() || mayLaunch);
        if (c.running && c.ready && !gate.failed && !cheatDnf && menu.selected.first)
        {
            const Route route(menu.selected,legIndex());
            const auto p=tracker.current();
            c.finishable=!p.manual && route.canFinish(p.completed);
        }
        const auto& sel=menu.selected;
        c.canPrepare=sel.first && !sel.newGame() && !launch.mask && !lobby.active() && !menu.mismatch &&
            (!net.publication.offer.length || net.publication.failed);
        c.download=net.online() && net.slot>0 && sel.first && !sel.newGame();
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
        if (s.activity==Tournament)
        {
            const auto* first=tournament::course(s.leg(0));
            sprintf_s(c.segment,"%u %s   %.24s",s.legs(),s.legs()==1 ? "race" : "races",first ? first->name : "");
        }
        else if (s.customChiliad()) s.chiliadLabel(c.segment);
        else if (s.order.count) sprintf_s(c.segment,"%u custom splits",unsigned(s.order.count));
        else if (s.activity==Challenges) strcpy_s(c.segment,challenge::title(s.last));
        else if (s.activity==RaceWin) strcpy_s(c.segment,raceGoalName(s.last));
        else if (s.activity==Trucking && s.source==packSource && practiceSave(s.hash)==Practice::Race)
            sprintf_s(c.segment,"Trucking L%u (%u)",1u+s.settings.truckOffset,unsigned(s.last));
        else if (s.activity) sprintf_s(c.segment,"%s  %u",goals[s.activity].name,unsigned(s.last));
        else if (s.first) sprintf_s(c.segment,"%03u - %03u",unsigned(s.first),unsigned(s.last));
        return c;
    }
    const radar::Markers& radarMarkers() const noexcept { return markers; }
    bool referencePose(DWORD now,BYTE area,Sample& pose) const
    {
        return net.online() && net.publication.installed && lobby.inRace() &&
            net.publication.replay.pose(DWORD(lobby.elapsedAt(now)),area,pose);
    }
    // GTA skips Render2dStuff during a full camera fade. The simulation
    // tick must also carry mission passes and network updates after GO.
    bool newGameStarting() const
    {
        return menu.selected.newGame() && !hostOnly && (awaitingNewGame() || grid.held());
    }
    bool needsFadeStep() const
    {
        if (newGameStarting()) return true;
        float fade{};
        return lobby.inRace() &&
            readAt(0xB6FC24,0,fade) && fade>=255.f;
    }
    enum class Screen { Gameplay, Paused, GhostRun, Fade };
    template<class Calls=WeaponCalls,class Clipboard=invite::Clipboard,class Storage=LobbyStorage>
    void fadeStep(HMODULE self,DWORD now,const Sample& viewer,uintptr_t entity,Overlay& overlay,const Replay& replay)
    {
        newGameFrame(now);
        // A cutscene can temporarily remove the vehicle. Keep sending the
        // last valid pose while the mission script advances behind the fade.
        if (entity && !validPose(encode(viewer))) entity=0;
        frame<Calls,Clipboard,Storage>(self,now,0,viewer,entity,overlay,replay,false,Screen::Fade);
    }
    template<class Calls=WeaponCalls,class Clipboard=invite::Clipboard,class Storage=LobbyStorage>
    void frame(HMODULE self, DWORD now, unsigned pressed, const Sample& viewer, uintptr_t entity,
               Overlay& overlay, const Replay& replay, bool hud,Screen screen=Screen::Gameplay) noexcept
    {
        try
        {
            standings={};
            const bool paused=screen==Screen::Paused || screen==Screen::GhostRun;
            const bool native=paused || !entity;
            if (retryRound) loaded(now,false); // New Game skipped GenericLoad.
            if (pressed&CmdExport)
            {
                SYSTEMTIME date{};
                GetLocalTime(&date);
                wchar_t name[48]{},path[MAX_PATH]{};
                swprintf_s(name,L"GhostRun-%04u%02u%02u-%02u%02u%02u.grr",date.wYear,date.wMonth,date.wDay,
                    date.wHour,date.wMinute,date.wSecond);
                say(now,beside(self,name,path) && share::save(path,replay) ?
                    "Reference saved for the title lobby." : "Could not save replay. Check the take and folder.");
            }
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
                strcpy_s(status,net.relayQuiet(now) ? "RELAY NOT ANSWERING" :
                    now-joinStarted<10000 ? "JOINING ROOM..." : "NO ANSWER. IS THE HOST ONLINE?");
                return;
            }
            joinStarted=0;
            if (pressed & CmdRole) toggleRole();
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
            const Segment remote=net.slot>0 && (host.active(now) || lobby.inRace() || launch.mask || grid.held() || grid.pending()) ?
                host.current.control.segment : Segment{};
            // If the host changes the selection on the exact keypress frame,
            // require a new local Enter press after the new checkpoint was drawn.
            if (net.slot>0 && !(remote==menu.selected))
            {
                pressed&=~unsigned(SegmentMenu::Apply|CmdPrepare|CmdReady);
                net.transfer={};
            }
            menu.update(pressed,net.slot,lobby.active() || launch.mask,remote);
            if ((pressed&SegmentMenu::Menu) && menu.visible && !menu.guest) packs::refresh(self,menu);
            menu.mismatch=net.slot>0 && host.active(now) && host.current.control.setup!=setupId(remote);
            if (menu.mismatch) menu.confirmed=false;
            if (net.slot>0 && (!host.active(now) || host.current.control.runners))
                pressed&=~unsigned(SegmentMenu::Apply|CmdPrepare);
            // Prepare in the main menu: a host sharing a save confirms by
            // the row's own label, as Enter on "Share my save" does.
            const bool prepareSlot=(pressed&CmdPrepare)!=0;
            if (prepareSlot && menu.selected.source && net.online() && net.slot==0) pressed|=SegmentMenu::Ctrl;
            const bool shared=net.slot>0 && host.active(now) && host.current.control.files.length;
            if (net.slot>0 && host.active(now))
                receive<Storage>(host.current.control,prepareSlot || (pressed&SegmentMenu::Apply),
                    host.current.control.runners!=0 || (native && screen!=Screen::GhostRun));
            const auto& plan=prepareSlot ? menu.selected : menu.draft;
            const bool ownSave=net.slot<=0 && !lobby.active() && !launch.mask && screen!=Screen::Paused && plan.first &&
                (prepareSlot || (menu.visible && !menu.editingOrder && (pressed&SegmentMenu::Apply) &&
                 !(pressed&(SegmentMenu::Menu|SegmentMenu::Order|SegmentMenu::Left|SegmentMenu::Right))));
            const bool fresh=ownSave && plan.newGame();
            const bool packed=ownSave && !fresh && (!plan.source ||
                (plan.source==packSource && (!net.online() || (pressed&SegmentMenu::Ctrl))));
            const bool sharing=ownSave && !fresh && !packed && net.slot==0 && !mirror.active() && (pressed&SegmentMenu::Ctrl);
            share::Bytes nativeReplay;
            const bool readable=!sharing || Storage::currentReplay(nativeReplay);
            if (!readable) say(now,"Cannot read replay.rep. Check file and retry.");
            bool changed=!packed && screen!=Screen::Paused && !shared && readable && menu.apply(pressed,net.transfer,prepareSlot);
            if (fresh) changed=selectNewGame(plan);
            else if (packed)
            {
                if (prepareSlot) { menu.draft=menu.selected; menu.choice=menu.selectedChoice; }
                changed=applyPack<Storage>(self,menu);
            }
            else if (sharing && readable && menu.confirmed && net.transfer.verified && net.transfer.block)
            {
                // Re-share even if the save and segment are identical. The
                // host can swap replay.rep between attempts.
                share::Publication next;
                if (next.publish(*net.transfer.block,{},nativeReplay))
                {
                    net.publication=std::move(next);
                    editingSetup=false;
                    changed=true;
                }
                else
                {
                    net.publication={};
                    editingSetup=true;
                    menu.confirmed=false;
                    menu.result=saves::Result::Failed;
                }
            }
            else if (!net.slot && (changed || (editingSetup && menu.confirmed && (prepareSlot || (pressed&SegmentMenu::Apply)))))
            {
                net.publication={};
                editingSetup=false;
            }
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
                    if (launch.mask) launch.failed=true;
                    notice="Weapons unavailable. Check setup and reload.";
                    noticeAt=now;
                }
                else loadingWeapons=state==WeaponStatus::Loading;
            }
            float fade{};
            const bool clear=!native && !loadingWeapons && (grid.pending() || grid.held()) &&
                (menu.selected.newGame() || (readAt(0xB6FC24,0,fade) && fade==0.f));
            // A verified runner can visit the pause menu without losing
            // the grid hold. Never complete a fade or grant weapons here.
            // A race list leg arms on the native countdown of the selected
            // course (L49 7-10). From then on the grid hold freezes it until
            // the shared GO. Unverified live.
            if (!native)
                if (const int course=courseToPrepare(); course>=0)
                {
                    // Arm from state 8 (the native "3"), once G6960 holds the
                    // next step's deadline. Live: each step is about 1008 ms
                    // of game time and GO follows the last deadline by ~12 ms.
                    Observation race{};
                    int deadline{},clock{};
                    if (observeTournament(course,race) && race.value>native::Countdown &&
                        race.value<=native::LastCount && readAt(0xA49960,4*native::countdownDeadline,deadline) &&
                        readAt(native::gameTimer,0,clock))
                        courseArmed(series.leg,DWORD(std::clamp(deadline-clock,0,1008)+
                            (native::LastCount-race.value)*1008+12));
                }
            const bool arrived=grid.update(now,menu.selected,menu.confirmed,
                clear || (grid.held() && (paused || inSeries())));

            if (!net.online())
            {
                if (arrived)
                {
                    grid={};
                    if (practiceRace()) queuePractice(true);
                    notice=applyConditions<Calls>(menu.selected.settings) ?
                        "Practice settings applied" : "Practice settings failed. Reload slot 8.";
                    noticeAt=now;
                }
                strcpy_s(status,pending ? (now-pendingSince<8000 ? "CONNECTING..." :
                    "RELAY LOOKUP SLOW. CHECK THE NAME") :
                    failed ? "CONNECT FAILED: CHECK ROOM FILE OR RELAY" : "");
                return;
            }
            if (!paused) cache.beginLiveFrame();
            // Native replay frames keep the last live door, like the last live pose.
            if (!native)
            {
                viewerArea=viewer.area;
                viewerDoor=viewer.area ? doorOf(entity) : 0;
            }
            // Opening pause still withdraws a gameplay vote. A guest who
            // explicitly clicks Ready here can accept a fresh load, just
            // like a title-screen guest. Never count pause as a loaded world.
            const bool pausedGuest=paused && net.slot>0 && !lobby.active() && !launch.mask &&
                (pauseVote || (screen==Screen::GhostRun && (pressed&CmdReady))) &&
                (!menu.selected.first || canLoad());
            const bool eligible=!editingSetup && !dropped && !menu.mismatch && !needsApproval() &&
                (hostOnly ? (!menu.selected.first || menu.confirmed) :
                 hooksReady && (pausedGuest || (!native && (!menu.selected.first || grid.held() || (net.slot>0 && canLoad())))));
            const bool counting=lobby.active() && !lobby.inRace();
            const bool manual=(pressed&CmdFinish)!=0;
            const auto presence=hostOnly ? Presence::Organizer : paused && (!lobby.inRace() || finishPending || (pressed&(CmdReset|CmdStop))) ? Presence::Title :
                grid.pending() && !lobby.active() ? Presence::Loading : Presence::World;
            auto control=raceTick(now,pressed,presence,eligible,changed,paused);
            pauseVote=pausedGuest && control.ready;
            mayLaunch=canLaunch(now);
            const bool transition=control.phase==Phase::Returning || (!net.slot && (pressed&(CmdStart|CmdReset|CmdStop)));
            if (counting && !lobby.active() && !launch.mask && !notice)
            {
                notice="Start cancelled. Check roster and ready up.";
                noticeAt=now;
            }
            if (!paused && (control.ready || lobby.active())) notice=nullptr;
            if (lobby.inRace()) grid={};
            const Route route(menu.selected,legIndex());
            const auto elapsed=lobby.elapsedAt(now);
            const BYTE mask=lobby.participants();
            const bool participating=control.ready && (mask & (1<<net.slot));
            gate.update(now,control.epoch,elapsed,participating,
                control.ready!=0,!needsApproval(),menu.selected,!native,applyConditions<Calls>);
            // Check before scoring so a cheat and a finish in the same
            // frame cannot earn a time. Leave an earned finish alone.
            const auto prior=tracker.current();
            const bool scoring=participating && !gate.failed && lobby.inRace() && route.count;
            if (scoring && !cheatDnf && !prior.manual && (!route.autoFinish || prior.completed<route.count))
                sampleCheats();
            auto local=tracker.tick(now,control.epoch,menu.selected,route,elapsed,
                participating && !gate.failed && !cheatDnf,native && screen!=Screen::Fade,manual);
            if (scoring && cheatDnf) local.dnf=1;
            if (scoring && !cheatDnf && local.completed<route.count &&
                (((menu.selected.activity==RaceWin || menu.selected.activity==Tournament) && local.failures>prior.failures) ||
                 (menu.selected.activity==Trucking && local.completed>prior.completed) ||
                 (menu.selected.downhill() && (local.completed>prior.completed || local.failures>prior.failures))))
                queuePractice(true);
            if (local.dnf || (scoring && local.completed>=route.count)) { placement={}; retryCourse=-1; }
            updateStandings(now,control,shown,route,local,participating);
            if (net.due(now) || transition || finishPending)
            {
                if (presence!=Presence::World)
                {
                    outgoing={};
                    outgoing.presence=presence;
                    haveState=true;
                }
                else if (!native) capture(entity,viewer);
                if (haveState)
                {
                    outgoing.control=control;
                    if (net.slot>0 && !control.ready && control.epoch && !lobby.active() &&
                        !menu.mismatch && menu.selected.source && net.transfer.hash==menu.selected.hash)
                        outgoing.control.request=net.transfer.request();
                    if (gate.failed) outgoing.control.ready=0;
                    outgoing.progress=local;
                    outgoing.sub=presence==Presence::World && outgoing.control.ready ? tracker.currentSub() : SubProgress{};
                    if (route.school) setWireTest(outgoing,tracker.currentTest());
                    sign(outgoing);
                    outgoing.holding=BYTE(native || presence!=Presence::World);
                    signal(outgoing);
                    net.sendState(now,outgoing,transition || finishPending);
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
                if (screen==Screen::Fade || peer.current.presence!=Presence::World || peer.current.signal==RunSignal::Retrying) continue;
                // Pause has no local world sample. Keep the full map live from
                // network poses without reading the player's ped or models.
                if (paused)
                {
                    if (!peer.current.actor.area || sameRoom(viewerArea,viewerDoor,peer.current.actor.area,peer.current.door))
                        markers.add(peer.pose(now),i,peer.color);
                    continue;
                }
                if (!sameRoom(viewer.area,viewerDoor,peer.current.actor.area,peer.current.door)) continue;
                if (!native) markers.add(peer.pose(now),i,peer.color);
                if (!overlay.remoteOpacity.percent || (!showNsfw && peer.nsfw(now))) continue;
                if (!bounded(peer.current.actor.position+viewer.position*-1,drawRange)) continue;
                IDirect3DDevice9* device{};
                if (!readAt(0xC97C28,0,device) || !device) continue;
                const DWORD tint=peer.color ? peer.color : Overlay::runnerColor(i+1);
                if (peer.current.entering)
                {
                    auto car=peer.pose(now,true);
                    prepare(car,peer,now,native);
                    overlay.draw(device,replay,now,viewer,&car,false,cache,nullptr,-(i+1),nullptr,nullptr,nullptr,tint);
                }
                auto actor=peer.pose(now);
                prepare(actor,peer,now,native);
                overlay.draw(device,replay,now,viewer,&actor,false,cache,nullptr,hud ? i+1 : -(i+1),nullptr,nullptr,nullptr,tint);
            }
            char label[16]{};
            runnerLabel(shown,net.slot,label);
            sprintf_s(status,"%s   %s   %d ONLINE",label,
                mirror.active() ? "DEMO" : hostOnly ? "HOST ONLY" : net.slot==0 ? "HOST" : net.tracks[0].active(now) ? "JOINED" : "WAIT",online);
            if (net.overTcp()) strcat_s(status,"   TCP");
            else if (net.relayQuiet(now)) strcat_s(status,"   NO RELAY");
            if (menu.selected.first)
            {
                char range[24];
                if (menu.selected.activity==Tournament) sprintf_s(range," %u RACES",menu.selected.legs());
                else if (menu.selected.activity==Challenges) sprintf_s(range," %.22s",challenge::title(menu.selected.last));
                else if (menu.selected.order.count) sprintf_s(range," %u SPLITS",unsigned(menu.selected.order.count));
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
            hostOnly=false;
            haveState=false;
            failed=true;
            gate={}; grid={}; launch={}; placement={}; retryCourse=-1;
            lobby={};
            strcpy_s(status,"LAN STOPPED");
        }
    }
};
}
