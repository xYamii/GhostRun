#pragma once
#include <cctype>
#include <cstddef>

namespace ghost::bm
{
// Campaign order, which is also the profile's level index. Folder M02 is the
// seventh mission and M07 does not exist.
struct Mission { int folder; const char* title; };
inline constexpr Mission missions[]={
    {0,"Death of a Showman"},{1,"A Vintage Year"},{3,"Curtains Down"},{4,"Flatline"},
    {5,"A New Life"},{6,"The Murder of Crows"},{2,"You Better Watch Out"},
    {8,"Death on the Mississippi"},{9,"Till Death Do Us Part"},{10,"A House of Cards"},
    {11,"A Dance with the Devil"},{12,"Amendment XXV"},{13,"Requiem"}};
inline constexpr int missionCount=int(sizeof(missions)/sizeof(*missions));

// Index of the mission being played, or -1 in menus, news and briefing scenes.
// The engine's string has a short binary prefix: look for \Mnn_main.
inline int playedMission(const char* text,size_t size)
{
    constexpr char tail[]="_MAIN";
    for (size_t i=0;i+9<=size;++i)
    {
        if (text[i]!='\\' && text[i]!='/') continue;
        const char* p=text+i+1;
        if (std::toupper(static_cast<unsigned char>(p[0]))!='M' ||
            p[1]<'0' || p[1]>'9' || p[2]<'0' || p[2]>'9') continue;
        bool main=true;
        for (int n=0;n<5;++n) main=main && std::toupper(static_cast<unsigned char>(p[3+n]))==tail[n];
        if (!main) continue;
        const int folder=(p[1]-'0')*10+p[2]-'0';
        for (int n=0;n<missionCount;++n) if (missions[n].folder==folder) return n;
    }
    return -1;
}

// The results scene that follows a completed mission.
inline bool postMission(const char* text,size_t size)
{
    constexpr char name[]="_POSTMISSION";
    constexpr size_t length=sizeof(name)-1;
    for (size_t i=0;i+length<=size;++i)
    {
        size_t n=0;
        while (n<length && std::toupper(static_cast<unsigned char>(text[i+n]))==name[n]) ++n;
        if (n==length) return true;
    }
    return false;
}
}
