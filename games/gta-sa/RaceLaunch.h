#pragma once
#include "Tournaments.h"
#include <windows.h>

// Automatic launch of one tournament course on this PC: place the player on
// foot on the venue's marker so TRACE starts CPRACE, select the course in
// its menu (G352) and press accept (pad button 16) until L49 leaves 1. The
// grid then arms on the native countdown (Live::courseArmed). Pure logic:
// the plugin reads the game into Input and applies Action on the game thread
// right after CPad::UpdatePads. See research/phase1-findings.md.
namespace ghost::tournament
{
// Script marker centres (G562-573). The player stands about 1 m above them.
struct Marker { float x,y,z; };
// [Development] RaceAutoLaunch=0 leaves the marker and menu to the runner.
inline bool autoLaunch=true;
inline constexpr Marker markers[4]{
    {1766.134f,-1704.228f,12.473f},{-1922.922f,282.715f,40.039f},
    {1636.916f,912.948f,9.689f},{1701.690f,1649.193f,9.630f}};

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

    Action step(const Input& in)
    {
        Action out{};
        changed=false;
        if (in.course<0 || !course(in.course)) { set(Idle,in.now); target=-1; return out; }
        const auto& c=*course(in.course);
        if (in.course!=target) { target=in.course; placements=0; set(Waiting,in.now); }
        const bool ours=in.cprace && in.group==c.venue;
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
            else if (in.state>=2) return accepted(out,in);
            break;
        case Accepted:
            if (!in.cprace) { set(Waiting,in.now); break; }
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
    bool changed{};
    int target=-1;
    unsigned placements{};
    DWORD since{};
};
}
