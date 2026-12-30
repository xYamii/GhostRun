#pragma once
#include "core/WindowsApi.h"
#include <cstdio>

namespace ghost
{
inline void formatTime(DWORD ms,char (&out)[16])
{
    if (ms<3600000) sprintf_s(out,"%02lu:%02lu.%03lu",ms/60000,ms/1000%60,ms%1000);
    else sprintf_s(out,"%lu:%02lu:%02lu.%03lu",ms/3600000,ms/60000%60,ms/1000%60,ms%1000);
}
inline void formatGap(DWORD ms,char (&out)[16])
{
    if (ms<60000) sprintf_s(out,"+%lu.%03lu",ms/1000,ms%1000);
    else if (ms<3600000) sprintf_s(out,"+%lu:%02lu.%03lu",ms/60000,ms/1000%60,ms%1000);
    else sprintf_s(out,"+%lu:%02lu:%02lu.%03lu",ms/3600000,ms/60000%60,ms/1000%60,ms%1000);
}
}
