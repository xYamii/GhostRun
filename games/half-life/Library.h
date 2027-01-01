#pragma once
#include "Run.h"
#include <cstdio>
#include <memory>

namespace ghost::hl
{
// Files in one folder:
//   c1a0 full 01834567 20261231-173000.ghl   ended by killing Nihilanth
//   c1a0 part 00093210 20261231-171500.ghl   ended with gr_stop
//   Beg No GEM e20 to c2a1 full ...ghl        a segment that reached its finish
//   c1a0 last.ghl                            the latest abandoned run
//   recording.tmp                            the run in progress
class Library
{
    struct Close { void operator()(FILE* f) const { fclose(f); } };
    std::wstring folder;
    std::unique_ptr<FILE,Close> file;
    DWORD flushed{};
    std::wstring in(const std::wstring& name) const { return folder+L"\\"+name; }
    static std::wstring wide(const std::string& s) { return {s.begin(),s.end()}; }

public:
    static constexpr DWORD shortest=10000;      // abandoned runs below this are dropped
    enum class Choice { Automatic, Last, Off };

    explicit Library(std::wstring path) : folder(std::move(path))
    {
        for (size_t i=3;i<=folder.size();++i)
            if (i==folder.size() || folder[i]==L'\\') CreateDirectoryW(folder.substr(0,i).c_str(),nullptr);
        // The game was closed during a run: it becomes the last one.
        Run run;
        if (read(L"recording.tmp",run)) keepLast(run,run.mapOf(run.samples.front()));
    }

    bool begin()
    {
        file.reset(_wfsopen(in(L"recording.tmp").c_str(),L"wb",_SH_DENYWR));
        flushed=0;
        return file && fwrite(&Run::magic,4,1,file.get())==1;
    }
    bool write(const std::vector<Run::Record>& records,DWORD time)
    {
        if (records.empty()) return true;
        if (!file || fwrite(records.data(),sizeof(Run::Record),records.size(),file.get())!=records.size()) return false;
        if (time-flushed>=5000) { fflush(file.get()); flushed=time; }
        return true;
    }
    void abandon(const Run& run,const std::string& key)
    {
        if (!file) return;
        file.reset();
        if (!run.empty()) keepLast(run,key);
    }
    std::wstring finish(const Run& run,const std::string& key,bool full)
    {
        const bool had=file!=nullptr;
        file.reset();                           // or the next run could not open it
        if (!had || run.empty()) return {};
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t rest[64];
        swprintf_s(rest,L" %s %08lu %04u%02u%02u-%02u%02u%02u.ghl",full ? L"full" : L"part",run.duration(),
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
        const std::wstring name=wide(key)+rest;
        return MoveFileExW(in(L"recording.tmp").c_str(),in(name).c_str(),0) ? name : std::wstring{};
    }

    // Automatic: the fastest full run, or the newest part, or the last attempt.
    std::wstring choose(const std::string& map,Choice choice) const
    {
        if (choice==Choice::Off) return {};
        std::wstring best, bestKey;
        bool haveFull=false;
        WIN32_FIND_DATAW found{};
        const HANDLE search=choice==Choice::Automatic ? FindFirstFileW(in(wide(map)+L" *.ghl").c_str(),&found) : INVALID_HANDLE_VALUE;
        if (search!=INVALID_HANDLE_VALUE)
        {
            const size_t kind=map.size()+1;
            do
            {
                const std::wstring name=found.cFileName;
                if (name.size()!=kind+5+9+15+4) continue;
                const bool full=!name.compare(kind,5,L"full ");
                if (!full && name.compare(kind,5,L"part ")) continue;
                const std::wstring key=full ? name.substr(kind+5,8) : name.substr(kind+14,15);
                if (best.empty() || (full && !haveFull) || (full==haveFull && (full ? key<bestKey : key>bestKey)))
                {
                    best=name;
                    bestKey=key;
                    haveFull=full;
                }
            } while (FindNextFileW(search,&found));
            FindClose(search);
        }
        if (!best.empty()) return best;
        const std::wstring last=wide(map)+L" last.ghl";
        return GetFileAttributesW(in(last).c_str())!=INVALID_FILE_ATTRIBUTES ? last : std::wstring{};
    }
    // The fastest complete run.
    bool best(const std::string& key,DWORD& time) const
    {
        const auto name=choose(key,Choice::Automatic);
        if (name.size()<key.size()+14 || name.compare(key.size()+1,5,L"full ")) return false;
        time=DWORD(_wtoi(name.substr(key.size()+6,8).c_str()));
        return true;
    }
    bool read(const std::wstring& name,Run& run) const
    {
        run={};
        const std::unique_ptr<FILE,Close> source(_wfsopen(in(name).c_str(),L"rb",_SH_DENYNO));
        if (!source || _fseeki64(source.get(),0,SEEK_END)) return false;
        const auto size=_ftelli64(source.get());
        if (size<=0 || size>256ll*1024*1024) return false;
        rewind(source.get());
        std::vector<BYTE> data(static_cast<size_t>(size));
        return fread(data.data(),1,data.size(),source.get())==data.size() && run.decode(data.data(),data.size());
    }

private:
    void keepLast(const Run& run,const std::string& key)
    {
        if (run.duration()<shortest) return;
        const auto name=wide(key)+L" last.ghl";
        MoveFileExW(in(L"recording.tmp").c_str(),in(name).c_str(),MOVEFILE_REPLACE_EXISTING);
    }
};
}
