#pragma once

#include <windows.h>
#include <string>
#include <string_view>

namespace baizhi {
// Both the standalone trial and the x64 text service live next to the editor.
// The 32-bit text service occupies the x86 subdirectory of the same installation.
inline std::wstring dictionaryDirectory(std::wstring_view modulePath, bool x86Service) {
    const bool absolute = modulePath.starts_with(L"\\\\") ||
        (modulePath.size() >= 3 && modulePath[1] == L':' && modulePath[2] == L'\\');
    if (!absolute) return {};
    auto end = modulePath.find_last_of(L'\\');
    if (end == std::wstring_view::npos) return {};
    if (x86Service) {
        if (end < 4 || modulePath[end - 4] != L'\\' ||
            CompareStringOrdinal(modulePath.data() + end - 3, 3, L"x86", 3, TRUE) != CSTR_EQUAL) return {};
        end -= 4;
    }
    return std::wstring(modulePath.substr(0, end + 1));
}

// A null module selects the trial executable. Never search the host's working
// directory or PATH, inherit handles, or include the composing text in argv.
enum class Companion { dictionary, settings };
inline bool launchCompanion(HMODULE module, Companion tool) {
    std::wstring source(32768, L'\0');
    const auto n = GetModuleFileNameW(module, source.data(), static_cast<DWORD>(source.size()));
    if (!n || n >= source.size()) return false;
    source.resize(n);
    const auto directory = dictionaryDirectory(source, module != nullptr && sizeof(void*) == 4);
    if (directory.empty()) return false;
    const auto path = directory + (tool == Companion::settings ? L"BaiZhi-IMC-Settings.exe" : L"BaiZhi-IMC-Dict.exe");
    std::wstring command = L"\"" + path + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, directory.c_str(), &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
inline bool launchDictionary(HMODULE module) { return launchCompanion(module, Companion::dictionary); }
inline bool launchSettings(HMODULE module) { return launchCompanion(module, Companion::settings); }
} // namespace baizhi
