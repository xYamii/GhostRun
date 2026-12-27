#pragma once
#include "Menu.h"
#include <cctype>
#include <string>

namespace ghost
{
// Keep the part number visible for all three End of the Line starts.
inline const char* checkpointName(const Segment& plan,int id)
{
    if (const auto* m=storyMission(canonical(id)); m && (id<84 || sideMission(id))) return m->title;
    if (const auto* cp=lookup(plan.satchel!=0,id)) return cp->name;
    return "Not selected";
}

struct MissionPicker
{
    static constexpr int pageSize=6;
    int field{},count{},first{};
    bool dlc{},raceGoals{};
    static_assert(std::size(checkpoints)>=goals[RaceWin].maximum);
    int returnRow() const { return raceGoals ? 2 : field; }
    BYTE matches[std::size(checkpoints)]{};
    char lines[8][80]{},hint[96]{};
    bool typing{},satchel{};
    std::string query;

    static std::string normalize(const std::string& value)
    {
        std::string result;
        for (unsigned char c:value) if (std::isalnum(c)) result+=char(std::tolower(c));
        return result;
    }
    int visible() const { return (std::min)(pageSize,count-first); }
    int rows() const { return 2+visible()+(count>pageSize); }
    const char* label(int i) const { return i==rows()-1 ? "Back" : lines[i]; }
    void describe()
    {
        Segment plan{};
        plan.satchel=BYTE(satchel);
        const char* placeholder=raceGoals ? "Goal or number" : "Mission or number";
        sprintf_s(lines[0],"Search   %s%s",query.empty() && !typing ? placeholder : query.c_str(),typing ? "_" : "");
        for (int i=0;i<visible();++i)
        {
            const BYTE id=matches[first+i];
            sprintf_s(lines[i+1],"%03d   %.34s",id,raceGoals ? raceGoalName(id) : checkpointName(plan,id));
        }
        if (count>pageSize) sprintf_s(lines[visible()+1],"Next page   %d / %d",1+first/pageSize,(count+pageSize-1)/pageSize);
        if (!count) strcpy_s(hint,"No matches. Try a shorter name or a number.");
        else sprintf_s(hint,"%d %s   %s",count,count==1 ? "match" : "matches",
            typing ? "Type to filter. Enter to browse." : "Select Search to type. Left / right changes page.");
    }
    void filter(int current=0)
    {
        const auto key=normalize(query);
        count=first=0;
        const int last=raceGoals ? goals[RaceWin].maximum : dlc ? lastCheckpoint : firstSide-1;
        for (int id=dlc ? firstSide : 1;id<=last;++id)
        {
            char number[4]{};
            sprintf_s(number,"%03d",id);
            if (!key.empty() && key!=number && key!=std::to_string(id))
            {
                auto match=[&](const char* name){ return normalize(name).find(key)!=std::string::npos; };
                if (raceGoals)
                {
                    if (!match(raceGoalName(BYTE(id)))) continue;
                }
                else
                {
                    const auto* cp=lookup(satchel,id);
                    const auto* m=storyMission(canonical(id));
                    if ((!cp || !match(cp->name)) && (!m || !match(m->title))) continue;
                }
            }
            if (id==current) first=count/pageSize*pageSize;
            matches[count++]=BYTE(id);
        }
        describe();
    }
    void open(const Segment& plan,int target)
    {
        field=target;
        dlc=plan.dlcMissions();
        raceGoals=plan.activity==RaceWin;
        satchel=plan.satchel!=0;
        query.clear();
        typing=false;
        filter(field==2 ? plan.first : plan.last);
    }
    bool editing() const { return typing; }
    void type(char c)
    {
        if (c=='\b') { if (!query.empty()) query.pop_back(); }
        else if (c>=' ' && c<'~' && query.size()<32) query+=c;
        filter();
    }
    void finishEdit(bool save)
    {
        typing=false;
        if (!save) { query.clear(); filter(); }
        else describe();
    }
    void turn(int by)
    {
        const int pages=(count+pageSize-1)/pageSize;
        if (pages) first=(first/pageSize+by+pages)%pages*pageSize;
        describe();
    }
};
}
