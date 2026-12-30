#pragma once
#include "Missions.h"
#include <windows.h>

// Automatic launch of one tournament course on this PC: place the player on
// foot on the venue's marker so TRACE starts CPRACE, select the course in
// its menu (G352) and press accept (pad button 16) until L49 leaves 1. The
// grid then arms on the native countdown (Live::courseArmed). Pure logic:
// the plugin reads the game into Input and applies Action on the game thread
// right after CPad::UpdatePads.
namespace ghost::tournament
{
// Script marker centres (G562-573). The player stands about 1 m above them.
struct Marker { float x,y,z; };
// [Development] RaceAutoLaunch=0 leaves the marker and menu to the runner.
inline bool autoLaunch=true;
inline constexpr Marker markers[4]{
    {1766.134f,-1704.228f,12.473f},{-1922.922f,282.715f,40.039f},
    {1636.916f,912.948f,9.689f},{1701.690f,1649.193f,9.630f}};

// Positions are taken from the marker and bike globals in RaceStarts.
// Only apply them to the known pack entries, never a personal slot.
struct PracticeStart
{
    Marker where{};
    int skill{};
    BYTE weekday{};
    BYTE truckLevel{};
    bool resetCamera{};
    bool available() const { return where.z!=0 || resetCamera; }
};
inline PracticeStart practiceStart(const Segment& plan,bool retry=false,unsigned completed=0)
{
    if (plan.source!=packSource) return {};
    const auto save=practiceSave(plan.hash);
    if (plan.ringChallenge() && save==(plan.last==challenge::BMX ? Practice::BMX : Practice::NRG))
        return {{},0,0,0,true};
    if (save==Practice::Chiliad && plan.downhill() && retry)
        return {{-2312.14f,-1652.63f,483.70f}};
    if (save!=Practice::Race) return {};
    // G2373 is the trucking marker. Courier saves already start by their shops.
    switch (plan.activity)
    {
    case Trucking:
        if (completed>=plan.last || !plan.valid()) return {};
        return {{-77.646f,-1136.401f,1.078f},0,0,BYTE(1+plan.settings.truckOffset+completed)};
    case RaceWin: break;
    default: return {};
    }
    const auto* event=raceEvent(plan.last);
    if (!event) return {{markers[LosSantos].x,markers[LosSantos].y,markers[LosSantos].z+1.f}};
    // HOTR, KICKS and BLOODR use G1742..1750. KICKS checks weekday
    // 0, 2 or 4 for Dirt Track. Both skill checks require >199.
    switch (event->flag)
    {
    case 2325: return {{2695.624f,-1704.688f,11.844f},160};
    case 2326: return {{1099.551f,1601.497f,12.555f},229,2};
    case 90:   return {{1099.551f,1601.497f,12.555f},0,3};
    case 1941: return {{-2120.042f,-444.284f,35.531f}};
    default: return {};
    }
}

template<class Place>
bool applyPracticeStart(const PracticeStart& start,Place place)
{
    if (!start.available() || start.resetCamera) return false;
    int level{};
    if (start.skill && !activityStat(start.skill,level)) return false;
    // TRUCK switches on G8159 (zero-based) and increments it after delivery.
    constexpr uintptr_t truckProgress=0xA49960+4*8159;
    int current{};
    if (start.truckLevel && (start.truckLevel>8 || !readAt(truckProgress,0,current) ||
        current<0 || current>=8)) return false;
    if (!place(start.where)) return false;
    if (start.truckLevel) *reinterpret_cast<volatile int*>(truckProgress)=start.truckLevel-1;
    if (start.weekday) *reinterpret_cast<volatile BYTE*>(0xB7014E)=start.weekday;
    if (start.skill && level<200)
        *reinterpret_cast<volatile int*>(0xB79000+4*(start.skill-120))=200;
    return true;
}

class CourseLauncher
{
public:
    enum Stage : BYTE { Idle, Waiting, Placed, Menu, Accepted, Failed };
    struct Input
    {
        int course=-1;      // Live::courseToPrepare
        DWORD now{};
        bool world{};       // player readable, no menu, pause or fade
        bool onFoot{};
        BYTE area{};        // interior, 0 outside
        int gate{};         // G1398, the tournament markers
        int busy{};         // G409, TRACE's own busy flag
        bool cprace{};      // CPRACE thread running
        int state=-1;       // its L49
        int group=-1;       // G2209
        int selected=-1;    // G352
    };
    struct Action
    {
        bool place{};
        Marker where{};
        int select=-1;      // write G352
        bool neutral{};     // clear sticks and d-pad this frame
        bool press{};       // hold accept this frame
        const char* failed{};
    };
    static constexpr DWORD placeWait=5000, settle=300, pressFor=150, pressEvery=500;
    static constexpr unsigned maxPlacements=3, maxPresses=6;

    // A reload can request the very same course before an idle pad frame.
    // Discard the old script, button timing and trigger attempts together.
    void resetForRetry()
    {
        *this={};
        settling=true;
    }
    Action step(const Input& in)
    {
        Action out{};
        changed=false;
        if (in.course<0 || !course(in.course)) { set(Idle,in.now); target=-1; return out; }
        const auto& c=*course(in.course);
        if (in.course!=target) { target=in.course; placements=0; set(Waiting,in.now); }
        if (settling)
        {
            // GTA may expose the player for a frame before the load fade.
            settling=!clearFrame || !in.world;
            clearFrame=in.world;
            if (settling) return out;
        }
        const bool ours=in.cprace && in.group==c.venue;
        // The script may already have passed the menu between pad polls.
        if ((stage==Waiting || stage==Placed) && ours && in.selected==in.course &&
            in.state>=2 && in.state<=native::Crossing) return accepted(out,in);
        switch (stage)
        {
        case Idle: case Failed: break;
        case Waiting:
            // A runner who walked in already gets the menu taken over.
            if (ours && in.state==1) { set(Menu,in.now); break; }
            if (!in.world || in.cprace || in.busy) break;
            if (in.gate!=1) return fail(out,"No race markers in this save");
            if (!in.onFoot || in.area) break;
            if (placements++>=maxPlacements) return fail(out,"Race marker did not open");
            out.place=true;
            out.where={markers[c.venue].x,markers[c.venue].y,markers[c.venue].z+1.f};
            set(Placed,in.now);
            break;
        case Placed:
            if (in.cprace && in.state==1)
            {
                if (!ours) return fail(out,"Wrong race marker opened");
                set(Menu,in.now);
            }
            else if (in.now-since>placeWait) set(Waiting,in.now);
            break;
        case Menu:
            if (!in.cprace) set(Waiting,in.now);
            else if (!ours) return fail(out,"Wrong race marker opened");
            else if (in.state>=2) return accepted(out,in);
            break;
        case Accepted:
            if (!in.cprace) { set(Waiting,in.now); break; }
            if (ours && in.state==1) { set(Menu,in.now); break; }
            if (in.state>=2 && (in.selected!=in.course || in.group!=c.venue))
                return fail(out,"Wrong race started");
            break;
        }
        if (stage==Menu && in.state==1)
        {
            out.select=in.course;
            out.neutral=true;
            // Accept only once the script has the course, then press and
            // release on a cycle: L242/L243 debounce the button.
            if (in.selected==in.course && in.now-since>=settle)
            {
                const DWORD t=in.now-since-settle;
                if (t/pressEvery>=maxPresses) return fail(out,"Race menu did not accept");
                out.press=t%pressEvery<pressFor;
            }
        }
        return out;
    }
    // Accepting the menu alone does not guarantee a race. Keep driving
    // the retry until the native countdown or the race itself is visible.
    bool started(const Input& in) const
    {
        const auto* c=course(target);
        return stage==Accepted && c && in.cprace && in.group==c->venue && in.selected==target &&
            in.state>=native::Countdown && in.state<=native::Crossing;
    }
    Stage current() const { return stage; }
    bool active() const { return stage!=Idle; }
    // True for one step after the stage changed, for the development log.
    bool stageChanged() const { return changed; }
    static const char* name(Stage s)
    {
        static const char* names[]{"idle","waiting","placed","menu","accepted","failed"};
        return names[s];
    }
    // Race label status, at most 13 characters.
    const char* status() const
    {
        switch (stage)
        {
        case Waiting: return "Getting ready";
        case Placed: return "To the marker";
        case Menu: return "Choosing race";
        case Accepted: return "Race starting";
        default: return nullptr;
        }
    }

private:
    void set(Stage s,DWORD now)
    {
        if (s!=stage) changed=true;
        stage=s;
        since=now;
    }
    Action& fail(Action& out,const char* why)
    {
        set(Failed,since);
        out={};
        out.failed=why;
        return out;
    }
    Action& accepted(Action& out,const Input& in)
    {
        if (in.selected!=in.course) return fail(out,"Wrong race started");
        set(Accepted,in.now);
        return out;
    }

    Stage stage=Idle;
    bool changed{},settling{},clearFrame{};
    int target=-1;
    unsigned placements{};
    DWORD since{};
};
}
