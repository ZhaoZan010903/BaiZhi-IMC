// Each entry has a fixed destination compiled into the installer. The bundle
// contains data and checksums only, never paths or commands.
#include "bundle.hpp"
#include <cstdio>
#include <cwchar>
using namespace paper;

int wmain(int argc,wchar_t** argv) try {
    require(argc==3);
    std::ofstream out(fs::path(argv[2]),std::ios::binary|std::ios::trunc);
    for(auto& file:files) {
        const auto path=fs::path(argv[1])/file.path;
        if(fs::file_size(path)>file.limit) {
            std::fwprintf(stderr,L"Installer resource %ls exceeds %u bytes.\n",file.path,file.limit);
            return 1;
        }
        auto plain=readFile(path,file.limit);
        COMPRESSOR_HANDLE codec{};
        require(CreateCompressor(COMPRESS_ALGORITHM_LZMS,nullptr,&codec));
        size_t n=0;
        Compress(codec,plain.data(),plain.size(),nullptr,0,&n);
        require(n>0 && n<=file.limit);
        Bytes packed(n);
        require(Compress(codec,plain.data(),plain.size(),packed.data(),packed.size(),&n));
        CloseCompressor(codec);
        Header head{uint32_t(plain.size()),uint32_t(n),sha256(plain)};
        out.write(reinterpret_cast<char*>(&head),sizeof(head));
        out.write(reinterpret_cast<const char*>(packed.data()),n);
        require(bool(out));
    }
    out.close();
    require(bool(out));
    std::printf("Packaged %zu verified resources\n",std::size(files));
    return 0;
} catch(...) {
    std::fputs("Could not build the installer payload.\n",stderr);
    return 1;
}
