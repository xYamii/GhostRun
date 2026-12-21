#pragma once
#include "core/WindowsApi.h"
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#include <array>
#include <memory>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ghost
{
using SaveHash=std::array<BYTE,32>;

namespace saves
{
enum class Result { None, Loaded, Missing, Corrupt, Protected, Failed, Unavailable, ReplayFailed };

class File
{
public:
    HANDLE h=INVALID_HANDLE_VALUE;
    File()=default;
    File(const File&)=delete;
    ~File() { close(); }
    void close()
    {
        if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
        h=INVALID_HANDLE_VALUE;
    }
    template<size_t N>
    bool read(std::array<BYTE,N>& data) const
    {
        DWORD n{};
        return ReadFile(h,data.data(),DWORD(N),&n,nullptr) && n==N;
    }
};

inline bool digestBytes(const BYTE* data,DWORD length,SaveHash& result)
{
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0 &&
        BCryptHashData(hash,const_cast<BYTE*>(data),length,0)>=0 &&
        BCryptFinishHash(hash,result.data(),sizeof(result),0)>=0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}

template<size_t N>
inline bool digest(const std::array<BYTE,N>& block,SaveHash& result) { return digestBytes(block.data(),DWORD(N),result); }
inline void hexDigest(const SaveHash& result,char (&text)[65])
{
    constexpr char hex[]="0123456789abcdef";
    for (unsigned i=0;i<32;++i)
    {
        text[2*i]=hex[result[i]>>4];
        text[2*i+1]=hex[result[i]&15];
    }
    text[64]=0;
}
template<size_t N>
inline bool digest(const std::array<BYTE,N>& block, char (&text)[65])
{
    SaveHash result{};
    if (!digest(block,result)) return false;
    hexDigest(result,text);
    return true;
}
}
}
