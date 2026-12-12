#pragma once
#include <windows.h>
#include <compressapi.h>
#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace paper {
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;
using Digest = std::array<unsigned char,32>;
struct Item { const wchar_t* path; bool trial; };
inline constexpr Item files[] = {
    {L"QingIME03.dll",false}, {L"x86\\QingIME03.dll",false}, {L"qing.lex",true},
    {L"QingDict.exe",true}, {L"QingProfile.exe",false}, {L"Setup.ps1",false},
    {L"Uninstall.cmd",false}, {L"QingTry.exe",true}, {L"LICENSE.llvm.txt",true},
    {L"LICENSE.rime-ice.txt",true}, {L"LICENSE.unicode.txt",true},
    {L"wubi.lex",true}, {L"BaiZhiSettings.exe",true},
    {L"LICENSE.wubi.txt",true}, {L"LICENSE.txt",true}
};
constexpr uint32_t maxBytes=100*1024*1024;
constexpr int resourceId=201;
struct Header { uint32_t plain, compressed; Digest sha256; };
static_assert(sizeof(Header)==40);
inline void require(bool value) {
    if (!value) throw std::runtime_error("Package operation failed");
}
inline Digest sha256(Bytes& bytes) {
    Digest digest{};
    BCRYPT_ALG_HANDLE algorithm{};
    require(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0);
    auto result=BCryptHash(algorithm,nullptr,0,bytes.data(),ULONG(bytes.size()),digest.data(),ULONG(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm,0);
    require(result==0);
    return digest;
}
inline Bytes readFile(const fs::path& path) {
    auto size=fs::file_size(path);
    require(size>0 && size<=maxBytes);
    Bytes bytes(size);
    std::ifstream input(path,std::ios::binary);
    require(bool(input.read(reinterpret_cast<char*>(bytes.data()),size)));
    return bytes;
}
}
