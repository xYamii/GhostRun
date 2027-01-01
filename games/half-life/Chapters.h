#pragma once
#include <cstdlib>
#include <cstring>
#include <string>

// The campaign's chapters, numbered as in the game, and where a run ends.
namespace ghost::hl
{
constexpr int firstChapter=2, lastChapter=18;      // Anomalous Materials, where runs start, to Nihilanth
constexpr const char* newGameMap="c1a0";
constexpr const char* lastMap="c4a3";

inline const char* chapterName(int number)
{
    static constexpr const char* names[]={"","Black Mesa Inbound","Anomalous Materials","Unforeseen Consequences",
        "Office Complex","We've Got Hostiles","Blast Pit","Power Up","On a Rail","Apprehension","Residue Processing",
        "Questionable Ethics","Surface Tension","Forget About Freeman","Lambda Core","Xen","Gonarch's Lair",
        "Interloper","Nihilanth","End Game"};
    return number>0 && number<int(sizeof(names)/sizeof(*names)) ? names[number] : "";
}
// The number of the chapter a campaign map belongs to, or 0 for other maps.
inline int chapterOf(const std::string& map)
{
    static constexpr struct { const char* prefix; int number; } maps[]={       // the first match counts
        {"c0a0",1},{"c1a0c",3},{"c1a0",2},{"c1a1",3},{"c1a2",4},{"c1a3",5},{"c1a4",6},{"c2a1",7},{"c2a2",8},
        {"c2a3",9},{"c2a4d",11},{"c2a4e",11},{"c2a4f",11},{"c2a4g",11},{"c2a4",10},{"c2a5",12},{"c3a1",13},
        {"c3a2",14},{"c4a2",16},{"c4a3",18},{"c5a1",19}};
    if (map=="c4a1") return 15;
    if (!map.compare(0,4,"c4a1")) return 17;
    for (const auto& m:maps) if (!map.compare(0,strlen(m.prefix),m.prefix)) return m.number;
    return 0;
}
inline const char* chapter(const std::string& map) { return chapterName(chapterOf(map)); }

// A finish is a map, "chapter 6", or empty for the end of the game.
inline std::string chapterFinish(int number) { return "chapter "+std::to_string(number); }
inline int finishChapter(const std::string& finish) { return finish.compare(0,8,"chapter ") ? 0 : atoi(finish.c_str()+8); }
// Whether arriving on this map ends the run. Any map of the chapter counts, and
// so does a later chapter: some routes skip whole chapters.
inline bool reached(const std::string& finish,const std::string& map)
{
    const int number=finishChapter(finish);
    return number ? chapterOf(map)>=number : !finish.empty() && finish==map;
}
}
