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
// Only the mapped main dictionary needs more space for the sparse language tables.
struct Item { const wchar_t* path; bool trial; uint32_t limit=100u*1024*1024; };
inline constexpr Item files[] = {
    {L"BaiZhi-IMC.dll",false}, {L"x86\\BaiZhi-IMC.dll",false}, {L"baizhi.lex",true,192u*1024*1024},
    {L"BaiZhi-IMC-Dict.exe",true}, {L"BaiZhi-IMC-Profile.exe",false}, {L"Setup.ps1",false},
    {L"Uninstall.cmd",false}, {L"BaiZhi-IMC-Try.exe",true}, {L"LICENSE.llvm.txt",true},
    {L"LICENSE.rime-ice.txt",true}, {L"LICENSE.unicode.txt",true},
    {L"wubi.lex",true}, {L"BaiZhi-IMC-Settings.exe",true},
    {L"LICENSE.wubi.txt",true}, {L"LICENSE.txt",true}
};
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
inline Bytes readFile(const fs::path& path,uint32_t limit) {
    auto size=fs::file_size(path);
    require(size>0 && size<=limit);
    Bytes bytes(size);
    std::ifstream input(path,std::ios::binary);
    require(bool(input.read(reinterpret_cast<char*>(bytes.data()),size)));
    return bytes;
}
}
