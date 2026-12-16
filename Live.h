#pragma once
#include "Lobby.h"
#include "Overlay.h"

namespace ghost::lan
{
// Use only existing local vehicle geometry. A peer can never request streaming,
// select an address, or cause a game entity to be constructed.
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

class Live
{
    Session net;
    Lobby lobby;
    MissionTracker tracker;
    Mirror mirror;
    Models cache;
    State outgoing{};
    bool haveState{}, failed{};
    DWORD scan{};
    char status[48]{};
    void toggle(HMODULE self)
    {
        failed=false;
        lobby={};
        tracker={};
        gate={}; held={};
        if (net.online())
        {
            mirror.close();
            net.close();
            cache.reset();
            outgoing={};
            haveState=false;
            return;
        }
        wchar_t file[MAX_PATH]{};
        auto n=GetModuleFileNameW(self,file,MAX_PATH);
        if (!n || n>=MAX_PATH) { failed=true; return; }
        auto slash=wcsrchr(file,L'\\');
        if (!slash || size_t(slash-file)+18>=MAX_PATH) { failed=true; return; }
        wcscpy_s(slash+1,MAX_PATH-size_t(slash-file)-1,L"GhostRunLAN.ini");
        if (GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND)
        {
            failed=!mirror.open(net);
            return;
        }
        Config cfg{};
        failed=!load(file,cfg) || !net.open(cfg);
        SecureZeroMemory(&cfg,sizeof(cfg));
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
    Segment held{};
    bool frozen(DWORD now) const { return held.first || gate.frozen(now); }
    void loaded(const char* path)
    {
        held={};
        if (!net.online() || lobby.active() || !menu.confirmed || !menu.selected.first) return;
        if (saves::loadedPractice(path,menu.selected)) held=menu.selected;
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
        if (!net.online()) return nullptr;
        if (!hooksReady) return "Countdown unavailable: hook conflict";
        if (!lobby.active() && menu.selected.first)
        {
            if (!loadHook) return "Save hook unavailable";
            if (!menu.confirmed) return "F4 then F11 to prepare slot 8";
            if (!held.first) return "Load slot 8 before F9";
        }
        if (needsApproval()) return "F4 then F11 to accept settings";
        if (gate.failed) return "Start settings missed. Reset race.";
        return standings.finish[0] ? standings.finish : lobby.label();
    }
    const char* label() const { return status; }
    void frame(HMODULE self, DWORD now, unsigned pressed, const Sample& viewer, uintptr_t entity,
               Overlay& overlay, const Replay& replay, bool hud) noexcept
    {
        try
        {
            standings={};
            const bool native=!entity;
            if (pressed & 8) toggle(self);
            if (net.online()) net.poll(now);
            const auto& host=net.tracks[0];
            const Segment remote=net.slot>0 && (host.active(now) || lobby.inRace() || held.first) ?
                host.current.control.segment : Segment{};
            // If the host changes the selection on the exact keypress frame,
            // require a new local F11 press after the new checkpoint was drawn.
            if (net.slot>0 && !(remote==menu.selected)) pressed&=~unsigned(SegmentMenu::Apply);
            menu.update(pressed,net.slot,lobby.active(),remote);
            const bool changed=menu.apply(self,pressed);

            if (!net.online())
            {
                strcpy_s(status,failed ? "F8 LAN CONFIG OR BIND ERROR" : "");
                return;
            }
            cache.beginLiveFrame();
            const bool ctrl=(pressed&32) && GetAsyncKeyState(VK_CONTROL)<0;
            if (!(held==menu.selected) || !menu.confirmed) held={};
            const bool canReady=hooksReady && !needsApproval() &&
                (!menu.selected.first || held.first);
            auto control=lobby.update(now,net.slot,net.tracks,canReady && (pressed&16)!=0,
                canReady && (pressed&32)!=0 && !ctrl,ctrl || changed,canReady);
            if (lobby.inRace()) held={};
            if (!net.slot) control.segment=menu.selected;
            const Route route(menu.selected);
            const auto elapsed=lobby.elapsedAt(now);
            const BYTE mask=lobby.participants();
            gate.update(now,control.epoch,elapsed,(mask & (1<<net.slot))!=0,
                control.ready!=0,!needsApproval(),menu.selected,!native,applyConditions);
            const auto local=tracker.tick(now,control.epoch,menu.selected,route,elapsed,
                (mask & (1<<net.slot))!=0,native);
            if (mask && elapsed>=0 && route.count)
            {
                standings.route=route;
                standings.local=net.slot;
                for (int i=0;i<capacity;++i)
                {
                    if (!(mask & (1<<i))) continue;
                    if (i==net.slot) standings.add(i,local,false);
                    else
                    {
                        const auto& track=net.tracks[i];
                        const bool missing=!track.active(now) || track.current.control.epoch!=control.epoch;
                        standings.add(i,missing ? Progress{} : track.current.progress,missing);
                    }
                }
                standings.rank();
                tracker.trace(standings.diagnostic);
            }
            const bool syncWeather=gate.following() && (!net.slot || !standings.finish[0]) && !native;
            if (syncWeather && net.slot && host.active(now) && !host.current.holding)
                setWeather(host.current.weather);
            if (net.due(now))
            {
                if (!native) capture(entity,viewer);
                if (haveState)
                {
                    outgoing.control=control;
                    outgoing.weather=syncWeather && !net.slot ? readWeather() : WeatherFrame{};
                    outgoing.progress=local;
                    outgoing.holding=BYTE(native);
                    net.sendState(now,outgoing);
                }
            }
            if (haveState) mirror.frame(now,outgoing);
            int online=1;
            for (int i=0;i<capacity;++i)
            {
                auto& peer=net.tracks[i];
                if (!peer.active(now)) continue;
                ++online;
                if (peer.current.actor.area!=viewer.area ||
                    !bounded(peer.current.actor.position+viewer.position*-1,200)) continue;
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
            sprintf_s(status,"P%d   %s   %d ONLINE   F4",net.slot+1,
                mirror.active() ? "DEMO" : net.slot==0 ? "HOST" : net.tracks[0].active(now) ? "JOINED" : "WAIT",online);
            if (menu.selected.first)
            {
                char range[16];
                sprintf_s(range," %03u-%03u",unsigned(menu.selected.first),unsigned(menu.selected.last));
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
            gate={}; held={};
            strcpy_s(status,"LAN STOPPED");
        }
    }
};
}
