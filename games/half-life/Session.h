#pragma once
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
};

// Records the run in progress and moves its ghost. Both follow the run clock.
class Session
{
    static constexpr float freshMap=1.5f;       // "map" starts the clock at 1; level changes continue it
    static constexpr double longestFrame=.25;   // the engine's own limit
    static constexpr const char* firstMap="c1a0";
    Library library;
    LoadTracker loads;
    Run run, ghost;
    std::wstring ghostFile;
    Library::Choice choice=Library::Choice::Automatic;
    double lastWall{}, elapsed{};
    uint32_t runs{};
    bool won{};
    bool running{}, startAsked{}, stopAsked{}, storage{true};
    bool haveGap{};
    int gap{};
    std::string message;

    DWORD now() const { return DWORD(elapsed*1000); }
    void loadGhost(const std::string& map)
    {
        ghostFile=library.choose(map,choice);
        if (ghostFile.empty() || !library.read(ghostFile,ghost)) { ghost={}; ghostFile.clear(); }
    }
    void begin(const Frame& f)
    {
        if (running) library.abandon(run);
        run={};
        elapsed=0;
        haveGap=false;
        running=true;
        won=false;
        ++runs;
        storage=library.begin();
        loadGhost(f.map);
        char text[128];
        sprintf_s(text,"run started, ghost: %ls%s",ghostFile.empty() ? L"none" : ghostFile.c_str(),
            storage ? "" : " (cannot write the recording)");
        message=text;
    }
    void end(bool full)
    {
        const auto name=library.finish(run,full);
        running=false;
        won=full;
        char text[128];
        if (name.empty()) sprintf_s(text,"run ended, but it could not be saved");
        else sprintf_s(text,"run saved: %ls",name.c_str());
        message=text;
    }

public:
    explicit Session(std::wstring folder) : library(std::move(folder)) {}

    void start() { startAsked=true; }
    void stop() { stopAsked=true; }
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
            if (running) { library.abandon(run); running=false; message="run abandoned: a demo is playing"; }
            startAsked=stopAsked=false;
            return reason;
        }
        const bool reload=reason==Break::Start || reason==Break::Map || reason==Break::Load;
        if (startAsked || (reload && f.clock<freshMap && !strcmp(f.map,firstMap))) begin(f);
        else if (running && !reload) elapsed+=passed;               // loading does not count
        startAsked=false;
        if (!running) { stopAsked=false; return reason; }

        const size_t known=run.arrivals.size();
        std::vector<Run::Record> records;
        run.add(now(),f.map,f.pose,!run.empty() && reason!=Break::None,records);
        if (storage && !library.write(records,now())) { storage=false; message="the recording cannot be written"; }
        DWORD theirs{};
        if (run.arrivals.size()>known && known && ghost.arrival(run.arrivals.back().map,theirs))
        {
            gap=int(run.arrivals.back().time)-int(theirs);
            haveGap=true;
        }
        if (f.won || stopAsked) end(f.won);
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
        char text[160], part[48];
        const DWORD t=now();
        sprintf_s(text,"%s %lu:%02lu.%lu",storage ? "REC" : "NOT RECORDING",t/60000,t/1000%60,t/100%10);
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
