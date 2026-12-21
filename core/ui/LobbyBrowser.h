#pragma once
#include "core/network/Directory.h"
#include "core/network/Rooms.h"

namespace ghost
{
// Shared by both GTA menus. Keep a stable snapshot until Refresh so a
// disappearing lobby can't change the target of an in-progress click.
class LobbyBrowser
{
    using Entry=lan::directory::Entry;
    enum Action { Idle, Search, Host, Join };
    struct Work
    {
        Action action{};
        Entry entry{};
        lan::invite::Settings settings;
        std::string password;
        std::vector<Entry> results;
        std::shared_ptr<lan::ConfigJob> config;
        const char* error{};
        volatile LONG done{};
        ~Work() { erase(password); }
        template<class Session>
        void run(BYTE protocol)
        {
            try
            {
                if (action==Search)
                {
                    lan::Config cfg{};
                    if (!lan::directory::endpoint(settings,cfg)) error="Check your relay address.";
                    else if (!std::make_unique<Session>()->browse(cfg.relay,results,settings.address==L"127.0.0.1"))
                        error=cfg.relay.enabled ? "No directory reply. Check relay and version." : "LAN search failed.";
                }
                else
                {
                    config=std::make_shared<lan::ConfigJob>();
                    error=lan::directory::configure(config->cfg,settings,protocol,entry,password,action==Host);
                    if (!error)
                    {
                        config->listing=entry.listing;
                        config->ok=true;
                        InterlockedExchange(&config->done,1);
                    }
                }
            }
            catch (...) { error="Lobby request failed."; }
            erase(password);
            InterlockedExchange(&done,1);
        }
    };
    static void erase(std::string& value)
    {
        if (!value.empty()) SecureZeroMemory(value.data(),value.size());
        value.clear();
    }
    std::shared_ptr<Work> work;
    std::vector<Entry> entries;
    std::string name,password,draft;
    lan::invite::Settings settings;
    Action request=Idle;
    bool initialized{},internet{};
    int first{},chosen{},field=-1;
    const char* status{};
    mutable char text[8][80]{},info[96]{};
    static constexpr int pageSize=5;
    int visible() const { return (std::min)(pageSize,int(entries.size())-first); }
    const lan::directory::Listing& selected() const { return entries[chosen].listing; }
    void refresh()
    {
        first=row=0;
        entries.clear();
        status=nullptr;
        request=Search;
    }
public:
    enum Page { Closed, Create, List, Confirm } page=Closed;
    int row{};
    const lan::directory::Listing* listing(int i) const
    {
        if (page==Confirm && i==0) return &selected();
        return page==List && i>0 && i<=visible() ? &entries[first+i-1].listing : nullptr;
    }
    int pages() const { return (int(entries.size())+pageSize-1)/pageSize; }
    int pageNumber() const { return 1+first/pageSize; }
    void turn(int by)
    {
        if (page!=List || busy() || pages()<2) return;
        first=(pageNumber()-1+by+pages())%pages()*pageSize;
        row=1;
        status=nullptr;
    }
    bool open() const { return page!=Closed; }
    bool editing() const { return field>=0; }
    bool busy() const { return work || request!=Idle; }
    void close()
    {
        erase(password);
        erase(draft);
        *this=LobbyBrowser{};
    }
    void start(bool create)
    {
        close();
        page=create ? Create : List;
        if (!create) refresh();
    }
    void back()
    {
        if (editing()) { finishEdit(false); return; }
        if (page==Confirm)
        {
            work.reset();
            request=Idle;
            page=List;
            row=chosen-first;
            erase(password);
            status=nullptr;
        }
        else close();
    }
    const char* heading() const
    {
        return page==Create ? "Create lobby" : page==List ? "Browse lobbies" : "Join lobby";
    }
    int rows() const
    {
        if (page==Create) return 5;
        if (page==Confirm) return selected().header.locked ? 4 : 3;
        return visible()+3+(entries.size()>pageSize);
    }
    const char* hint() const
    {
        if (editing()) return "Type or Ctrl+V. Enter saves. Esc cancels.";
        if (status) return status;
        if (busy()) return page==List ? "Looking for lobbies..." : "Opening lobby...";
        if (page==Confirm) return "Only join trusted hosts. Saves and replays download automatically.";
        if (page==Create) return password.empty() ? "Open lobby. Anyone can join and receive shared files." :
            "Anyone can see the name. Joining requires the password.";
        if (entries.empty()) return internet ? "No lobbies on this relay." : "No lobbies found on this LAN.";
        if (entries.size()==1) return "1 lobby   LOCK requires a password";
        sprintf_s(info,"%u lobbies   Page %d of %u   LOCK requires a password",
            unsigned(entries.size()),1+first/pageSize,unsigned((entries.size()+pageSize-1)/pageSize));
        return info;
    }
    const char* label(int i) const
    {
        if (i<0 || i>=rows()) return "";
        if (i==rows()-1) return "Back";
        auto& line=text[i];
        if ((page==Create && i==2) || (page==List && !i)) return internet ? "Network   Relay" : "Network   LAN";
        if (page==List)
        {
            if (i<=visible())
            {
                const auto& item=entries[first+i-1].listing;
                sprintf_s(line,"%u/8   %s%s",item.players,item.header.locked ? "LOCK   " : "",item.header.name);
                return line;
            }
            return i==visible()+1 ? "Refresh" : "Next page";
        }
        if (page==Create && !i)
        {
            const auto& value=field==0 ? draft : name;
            sprintf_s(line,"Name   %s%s",value.empty() && field<0 ? "Enter name" : value.c_str(),field==0 ? "_" : "");
            return line;
        }
        if (page==Confirm && !i)
        {
            sprintf_s(line,"%u/8   %s",selected().players,selected().header.name);
            return line;
        }
        if (i==rows()-2) return page==Create ? "Create lobby" : "Join lobby";
        const auto n=field==1 ? draft.size() : password.size();
        sprintf_s(line,"Password   %s%s",n ? std::string((std::min)(size_t(12),n),'*').c_str() :
            field==1 ? "" : page==Create ? "None" : "Required",field==1 ? "_" : "");
        return line;
    }
    void input(int i)
    {
        if (editing() || i<0 || i>=rows()) return;
        if (i==rows()-1) { back(); return; }
        if (busy()) return;
        status=nullptr;
        if ((page==Create && i==2) || (page==List && !i))
        {
            if (settings.relay.empty()) { status="Set Relay in the Host section of your INI first."; return; }
            internet=!internet;
            if (page==List) refresh();
        }
        else if (page==List)
        {
            if (i<=visible())
            {
                chosen=first+i-1;
                if (selected().players>=lan::capacity) { status="This lobby is full."; return; }
                page=Confirm;
                row=1;
            }
            else if (i==visible()+1) refresh();
            else turn(1);
        }
        else if (i==rows()-2)
        {
            if (page==Create && !lan::directory::validName(name.c_str())) status="Enter a lobby name first.";
            else if (page==Confirm && selected().header.locked && password.empty()) status="Enter the password first.";
            else request=page==Create ? Host : Join;
        }
        else if (i==1 || page==Create)
        {
            field=i;
            draft=field ? "" : name;
        }
    }
    void type(char c)
    {
        if (!editing()) return;
        if (c=='\b')
        {
            if (!draft.empty()) { draft.back()=0; draft.pop_back(); }
        }
        else if (c>=' ' && c<='~' && (field || (c!='~' && c!='%')) &&
            draft.size()<size_t(field ? lan::directory::passwordLimit : lan::directory::nameLimit)) draft+=c;
    }
    void finishEdit(bool save)
    {
        if (save && field==0)
        {
            const auto start=draft.find_first_not_of(' ');
            name=start==std::string::npos ? "" : draft.substr(start,draft.find_last_not_of(' ')-start+1);
        }
        else if (save && field==1) { erase(password); password=draft; }
        erase(draft);
        field=-1;
    }
    template<class Session>
    std::shared_ptr<lan::ConfigJob> pump(const wchar_t* path,BYTE protocol)
    {
        if (!open()) return {};
        if (!initialized)
        {
            settings=lan::invite::loadSettings(path);
            internet=!settings.relay.empty();
            initialized=true;
        }
        if (request!=Idle)
        {
            const auto action=request;
            request=Idle;
            auto next=std::make_shared<Work>();
            next->action=action;
            next->settings=settings;
            if (!internet) next->settings.relay.clear();
            if (action==Host) strcpy_s(next->entry.listing.header.name,name.c_str());
            if (action==Join) next->entry=entries[chosen];
            next->password=password;
            if (action==Join) erase(password);
            try
            {
                std::thread([next,protocol]{ next->run<Session>(protocol); }).detach();
                work=next;
            }
            catch (...) { status="Could not start lobby request."; }
        }
        if (!work || !InterlockedCompareExchange(&work->done,0,0)) return {};
        auto done=std::move(work);
        if (done->error) { status=done->error; return {}; }
        if (done->action==Search)
        {
            entries=std::move(done->results);
            row=entries.empty() ? 0 : 1;
            return {};
        }
        close();
        return done->config;
    }
};
}
