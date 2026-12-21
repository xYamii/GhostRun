#include "Pack.h"
#include <commdlg.h>
#include <filesystem>
#include <map>
#include <iostream>

#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"user32.lib")

namespace fs=std::filesystem;
using namespace ghost;
namespace
{
struct Source
{
    fs::path save,native,reference;
    std::wstring name;
};
struct CaseLess
{
    bool operator()(const std::wstring& a,const std::wstring& b) const
    {
        return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
    }
};
[[noreturn]] void error(const wchar_t* message,const fs::path& path)
{
    throw std::wstring(message)+L"\n"+path.wstring();
}

void collect(const fs::path& folder,std::vector<Source>& entries,bool root)
{
    std::map<std::wstring,Source,CaseLess> groups;
    std::vector<fs::path> children;
    unsigned savesFound=0;
    for (const auto& file:fs::directory_iterator(folder))
    {
        const auto& path=file.path();
        const auto attrs=GetFileAttributesW(path.c_str());
        if (attrs==INVALID_FILE_ATTRIBUTES) error(L"Cannot inspect file",path);
        if (attrs&FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (attrs&FILE_ATTRIBUTE_DIRECTORY)
        {
            if (root) children.push_back(path);
            continue;
        }
        const auto ext=path.extension().wstring();
        const bool save=!_wcsicmp(ext.c_str(),L".b"),rep=!_wcsicmp(ext.c_str(),L".rep");
        if (!save && !rep && _wcsicmp(ext.c_str(),L".grr")) continue;
        auto& group=groups[path.stem().wstring()];
        auto& part=save ? group.save : rep ? group.native : group.reference;
        if (!part.empty()) error(L"Duplicate input",path);
        part=path;
        if (save) ++savesFound;
    }
    if (savesFound==1)
    {
        // A per-mission directory can keep GTA's original filenames.
        Source single;
        for (const auto& pair:groups)
        {
            const auto& group=pair.second;
            if (!group.save.empty()) single.save=group.save;
            if (!group.native.empty())
            {
                if (!single.native.empty()) error(L"Multiple F3 replays for one save",folder);
                single.native=group.native;
            }
            if (!group.reference.empty())
            {
                if (!single.reference.empty()) error(L"Multiple ghosts for one save",folder);
                single.reference=group.reference;
            }
        }
        single.name=(root ? single.save.stem() : folder.filename()).wstring();
        entries.push_back(std::move(single));
    }
    else for (auto& pair:groups)
    {
        auto& group=pair.second;
        if (group.save.empty())
            error(L"No matching .b save. Use the same base name for each pair.",
                group.native.empty() ? group.reference : group.native);
        group.name=group.save.stem().wstring();
        entries.push_back(std::move(group));
    }
    if (entries.size()>packs::maxEntries) error(L"Use at most 256 saves per pack.",folder);
    std::sort(children.begin(),children.end());
    for (const auto& child:children) collect(child,entries,false);
}

unsigned check(const fs::path& path)
{
    packs::Reader reader;
    if (!reader.open(path.c_str())) error(L"Invalid pack index or file length",path);
    for (DWORD i=0;i<reader.header.count;++i)
    {
        share::Publication files;
        SaveHash hash{};
        if (!reader.load(i,files,hash))
            throw std::wstring(L"Invalid save or replay at entry ")+std::to_wstring(i+1);
    }
    return reader.header.count;
}

void writePack(const std::vector<Source>& entries,const fs::path& target)
{
    if (_wcsicmp(target.extension().c_str(),L".grpack")) error(L"Use the .grpack extension.",target);
    packs::Header header;
    header.count=DWORD(entries.size());
    std::vector<packs::Record> records(entries.size());
    const DWORD length=header.count*sizeof(packs::Record);
    saves::File out;
    out.h=CreateFileW(target.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (out.h==INVALID_HANDLE_VALUE) error(L"Choose a new file in a writable folder.",target);
    auto write=[&](const void* bytes,DWORD size) {
        DWORD written{};
        if (!WriteFile(out.h,bytes,size,&written,nullptr) || written!=size) error(L"Cannot write pack",target);
    };
    try
    {
        write(&header,sizeof(header));
        write(records.data(),length);
        auto save=std::make_unique<saves::Block>();
        for (size_t i=0;i<entries.size();++i)
        {
            const auto& input=entries[i];
            SaveHash hash{};
            if (!saves::readSource(input.save.c_str(),*save,hash)) error(L"Invalid GTA save",input.save);
            share::Bytes native,reference;
            if (!input.native.empty() && (!share::readNative(input.native.c_str(),native) || native.empty()))
                error(L"Invalid GTA F3 replay",input.native);
            if (!input.reference.empty() && !share::read(input.reference.c_str(),reference))
                error(L"Invalid GhostRun recording",input.reference);
            share::Publication files;
            if (!files.publish(*save,reference,native)) error(L"Cannot verify entry",input.save);
            auto& record=records[i];
            sprintf_s(record.name,"%.39s",packs::display(input.name).c_str());
            record.native=DWORD(native.size());
            record.reference=DWORD(reference.size());
            record.hash=files.hash;
            write(files.data.data(),files.offer.length);
        }
        if (!saves::digestBytes(reinterpret_cast<const BYTE*>(records.data()),length,header.indexHash) ||
            !SetFilePointerEx(out.h,{},nullptr,FILE_BEGIN)) error(L"Cannot finalize pack",target);
        write(&header,sizeof(header));
        write(records.data(),length);
        if (!FlushFileBuffers(out.h)) error(L"Cannot flush pack",target);
        out.close();
        check(target);
    }
    catch (...)
    {
        out.close();
        DeleteFileW(target.c_str());
        throw;
    }
}

fs::path pickFolder()
{
    BROWSEINFOW dialog{};
    wchar_t displayName[MAX_PATH]{};
    dialog.pszDisplayName=displayName;
    dialog.lpszTitle=L"Choose a folder of .b saves and optional .rep or .grr files";
    dialog.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE|BIF_NONEWFOLDERBUTTON;
    auto id=SHBrowseForFolderW(&dialog);
    if (!id) return {};
    wchar_t path[MAX_PATH]{};
    const bool ok=SHGetPathFromIDListW(id,path)!=FALSE;
    CoTaskMemFree(id);
    if (!ok) throw std::wstring(L"Select a local folder with a shorter path.");
    return path;
}
fs::path destination(const fs::path& folder)
{
    wchar_t path[MAX_PATH]{};
    const auto suggestion=folder.filename().wstring()+L".grpack";
    if (suggestion.size()<MAX_PATH) wcscpy_s(path,suggestion.c_str());
    const auto parent=folder.parent_path().wstring();
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.lpstrTitle=L"Create a new pack beside GhostRunSA.asi or save it for sharing";
    dialog.lpstrFilter=L"GhostRun pack (*.grpack)\0*.grpack\0";
    dialog.lpstrDefExt=L"grpack";
    dialog.lpstrFile=path;
    dialog.nMaxFile=MAX_PATH;
    dialog.lpstrInitialDir=parent.c_str();
    dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) return {};
    return path;
}
}

int wmain(int argc,wchar_t** argv)
{
    const bool interactive=argc==1 || (argc==2 && argv[1][0]!=L'-');
    if (interactive) { FreeConsole(); CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED); }
    auto report=[&](const std::wstring& message,bool failed) {
        if (interactive) MessageBoxW(nullptr,message.c_str(),L"GhostRun Pack",failed ? MB_ICONERROR : MB_ICONINFORMATION);
        else std::wcerr<<message<<L'\n';
        return failed ? 1 : 0;
    };
    try
    {
        if ((argc==3 && !wcscmp(argv[1],L"--check")) ||
            (argc==2 && !_wcsicmp(fs::path(argv[1]).extension().c_str(),L".grpack")))
            return report(L"Verified all entries: "+std::to_wstring(check(argv[argc-1])),false);
        if (!interactive && (argc!=4 || wcscmp(argv[1],L"--build")))
            return report(L"GhostRunPack --build FOLDER NEW.grpack\nGhostRunPack --check FILE.grpack",true);
        auto folder=argc==1 ? pickFolder() : fs::absolute(argv[interactive ? 1 : 2]);
        if (folder.empty()) return 0;
        if (!fs::is_directory(folder)) error(L"Select a folder containing .b saves.",folder);
        std::vector<Source> entries;
        collect(folder,entries,true);
        if (entries.empty()) error(L"No .b saves found in this folder or its direct subfolders.",folder);
        if (interactive)
        {
            std::wstring summary=L"Check the files to include ("+std::to_wstring(entries.size())+L" saves)\n";
            for (size_t i=0;i<entries.size() && i<12;++i)
            {
                const auto& e=entries[i];
                summary+=L"\n"+e.name;
                if (!e.native.empty()) summary+=L"  + "+e.native.filename().wstring();
                if (!e.reference.empty()) summary+=L"  + "+e.reference.filename().wstring();
            }
            if (entries.size()>12) summary+=L"\n...";
            summary+=L"\n\nOnly share saves and replays you intend to give to other players.";
            if (MessageBoxW(nullptr,summary.c_str(),L"GhostRun Pack",MB_OKCANCEL|MB_ICONINFORMATION)!=IDOK) return 0;
        }
        const fs::path output=interactive ? destination(folder) : fs::path(argv[3]);
        if (output.empty()) return 0;
        writePack(entries,output);
        return report(L"Saved and verified "+std::to_wstring(entries.size())+L" entries.\n"+output.wstring()+
            L"\n\nPlace the pack beside GhostRunSA.asi. Open Segment setup and press Left on Save from Checkpoint pack.",false);
    }
    catch (const std::wstring& message) { return report(message,true); }
    catch (const std::exception&) { return report(L"Cannot read the folder or write the pack. Check permissions and paths.",true); }
}
