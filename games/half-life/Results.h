#pragma once
#include "Fair.h"
#include "Race.h"
#include <cstdio>

// Who finished one race, in which order. It is kept apart from what everyone does
// now, so the table stays right when runners start something else or leave.
namespace ghost::hl
{
inline std::string exactTime(uint32_t t)
{
    char text[32];
    if (t>=3600000) sprintf_s(text,"%u:%02u:%02u.%03u",t/3600000,t/60000%60,t/1000%60,t%1000);
    else sprintf_s(text,"%u:%02u.%03u",t/60000,t/1000%60,t%1000);
    return text;
}
inline const char* placeName(size_t place)
{
    static constexpr const char* names[]={"-","1st","2nd","3rd","4th","5th","6th","7th","8th"};
    return names[place<std::size(names) ? place : 0];
}

class Results
{
public:
    static constexpr uint64_t self=0;           // our own entry
    struct Entry
    {
        uint64_t client{};
        std::string name;
        Racing state=Racing::None;
        uint32_t time{};                        // at the finish, or so far
        Foul foul=Foul::None;
        bool left{};                            // gone before finishing
        bool done() const { return left || state==Racing::Finished || state==Racing::Out; }
    };
    struct Line { std::string place, name, result; bool mine{}; };

    int64_t race{};
    std::string title;
    std::vector<Entry> entries;

    void begin(int64_t id,std::string what) { *this={}; race=id; title=std::move(what); }
    // What a runner says about itself. A finish is final.
    void hear(uint64_t client,const std::string& name,int64_t id,Racing state,uint32_t time,Foul foul)
    {
        if (!race || id!=race || state==Racing::None) return;
        auto e=find(client);
        if (e==entries.end())
        {
            if (entries.size()>=8) return;
            entries.push_back({});
            e=entries.end()-1;
            e->client=client;
            e->name=name;
        }
        if (e->state==Racing::Finished || (e->state==Racing::Out && !e->left)) return;
        e->left=false;
        e->state=state;
        e->time=time;
        e->foul=foul;
        if (client==self) return;
        if (state==Racing::Finished) notes.push_back(e->name+" finished "+placeName(place(*e))+"   "+exactTime(time));
        else if (state==Racing::Out) notes.push_back(e->name+" is out: "+reason(*e));
    }
    void gone(uint64_t client)
    {
        const auto e=find(client);
        if (e==entries.end() || e->done()) return;
        e->left=true;
        notes.push_back(e->name+" left the race");
    }
    bool over() const { return race && !entries.empty() && std::all_of(entries.begin(),entries.end(),[](const Entry& e) { return e.done(); }); }
    size_t place(const Entry& e) const
    {
        return 1+size_t(std::count_if(entries.begin(),entries.end(),
            [&](const Entry& o) { return o.state==Racing::Finished && o.time<e.time; }));
    }
    // "2nd of 3". Loading does not count, so someone behind can still have less time.
    std::string standing() const
    {
        const auto e=std::find_if(entries.begin(),entries.end(),[](const Entry& x) { return x.client==self; });
        if (e==entries.end() || e->state!=Racing::Finished) return {};
        const bool open=std::any_of(entries.begin(),entries.end(),[&](const Entry& o) { return !o.done() && o.time<e->time; });
        return std::string(placeName(place(*e)))+" of "+std::to_string(entries.size())+(open ? " so far" : "");
    }
    std::vector<Line> lines() const
    {
        std::vector<Entry> sorted=entries;
        const auto rank=[](const Entry& e) { return e.state==Racing::Finished ? 0 : e.done() ? 2 : 1; };
        std::stable_sort(sorted.begin(),sorted.end(),[&](const Entry& a,const Entry& b) {
            return rank(a)!=rank(b) ? rank(a)<rank(b) : !rank(a) && a.time<b.time; });
        std::vector<Line> out;
        for (const auto& e:sorted)
        {
            Line l{"-",e.name,rank(e)==1 ? "running" : reason(e),e.client==self};
            if (!rank(e))
            {
                l.place=placeName(place(e));
                l.result=exactTime(e.time);
                if (e.time>sorted[0].time)
                {
                    char gap[32];
                    sprintf_s(gap,"   +%.3f",(e.time-sorted[0].time)/1000.);
                    l.result+=gap;
                }
            }
            out.push_back(std::move(l));
        }
        return out;
    }
    std::vector<std::string> take() { std::vector<std::string> out; out.swap(notes); return out; }

private:
    std::vector<std::string> notes;
    std::vector<Entry>::iterator find(uint64_t client)
    {
        return std::find_if(entries.begin(),entries.end(),[&](const Entry& e) { return e.client==client; });
    }
    static std::string reason(const Entry& e) { return e.state==Racing::Finished ? "" : e.left ? "left" : e.foul!=Foul::None ? describe(e.foul) : "gave up"; }
};
}
