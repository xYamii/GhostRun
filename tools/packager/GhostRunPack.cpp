#include "core/packs/Writer.h"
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

// The numbered replay directories are an independent list, not checkpoint
// IDs. Use the same inclusive ranges as the in-game reader.
void collectBuiltin(const fs::path& folder,std::vector<Source>& entries,int first)
{
    for (int i=0;i<packCount(first);++i)
    {
        const auto& cp=packEntry(first,i);
        Source input;
        input.save=folder/cp.path;
        if (!fs::is_regular_file(input.save)) error(L"Missing NMG save",input.save);
        input.name=fs::path(cp.name).wstring();
        if (i<packMissionCount(first)) input.name=std::to_wstring(cp.number)+L" "+input.name;
        if (const auto* rep=v1Replay(cp.number))
        {
            input.native=folder/rep->path;
            if (!fs::is_regular_file(input.native)) error(L"Missing NMG replay",input.native);
        }
        entries.push_back(std::move(input));
    }
}

unsigned check(const fs::path& path,int first)
{
    if (first)
    {
        share::Publication files;
        if (packs::prepareBuiltin(path.c_str(),Segment{BYTE(first),BYTE(first)},files)!=saves::Result::Loaded)
            error(L"Expected the NMG saves and matching F3 replays for this pack.",path);
        return DWORD(packCount(first));
    }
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

void writePack(const std::vector<Source>& entries,const fs::path& target,int first)
{
    if (_wcsicmp(target.extension().c_str(),L".grpack")) error(L"Use the .grpack extension.",target);
    const int reserved=packs::builtinFirst(target.filename().c_str());
    if (reserved && reserved!=first)
        error(L"This filename is reserved for a different NMG catalogue.",target);
    auto save=std::make_unique<saves::Block>();
    auto entry=[&](size_t i,char (&name)[40]) {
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
        sprintf_s(name,"%.39s",packs::display(input.name).c_str());
        return files;
    };
    packs::writeArchive<share::Format>(target,entries.size(),entry,[&]{ check(target,first); });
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
fs::path destination(const fs::path& folder,int first)
{
    wchar_t path[MAX_PATH]{};
    const auto suggestion=first ? packs::builtinName(first) : folder.filename().wstring()+L".grpack";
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
        {
            const fs::path path=argv[argc-1];
            return report(L"Verified all entries: "+std::to_wstring(check(path,packs::builtinFirst(path.filename().c_str()))),false);
        }
        bool side=argc==4 && !wcscmp(argv[1],L"--build-side");
        if (!interactive && !side && (argc!=4 || wcscmp(argv[1],L"--build")))
            return report(L"GhostRunPack --build FOLDER NEW.grpack\nGhostRunPack --build-side FOLDER SideMissions.grpack\nGhostRunPack --check FILE.grpack",true);
        auto folder=argc==1 ? pickFolder() : fs::absolute(argv[interactive ? 1 : 2]);
        if (folder.empty()) return 0;
        if (!fs::is_directory(folder)) error(L"Select a folder containing .b saves.",folder);
        std::vector<Source> entries;
        const bool v1=fs::is_directory(folder/L"1 Los Santos") &&
            fs::is_directory(folder/L"Replays");
        if (interactive && fs::is_directory(folder/L"1 Zero") && fs::is_directory(folder/L"Replays"))
        {
            const int choice=v1 ? MessageBoxW(nullptr,L"Build SideMissions.grpack? Choose No for V1.grpack.",
                L"GhostRun Pack",MB_YESNOCANCEL|MB_ICONQUESTION) : IDYES;
            if (choice==IDCANCEL) return 0;
            side=choice==IDYES;
        }
        const int first=side ? firstSide : v1 ? 2 : 0;
        if (first) collectBuiltin(folder,entries,first);
        else collect(folder,entries,true);
        if (entries.empty()) error(L"No .b saves found in this folder or its direct subfolders.",folder);
        if (interactive)
        {
            std::wstring summary=side ? L"Zero, Cesar and Heist: 13 saves with Farewell My Love.":
                v1 ? L"NMG V1: 85 story saves and 4 school starts. F3 replay ranges:\n" :
                L"Check the files to include ("+std::to_wstring(entries.size())+L" saves)\n";
            if (first)
            {
                if (!side) for (const auto& rep:v1Replays)
                    summary+=L"\n"+std::to_wstring(rep.first)+L"-"+std::to_wstring((std::min)(rep.last,firstSide-1))+
                        L"  + "+fs::path(rep.path).parent_path().filename().wstring();
            }
            else for (size_t i=0;i<entries.size() && i<12;++i)
            {
                const auto& e=entries[i];
                summary+=L"\n"+e.name;
                if (!e.native.empty()) summary+=L"  + "+e.native.filename().wstring();
                if (!e.reference.empty()) summary+=L"  + "+e.reference.filename().wstring();
            }
            if (!first && entries.size()>12) summary+=L"\n...";
            summary+=L"\n\nOnly share saves and replays you intend to give to other players.";
            if (MessageBoxW(nullptr,summary.c_str(),L"GhostRun Pack",MB_OKCANCEL|MB_ICONINFORMATION)!=IDOK) return 0;
        }
        const fs::path output=interactive ? destination(folder,first) : fs::path(argv[3]);
        if (output.empty()) return 0;
        writePack(entries,output,first);
        return report(L"Saved and verified "+std::to_wstring(entries.size())+L" entries.\n"+output.wstring()+
            (side ? L"\n\nPlace SideMissions.grpack beside GhostRunSA.asi and choose Route > DLC Missions." :
             v1 ? L"\n\nUse the name V1.grpack beside GhostRunSA.asi. Choose V1 and set Start in Segment setup." :
                  L"\n\nPlace the pack beside GhostRunSA.asi. Open Segment setup and press Left on Save from V1."),false);
    }
    catch (const std::wstring& message) { return report(message,true); }
    catch (const std::exception&) { return report(L"Cannot read the folder or write the pack. Check permissions and paths.",true); }
}
