#pragma once
#include "Publication.h"
#include <string>

namespace ghost::share
{
inline bool writeNew(const wchar_t* path,const BYTE* data,DWORD length)
{
    saves::File f;
    f.h=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f.h==INVALID_HANDLE_VALUE) return false;
    DWORD n{};
    if (WriteFile(f.h,data,length,&n,nullptr) && n==length && FlushFileBuffers(f.h)) return true;
    f.close();
    DeleteFileW(path);
    return false;
}

template<bool (*validate)(const BYTE*,DWORD),bool (*readFile)(const wchar_t*,Bytes&)>
struct FileStage
{
    FileStage()=default;
    FileStage(const FileStage&)=delete;
    FileStage& operator=(const FileStage&)=delete;
    std::wstring target,temp;
    Bytes previous;
    ~FileStage() { if (!temp.empty()) DeleteFileW(temp.c_str()); }
    bool prepare(const wchar_t* path,const BYTE* bytes,DWORD length)
    {
        if (!path || !validate(bytes,length) || !readFile(path,previous)) return false;
        if (previous.size()==length && !memcmp(previous.data(),bytes,length)) return true;
        target=path;
        if (!previous.empty())
        {
            SaveHash digest{};
            if (!saves::digestBytes(previous.data(),DWORD(previous.size()),digest)) return false;
            wchar_t suffix[40]{};
            swprintf_s(suffix,L".%02x%02x%02x%02x%02x%02x%02x%02x.grbak",
                digest[0],digest[1],digest[2],digest[3],digest[4],digest[5],digest[6],digest[7]);
            const auto backup=target+suffix;
            if (!writeNew(backup.c_str(),previous.data(),DWORD(previous.size())))
            {
                Bytes saved;
                if (!readFile(backup.c_str(),saved) || saved!=previous) return false;
            }
        }
        auto candidate=target+L".grtmp";
        if (!writeNew(candidate.c_str(),bytes,length)) return false;
        temp.swap(candidate);
        return true;
    }
    bool commit()
    {
        if (temp.empty()) return true;
        Bytes current;
        if (!readFile(target.c_str(),current) || current!=previous ||
            !MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH |
                (previous.empty() ? 0 : MOVEFILE_REPLACE_EXISTING))) return false;
        temp.clear();
        return true;
    }
};
}
