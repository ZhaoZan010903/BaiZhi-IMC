#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include <string_view>

namespace fixture {
namespace fs=std::filesystem;
// Build the profile before opening any mappings, close them before cleanup.
// A test never falls back to an existing directory or a live user's settings.
struct Profile {
    const fs::path dir=fs::temp_directory_path()/(L"BaiZhi-test-"+std::to_wstring(GetCurrentProcessId())+
                                                  L"-"+std::to_wstring(GetTickCount64()));
    const std::wstring stem=(dir/L"sample").wstring();
    Profile() {
        if(!fs::create_directory(dir)) throw std::runtime_error("could not create isolated test profile");
    }
    Profile(const Profile&)=delete;
    Profile& operator=(const Profile&)=delete;
    ~Profile() {
        std::error_code ec;
        for(auto suffix:{L"",L".links",L".adaptive",L".habits",L".modes",L".intelligence",L".words",L".lex",L".unfiltered"})
            fs::remove(stem+suffix,ec);
        fs::remove(dir,ec);
    }
};
template<class Session> void type(Session& session,std::string_view code) {
    for(char c:code) session.key(c=='\''?VK_OEM_7:c-'a'+'A',false);
}
} // namespace fixture
