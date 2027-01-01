#pragma once
#include "Chapters.h"
#include "Fair.h"
#include "Library.h"
#include "Loads.h"

namespace ghost::hl
{
// What the game showed in one drawn frame.
struct Frame
{
    const char* map{};
    float clock{};                  // the game's own time, restored by saves
    double wall{};                  // monotonic seconds
    Pose pose{};
    bool demo{};                    // a demo is playing
    bool won{};                     // Nihilanth is dying
    Foul foul=Foul::None;           // cheats or changed physics, right now
};

// What is being run. The default is whatever map the run starts on, to Nihilanth.
struct Course
{
    std::string key;                // names the recordings; empty: the first map
    std::string finish;             // where it ends, see Chapters.h; empty: Nihilanth
    std::string start;              // the map it must start on; empty: any
    bool newGame{};                 // not from a save
    bool race{};                    // started with others, so its clock never restarts
    bool hold{};                    // the clock waits for release()
};

// Records the run in progress and moves its ghost. Both follow the run clock.
class Session
{
    static constexpr float freshMap=1.5f;       // a new game starts the clock at 1, and so does a level change
    static constexpr double longestFrame=.25;   // the engine's own limit
    static constexpr double settling=1;
    Library library;
    LoadTracker loads;
    Run run, ghost;
    Trail trail;
    Foul fouled=Foul::None;         // for the rest of the run
    std::wstring ghostFile;
    Library::Choice choice=Library::Choice::Automatic;
    double lastWall{}, elapsed{}, cameAt{}, beganAt{};
    uint32_t runs{};
    bool won{}, segmentDone{};
    bool running{}, startAsked{}, stopAsked{}, armed{}, storage{true};
    bool haveGap{}, returned{}, held{}, launched{}, strayed{};
    int gap{};
    std::string message;

    DWORD now() const { return DWORD(elapsed*1000); }
    Course course, planned;
    std::string key(const std::string& map) const { return course.key.empty() ? map : course.key; }
    std::string key() const { return run.empty() ? course.key : key(run.mapOf(run.samples.front())); }
    void loadGhost(const std::string& map)
    {
        ghostFile=library.choose(key(map),choice);
        if (ghostFile.empty() || !library.read(ghostFile,ghost)) { ghost={}; ghostFile.clear(); }
    }
    void begin(const Frame& f,Course chosen)
    {
        if (running) library.abandon(run,key());
        course=std::move(chosen);
        launched=strayed=false;
        run={};
        elapsed=0;
        haveGap=false;
        running=true;
        won=false;
        held=course.hold;
        fouled=Foul::None;
        trail.begin();
        if ((!course.start.empty() && course.start!=f.map) || (course.newGame && f.clock>=Trail::freshMap)) trail.refuse();
        ++runs;
        storage=library.begin();
        loadGhost(f.map);
        char text[200];
        sprintf_s(text,"run started, ghost: %ls%s",ghostFile.empty() ? L"none" : ghostFile.c_str(),
            storage ? "" : " (cannot write the recording)");
        message=text;
    }
    void end(bool full)
    {
        const auto name=library.finish(run,key(),full);
        running=false;
        won=full;
        segmentDone=full && !course.finish.empty();
        char text[260], why[64];
        if (full || foul()==Foul::None) *why=0;
        else sprintf_s(why,". It does not count: %s",describe(foul()));
        if (name.empty()) sprintf_s(text,"run ended, but it could not be saved");
        else sprintf_s(text,"run saved: %ls%s",name.c_str(),why);
        message=text;
    }

public:
    explicit Session(std::wstring folder) : library(std::move(folder)) {}

    void start() { startAsked=true; }
    // The next map or save to load starts a run of this course.
    void startAfterLoad(Course what={}) { armed=true; planned=std::move(what); }
    bool best(const std::string& courseKey,DWORD& time) const { return library.best(courseKey.empty() ? newGameMap : courseKey,time); }
    // True once after arriving at the finish of a segment.
    bool takeSegmentDone() { const bool is=segmentDone; segmentDone=false; return is; }
    Library::Choice selected() const { return choice; }
    void stop() { stopAsked=true; }
    // The countdown ended this long ago. Someone who loaded late gets no time back.
    void release(DWORD late) { if (held) { held=false; elapsed=late/1000.; } }
    // The race was called off before it began.
    void drop()
    {
        armed=false;
        if (running) library.abandon(run,key());
        running=false;
    }
    void select(Library::Choice next)
    {
        choice=next;
        if (running && !run.empty()) loadGhost(run.mapOf(run.samples.front()));
    }

    Break update(const Frame& f)
    {
        const Break reason=loads.update(f.map,f.clock,f.wall,f.pose.place);
        const double passed=(std::min)(f.wall-lastWall,longestFrame);
        lastWall=f.wall;
        if (f.demo)
        {
            if (running) { library.abandon(run,key()); running=false; message="run abandoned: a demo is playing"; }
            startAsked=stopAsked=false;
            return reason;
        }
        const bool reload=reason==Break::Start || reason==Break::Map || reason==Break::Load;
        // A save can hold almost the same moment as now, which looks like a jump.
        bool began=true;
        // The first frame can come before the save is in place, and looks like another load.
        const bool again=launched && running && reload && f.wall-beganAt<settling;
        if ((armed && reason!=Break::None) || again)
        {
            if (!again) beganAt=f.wall;
            begin(f,planned);
            launched=true;
        }
        else if (startAsked || (reload && f.clock<freshMap && !strcmp(f.map,newGameMap) && !(running && (course.race || trail.walks(f.map,f.pose.place))))) begin(f,{});
        else began=false;
        if (began) armed=false;
        if (!began && running && !reload && !held) elapsed+=passed;               // loading does not count
        if (reload) { cameAt=elapsed; strayed=false; }
        startAsked=false;
        if (!running) { stopAsked=false; return reason; }

        const Foul before=foul();
        if (f.foul!=Foul::None && fouled==Foul::None) fouled=f.foul;
        trail.update(reason,f.map,f.clock,f.pose.place);
        if (foul()!=before)
        {
            if (foul()==Foul::None) message="back in the run";
            else if (foul()==Foul::Place) message="this map or save is not part of your run. Load a save you made in this run to go on";
            else message=std::string("this run no longer counts: ")+describe(foul());
        }
        // Nothing done outside the run is recorded, so it cannot be a split or the finish.
        if (!trail.sure()) { returned=true; strayed=strayed || trail.away(); if (stopAsked) end(false); stopAsked=false; return reason; }

        // The check takes a moment. Arriving counts from when the map appeared.
        const double at=returned && !strayed ? cameAt : elapsed;
        const size_t known=run.arrivals.size();
        std::vector<Run::Record> records;
        run.add(DWORD(at*1000),f.map,f.pose,!run.empty() && (reason!=Break::None || returned),records);
        returned=false;
        if (storage && !library.write(records,now())) { storage=false; message="the recording cannot be written"; }
        DWORD theirs{};
        if (run.arrivals.size()>known && known && ghost.arrival(run.arrivals.back().map,theirs))
        {
            gap=int(run.arrivals.back().time)-int(theirs);
            haveGap=true;
        }
        const bool finished=course.finish.empty() ? f.won : !began && run.arrivals.size()>known && reached(course.finish,f.map);
        if (finished) elapsed=at;
        if (finished || stopAsked) end(finished && foul()==Foul::None);
        stopAsked=false;
        return reason;
    }

    // True when the ghost is on this map right now.
    bool pose(const char* map,Pose& out) const
    {
        std::string where;
        return running && ghost.at(now(),where,out) && where==map;
    }
    bool active() const { return running; }
    // What is wrong with the run. Leaving it is forgiven on coming back, the rest is not.
    Foul foul() const { return fouled!=Foul::None ? fouled : trail.away() ? Foul::Place : Foul::None; }
    bool racing() const { return course.race; }
    uint32_t epoch() const { return loads.epoch; }
    DWORD time() const { return now(); }
    const Run& current() const { return run; }
    uint32_t runNumber() const { return runs; }
    bool finished() const { return won && !running; }
    std::string news() { std::string out; out.swap(message); return out; }

    // "REC 1:02.3   ghost c1a0d   +0.4". A minus means you are ahead.
    std::string status() const
    {
        if (!running) return {};
        char text[200], part[48];
        const DWORD t=now();
        sprintf_s(text,"%s %lu:%02lu.%lu",storage ? "REC" : "NOT RECORDING",t/60000,t/1000%60,t/100%10);
        if (foul()!=Foul::None) { strcat_s(text,"   DOES NOT COUNT: "); strcat_s(text,describe(foul())); }
        if (!ghost.empty())
        {
            std::string where;
            Pose at;
            sprintf_s(part,"   ghost %s",ghost.at(t,where,at) ? where.c_str() : "finished");
            strcat_s(text,part);
            if (haveGap)                        // when each first reached the latest shared map
            {
                sprintf_s(part,"   %c%.1f",gap<0 ? '-' : '+',abs(gap)/1000.);
                strcat_s(text,part);
            }
        }
        return text;
    }
};
}
