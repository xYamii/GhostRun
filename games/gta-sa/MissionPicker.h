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
    int firstId=2;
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
        sprintf_s(lines[0],"Search   %s%s",query.empty() && !typing ? "Mission or number" : query.c_str(),typing ? "_" : "");
        for (int i=0;i<visible();++i)
        {
            const int id=matches[first+i];
            sprintf_s(lines[i+1],"%03d   %.34s",id,checkpointName(plan,id));
        }
        if (count>pageSize) sprintf_s(lines[visible()+1],"Next page   %d / %d",1+first/pageSize,(count+pageSize-1)/pageSize);
        if (!count) strcpy_s(hint,"No matches. Try a shorter name or a checkpoint number.");
        else sprintf_s(hint,"%d %s   %s",count,count==1 ? "match" : "matches",
            typing ? "Type to filter. Enter to browse." : "Select Search to type. Left / right changes page.");
    }
    void filter(int current=0)
    {
        const auto key=normalize(query);
        count=first=0;
        for (int id=firstId;id<firstId+packCount(firstId);++id)
        {
            const auto* cp=lookup(satchel,id);
            if (!cp) continue;
            const auto* m=storyMission(canonical(id));
            char number[4]{};
            sprintf_s(number,"%03d",id);
            if (!key.empty() && key!=number && key!=std::to_string(id) &&
                normalize(cp->name).find(key)==std::string::npos &&
                (!m || normalize(m->title).find(key)==std::string::npos)) continue;
            if (id==current) first=count/pageSize*pageSize;
            matches[count++]=BYTE(id);
        }
        describe();
    }
    void open(const Segment& plan,int target)
    {
        field=target;
        firstId=packFirst(plan.first);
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
