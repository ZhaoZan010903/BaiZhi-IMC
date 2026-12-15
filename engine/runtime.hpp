#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#if defined(__ANDROID__) || defined(BAIZHI_UTF16)
#include "platform.hpp"
#else
#include "../win/storage.hpp"
#endif

namespace baizhi {
static_assert(sizeof(LONG)==4 && std::atomic_ref<LONG>::is_always_lock_free);
inline unsigned sharedRead(const LONG& value) {
    // Both LLVM targets provide an acquire load for a const mapped word.
    return static_cast<unsigned>(__atomic_load_n(&value,__ATOMIC_ACQUIRE));
}
inline unsigned brainDay() {
    using namespace std::chrono;
    return unsigned(duration_cast<hours>(system_clock::now().time_since_epoch()).count()/24);
}

// An explicit profile is a filename stem, including on Android. Empty selects
// the desktop profile. A disabled session must never open a backing file.
inline std::wstring profileFile(const std::wstring& stem,const wchar_t* leaf,const wchar_t* suffix) {
    if(stem==L":disabled:") return {};
    return stem.empty() ? userFile(leaf) : stem+suffix;
}
template<class T> T* profileMap(Mapping& map,const std::wstring& stem,const wchar_t* leaf,const wchar_t* suffix) {
    const auto file=profileFile(stem,leaf,suffix);
    uint32_t ignored{};
    return file.empty() ? nullptr : static_cast<T*>(map.map(file,sizeof(T),ignored));
}
} // namespace baizhi
