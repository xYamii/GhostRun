#pragma once
#include "Chapters.h"
#include "SavePack.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// What can be run, and the saves it starts from, read from "GhostRunSegments"
// beside the plugin:
//   GhostRunSegments\Beg No GEM.grpack
//   GhostRunSegments\Beg No GEM\SAVE\e1.sav      ("SAVE" is optional)
// Each pack or folder is a route, and a pack can also lie right beside the plugin.
// Saves are ordered by number, which also gives the order of the maps.
namespace ghost::hl
{
struct Segment
{
    std::string route, save;        // empty: a new game
    std::string map;                // where it starts
    std::string finish;             // see Chapters.h. Empty: Nihilanth's death
    uint64_t hash{};                // of the save file

    bool newGame() const { return save.empty(); }
    bool fullGame() const { return newGame() && finish.empty(); }
    std::string title() const
    {
        if (fullGame()) return "Full run";
        const std::string start=newGame() ? newGameMap : map;
        if (const int to=finishChapter(finish)) return std::string(chapter(start))+" to "+chapterName(to);
        return start+(newGame() ? "" : " "+save)+" to "+(finish.empty() ? "the end" : finish);
    }
    // For places with little room.
    std::string shortTitle(size_t longest) const
    {
        const std::string whole=title();
        if (whole.size()<=longest) return whole;
        return "Chapter "+std::to_string(chapterOf(newGame() ? newGameMap : map))+" to "+finish;
    }
    // Names the recordings, so each segment has its own ghosts and best time.
    std::string key() const
    {
        if (fullGame()) return "";
        return (newGame() ? "New game" : route+" "+save)+" to "+(finish.empty() ? "end" : finish);
    }
    uint64_t id() const
    {
        uint64_t h=14695981039346656037ull;
        const auto mix=[&](const void* data,size_t size) {
            for (size_t i=0;i<size;++i) h=(h^static_cast<const BYTE*>(data)[i])*1099511628211ull; };
        mix(&hash,sizeof(hash));
        mix(finish.c_str(),finish.size());
        mix(save.c_str(),save.empty() ? 0 : 1);
        return h;
    }
};

struct Route
{
    std::string name;
    std::vector<SavePoint> saves;
    bool pack{};
};

enum class Kind { Full, Chapter, Chapters, Maps };

// Where a run of this kind can start. A new game always comes first.
inline std::vector<Segment> starts(Kind kind,const Route* route)
{
    std::vector<Segment> list(1);
    list[0].map=newGameMap;
    if (!route || kind==Kind::Full) return list;
    int last=firstChapter;
    for (const auto& save:route->saves)
    {
        const int number=chapterOf(save.map);
        if (kind!=Kind::Maps)
        {
            // The first save of each chapter.
            if (!save.number || number<=last) continue;
            last=number;
        }
        Segment s;
        s.route=route->name;
        s.save=save.name;
        s.map=save.map;
        list.push_back(std::move(s));
    }
    return list;
}
// Where a run that starts there can end, nearest first. Empty: the end of the game.
inline std::vector<std::string> finishes(Kind kind,const Route* route,const Segment& start)
{
    std::vector<std::string> list;
    if (kind==Kind::Full) return {""};
    const int from=chapterOf(start.map);
    if (kind!=Kind::Maps)
    {
        // Without saves we do not know which chapters a route skips.
        int last=from;
        if (route)
        {
            for (const auto& save:route->saves)
                if (const int number=chapterOf(save.map); save.number && number>last) { list.push_back(chapterFinish(number)); last=number; }
        }
        else for (int number=from+1;number<lastChapter;++number) list.push_back(chapterFinish(number));
        if (from<lastChapter) list.push_back(chapterFinish(lastChapter));
        if (kind==Kind::Chapter) list.resize((std::min)(list.size(),size_t(1)));
        else list.push_back("");
        if (list.empty()) list.push_back("");
        return list;
    }
    if (route)
    {
        size_t at=0;
        for (size_t i=0;i<route->saves.size();++i)
        {
            const auto& save=route->saves[i];
            if (start.newGame()) break;
            // An extra save continues like the numbered ones on its map.
            if (save.number && save.map==start.map) at=i;
            if (save.number && save.name==start.save) { at=i; break; }
        }
        for (size_t i=at;i<route->saves.size() && route->saves[i].number;++i)
        {
            const auto& map=route->saves[i].map;
            if (map!=start.map && std::find(list.begin(),list.end(),map)==list.end()) list.push_back(map);
        }
    }
    else for (const char* map:{"c1a0c","c1a1","c1a2","c1a3","c1a4","c2a1","c2a2","c2a3","c2a4","c2a4d","c2a5","c3a1","c3a2e","c4a1","c4a2","c4a1a"})
        list.push_back(map);
    if (start.map!=lastMap && std::find(list.begin(),list.end(),lastMap)==list.end()) list.push_back(lastMap);
    list.push_back("");
    return list;
}

class Routes
{
public:
    using List=std::vector<Route>;
    explicit Routes(std::wstring folder) : shared(std::make_shared<Shared>()) { shared->folder=std::move(folder); }

    // Reading hundreds of headers could be felt in the game, so a thread does it.
    void refresh()
    {
        if (shared->busy.exchange(true)) return;
        std::thread([shared=shared] {
            auto found=std::make_shared<const List>(scan(shared->folder));
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->list=std::move(found);
            shared->busy=false;
        }).detach();
    }
    std::shared_ptr<const List> get() const { std::lock_guard<std::mutex> lock(shared->mutex); return shared->list; }
    bool busy() const { return shared->busy; }

    // Turns every route folder into a pack beside it. Says what it did.
    static std::vector<std::string> makePacks(const std::wstring& folder)
    {
        std::vector<std::string> said;
        for (const auto& route:scan(folder))
        {
            if (route.pack) continue;
            const std::string problem=writePack(folder+L"\\"+std::wstring(route.name.begin(),route.name.end())+L".grpack",route.name,route.saves);
            said.push_back(problem.empty() ? route.name+".grpack made, "+std::to_string(route.saves.size())+" saves" : route.name+": "+problem);
        }
        if (said.empty()) said.push_back("no route folders in GhostRunSegments");
        return said;
    }
    static const SavePoint* find(const List& list,const Segment& s)
    {
        for (const auto& route:list)
            if (route.name==s.route) for (const auto& save:route.saves) if (save.name==s.save) return &save;
        return nullptr;
    }

    static List scan(const std::wstring& folder)
    {
        List list;
        each(folder+L"\\*",true,[&](const std::wstring& name) {
            Route route;
            route.name=lan::invite::narrow(name);
            if (!plainName(route.name,31)) return;
            for (const wchar_t* inner:{L"\\",L"\\SAVE\\"})
            {
                const std::wstring place=folder+L"\\"+name+inner;
                each(place+L"*.sav",false,[&](const std::wstring& file) {
                    SavePoint save;
                    save.name=lan::invite::narrow(file.substr(0,file.size()-4));
                    save.path=place+file;
                    Bytes data;
                    SaveHead head;
                    if (!plainName(save.name,15)) return;
                    // The start is enough, and reading every save in full would take long.
                    if (!(readFile(save.path,0,65536,data) && readHead(data,head)) &&
                        !(readFile(save.path,0,0,data) && readHead(data,head))) return;
                    save.map=head.map;
                    save.time=head.time;
                    save.number=saveNumber(save.name);
                    route.saves.push_back(std::move(save));
                });
            }
            sort(route);
            if (!route.saves.empty()) list.push_back(std::move(route));
        });
        for (const auto& place:{folder,folder+L"\\.."})
            each(place+L"\\*.grpack",false,[&](const std::wstring& name) {
                Route route;
                // A folder wins over a pack of the same route: it is the one being worked on.
                if (!openPack(place+L"\\"+name,route.name,route.saves) ||
                    std::any_of(list.begin(),list.end(),[&](const Route& r) { return r.name==route.name; })) return;
                sort(route);
                route.pack=true;
                list.push_back(std::move(route));
            });
        std::sort(list.begin(),list.end(),[](const Route& a,const Route& b) { return a.name<b.name; });
        return list;
    }

private:
    static void sort(Route& route)
    {
        std::sort(route.saves.begin(),route.saves.end(),[](const SavePoint& a,const SavePoint& b) {
            if (!a.number!=!b.number) return a.number!=0;
            return a.number!=b.number ? a.number<b.number : a.name<b.name; });
    }
    struct Shared
    {
        std::wstring folder;
        std::mutex mutex;
        std::shared_ptr<const List> list=std::make_shared<List>();
        std::atomic<bool> busy{};
    };
    std::shared_ptr<Shared> shared;
    template<class F> static void each(const std::wstring& pattern,bool folders,F use)
    {
        WIN32_FIND_DATAW found{};
        const HANDLE search=FindFirstFileW(pattern.c_str(),&found);
        if (search==INVALID_HANDLE_VALUE) return;
        do if (((found.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0)==folders && found.cFileName[0]!=L'.') use(found.cFileName);
        while (FindNextFileW(search,&found));
        FindClose(search);
    }
};
}
