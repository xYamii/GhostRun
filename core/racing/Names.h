#pragma once
#include <array>
#include <cstring>
#include <cstdio>

namespace ghost
{
// Display names indexed by slot: up to 12 characters plus a "(n)" suffix
// added by uniqueNames. Empty entries fall back to P1 through P8.
constexpr size_t nameLength=12;
using RunnerName=std::array<char,16>;
using RunnerNames=std::array<RunnerName,8>;

// A player name is 1-12 printable ASCII characters without surrounding
// spaces or parentheses, which are reserved for the duplicate suffix.
template<class Char>
inline bool cleanName(const Char* text,size_t length,RunnerName& out)
{
    out={};
    if (!length || length>nameLength || text[0]==' ' || text[length-1]==' ') return false;
    for (size_t k=0;k<length;++k)
        if (text[k]<0x20 || text[k]>0x7E || text[k]=='(' || text[k]==')') return false;
    for (size_t k=0;k<length;++k) out[k]=char(text[k]);
    return true;
}

// Equal names (ignoring case) keep the lowest slot plain and number the
// rest: Jeff, Jeff(2), Jeff(3). Only labels change, never settings.
inline void uniqueNames(RunnerNames& names)
{
    const RunnerNames original=names;
    for (size_t i=1;i<names.size();++i)
    {
        if (!original[i][0]) continue;
        int copies=1;
        for (size_t k=0;k<i;++k)
            if (original[k][0] && !_stricmp(original[k].data(),original[i].data())) ++copies;
        if (copies>1) sprintf_s(names[i].data(),names[i].size(),"%.12s(%d)",original[i].data(),copies);
    }
}

inline void runnerLabel(const RunnerNames& names,int slot,char (&out)[16])
{
    if (unsigned(slot)<names.size() && names[slot][0]) sprintf_s(out,"%.15s",names[slot].data());
    else sprintf_s(out,"P%d",slot+1);
}
}
