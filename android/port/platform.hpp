#pragma once

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace baizhi {
// Session uses these logical keys internally, independent of Android KeyEvent values.
enum : unsigned {
    VK_BACK=8, VK_TAB=9, VK_RETURN=13, VK_ESCAPE=27, VK_SPACE=32, VK_PRIOR=33, VK_NEXT=34,
    VK_END=35, VK_HOME=36, VK_DELETE=46,
    VK_LEFT=37, VK_UP=38, VK_RIGHT=39, VK_DOWN=40, VK_NUMPAD0=96, VK_NUMPAD9=105,
    VK_MULTIPLY=106, VK_DIVIDE=111,
    VK_OEM_1=186, VK_OEM_PLUS=187, VK_OEM_COMMA=188, VK_OEM_MINUS=189,
    VK_OEM_PERIOD=190, VK_OEM_2=191, VK_OEM_3=192, VK_OEM_4=219,
    VK_OEM_5=220, VK_OEM_6=221, VK_OEM_7=222
};

using LONG = int32_t;
inline LONG InterlockedExchange(LONG* word, LONG value) {
    return __atomic_exchange_n(word,value,__ATOMIC_SEQ_CST);
}
inline LONG InterlockedXor(LONG* word, LONG mask) {
    return __atomic_fetch_xor(word,mask,__ATOMIC_SEQ_CST);
}
inline LONG InterlockedCompareExchange(LONG* word, LONG update, LONG expected) {
    __atomic_compare_exchange_n(word,&expected,update,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
    return expected;
}

// Android passes an explicit app-private profile. No fallback to shared storage.
inline std::u16string userFile(const char16_t*) { return {}; }

class Mapping {
    void* base_{MAP_FAILED};
    size_t length_{};
    void reset() {
        if (base_!=MAP_FAILED) munmap(base_,length_);
        base_=MAP_FAILED;
        length_=0;
    }
public:
    Mapping()=default;
    Mapping(const Mapping&)=delete;
    Mapping& operator=(const Mapping&)=delete;
    ~Mapping() { reset(); }
    void* map(const std::u16string& file, uint32_t writableBytes, uint32_t& size) {
        reset();
        size=0;
        if (file.empty() || writableBytes >= (1u<<30)) return nullptr;
        const int flags=O_CLOEXEC|O_NOFOLLOW|(writableBytes ? O_RDWR|O_CREAT : O_RDONLY);
        int fd=::open(std::filesystem::path(file).c_str(),flags,0600);
        if (fd<0) return nullptr;
        struct stat info{};
        if (fstat(fd,&info)==0 && S_ISREG(info.st_mode) && info.st_size>=0 && info.st_size<(1LL<<30)) {
            // Never truncate an existing mapped profile or dictionary.
            if (writableBytes && info.st_size==0 && ftruncate(fd,writableBytes)==0)
                info.st_size=writableBytes;
            if (info.st_size && (!writableBytes || info.st_size==writableBytes)) {
                length_=size_t(info.st_size);
                int prot=PROT_READ|(writableBytes ? PROT_WRITE : 0);
                base_=mmap(nullptr,length_,prot,MAP_SHARED,fd,0);
            }
        }
        ::close(fd);
        if (base_==MAP_FAILED) return nullptr;
        size=uint32_t(length_);
        return base_;
    }
};

struct FileStamp {
    uint64_t inode;
    time_t seconds;
    long nanos;
    bool operator==(const FileStamp&) const = default;
    static bool read(const std::u16string& path,FileStamp& result) {
        struct stat info{};
        if (lstat(std::filesystem::path(path).c_str(),&info)!=0 || !S_ISREG(info.st_mode)) return false;
        result={info.st_ino,info.st_mtim.tv_sec,info.st_mtim.tv_nsec};
        return true;
    }
};

inline uint64_t uptimeMillis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline std::u16string decimal(unsigned n) {
    auto s=std::to_string(n);
    return {s.begin(),s.end()};
}

// UserLexicon may still have the old file mapped. Switch in the new inode only
// after the complete dictionary is durable. A failed write keeps the old one.
inline bool replaceFile(const std::u16string& path,std::string_view bytes) {
    const std::filesystem::path target(path);
    auto tmp=target.string()+".XXXXXX";
    const int fd=mkstemp(tmp.data());
    if (fd<0) return false;
    while (!bytes.empty()) {
        auto n=::write(fd,bytes.data(),bytes.size());
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        bytes.remove_prefix(n);
    }
    bool ok=bytes.empty() && fsync(fd)==0;
    if (::close(fd)==0 && ok && ::rename(tmp.c_str(),target.c_str())==0) return true;
    unlink(tmp.c_str());
    return false;
}
} // namespace baizhi
