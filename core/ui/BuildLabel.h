#pragma once
#include "core/packs/Storage.h"

namespace ghost
{
struct ModuleLabel
{
    char text[64]{};

    // Match the ZIP suffix from package.py. Keep the release and protocol
    // visible even if the ASI loader makes the file inaccessible.
    ModuleLabel(const char* product,const char* version,HMODULE module,unsigned protocol)
    {
        sprintf_s(text,"%s %s  p%u",product,version,protocol);
        if (!module) return;
        wchar_t path[MAX_PATH]{};
        const DWORD length=GetModuleFileNameW(module,path,MAX_PATH);
        if (!length || length>=MAX_PATH) return;
        saves::File file;
        file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE|FILE_SHARE_WRITE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        LARGE_INTEGER size{};
        if (file.h==INVALID_HANDLE_VALUE || !GetFileSizeEx(file.h,&size) ||
            size.QuadPart<=0 || size.QuadPart>16*1024*1024) return;
        std::unique_ptr<BYTE[]> data(new(std::nothrow) BYTE[size.LowPart]);
        DWORD read{};
        SaveHash hash{};
        if (data && ReadFile(file.h,data.get(),size.LowPart,&read,nullptr) && read==size.LowPart &&
            saves::digestBytes(data.get(),read,hash))
        {
            char suffix[10]{};
            sprintf_s(suffix,"-%02X%02X%02X%02X",hash[0],hash[1],hash[2],hash[3]);
            strcat_s(text,suffix);
        }
    }
};
}
