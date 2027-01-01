#pragma once
#include "Exits.h"
#include "Loads.h"
#include <string>
#include <vector>

// Keeps runs honest between friends: no cheats, no changed physics, and no way
// to another place except playing there or loading a save made in this run.
// It stops shortcuts, not someone who changes the plugin itself.
namespace ghost::hl
{
enum class Foul : uint8_t { None, Cheats, Settings, Place, Count };

inline const char* describe(Foul foul)
{
    constexpr const char* text[]={"","CHEATS","CHANGED PHYSICS","LEFT THE RUN"};
    return foul<Foul::Count ? text[size_t(foul)] : "";
}

struct Rule { const char* name; float value; };
constexpr Rule rules[]={
    {"sv_cheats",0},{"host_framerate",0},{"sv_gravity",800},{"sv_maxspeed",320},{"sv_accelerate",10},
    {"sv_airaccelerate",10},{"sv_friction",4},{"edgefriction",2},{"sv_stopspeed",100},{"sv_stepsize",18},
    {"sv_maxvelocity",2000}};

// The first setting that is not as the game ships it. value(name) gives its text, or null.
template<class F> const Rule* brokenRule(F&& value)
{
    for (const Rule& r:rules)
        if (const char* text=value(r.name); text && *text && float(atof(text))!=r.value) return &r;
    return nullptr;
}

// Whether a level change of the campaign leads from one place to the other.
inline bool walked(const std::string& from,const std::string& to,Position before,Position after)
{
    for (const Exit& e:exits)
        if (from==e.from && to==e.to && (e.noLandmark || bounded(after+(before+e.shift)*-1,256))) return true;
    return false;
}
inline bool atSpawn(const std::string& map,Position place)
{
    // Exactly there, apart from the drop to the floor: many maps have it near an entrance.
    for (const Spawn& s:spawns)
        if (map==s.map && fabsf(place.x-s.place.x)<8 && fabsf(place.y-s.place.y)<8 && fabsf(place.z-s.place.z)<64) return true;
    return false;
}

// Follows where the runner has been. It never looks at the route: skipping maps
// and triggers is part of speedrunning. Only two things are refused:
// - a save from elsewhere. Every save holds the game's clock, so a save of this
//   run puts the runner where they were at that time.
// - arriving on a map's own spawn point, where "map" and "changelevel" lead,
//   when no level change explains it.
// A map change that is neither is taken as a trick we do not know, and is fine.
class Trail
{
    struct Point { uint8_t map; float clock; Position place; };
    std::vector<std::string> maps;
    std::vector<Point> points;
    size_t trusted{};                       // points after this wait for the check
    std::string lastMap, leftMap;
    Position lastPlace{}, leftPlace{};      // in the last frame, and before the load being checked
    bool outside{}, checking{}, spawned{};
    float checkUntil{};
    bool mayWalk{}, fresh{};

    bool known(const std::string& map,float clock,Position place) const
    {
        for (const Point* p=points.data()+trusted;p--!=points.data();)
        {
            // The first drawn frame comes a little after the saved moment.
            const float passed=clock-p->clock;
            if (passed<-every-.05f || passed>late || maps[p->map]!=map) continue;
            const Position apart=place+p->place*-1;
            if (bounded(apart,near_+fast*fabsf(passed))) return true;
        }
        return false;
    }
    void add(const std::string& map,float clock,Position place)
    {
        size_t at=0;
        while (at<maps.size() && maps[at]!=map) ++at;
        if (at==maps.size()) { if (at==255) return; maps.push_back(map); }
        if (!points.empty() && points.back().map==at && clock>=points.back().clock && clock-points.back().clock<every) return;
        points.push_back({uint8_t(at),clock,place});
    }

public:
    static constexpr float every=.05f, late=.25f, settle=.5f;   // seconds
    static constexpr float freshMap=3;          // every new map starts the clock at 1, but a slow PC draws it later
    static constexpr float near_=96, fast=600;                  // units, units per second

    void begin() { *this={}; }
    // Starts somewhere it should not. Nothing can be loaded to return.
    void refuse() { *this={}; outside=true; }
    bool away() const { return outside; }

    // Call once per drawn frame of a run.
    void update(Break reason,const std::string& map,float clock,Position place)
    {
        if (!points.empty() && (reason==Break::Map || reason==Break::Load))
        {
            // After a load that was not ours, walking on from there is no way back.
            mayWalk=reason==Break::Map && !outside && (!checking || mayWalk);
            fresh=clock<freshMap;
            leftMap=lastMap;
            leftPlace=lastPlace;
            checking=true;
            checkUntil=clock+settle;
        }
        if (checking)
        {
            // The place can arrive a few frames after the map.
            if (known(map,clock,place) || (mayWalk && walked(leftMap,map,leftPlace,place))) checking=outside=false;
            else if (clock>=checkUntil)
            {
                checking=false;
                outside=!mayWalk || !fresh || spawned;
                if (outside) points.resize(trusted);
            }
            else if (atSpawn(map,place)) spawned=true;
        }
        if (!checking) spawned=false;
        lastMap=map;
        lastPlace=place;
        if (!outside) add(map,clock,place);
        if (sure()) trusted=points.size();
    }
    // Whether arriving here would be a level change and not a new game.
    bool walks(const std::string& map,Position place) const { return sure() && !points.empty() && walked(lastMap,map,lastPlace,place); }
    bool sure() const { return !checking && !outside; }
};
}
