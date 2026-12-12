#pragma once

#include <windows.h>
#include <memory>
#include <string_view>

namespace qing {
struct View;

// Create and use on the composing thread. The popup never takes keyboard focus.
class CandidateWindow {
public:
    CandidateWindow();
    ~CandidateWindow();
    CandidateWindow(const CandidateWindow&) = delete;
    CandidateWindow& operator=(const CandidateWindow&) = delete;

    // This menu-only action is handled by the host, outside the text edit session.
    static constexpr int dictionaryCommand = -11;
    static constexpr int statusCommand = -12;
    static constexpr int preeditCommand = -13;
    static constexpr int settingsCommand = -14;
    // Screen coordinates. All other choices are commands for Session::click.
    void show(RECT caret, const View& view, void (*callback)(void*, int), void* context,
              bool forceReading = false);
    void notify(RECT caret, std::wstring_view text);
    void hide();

private:
    friend struct CandidateWindowTest;
    struct Popup;
    std::unique_ptr<Popup> popup_, notice_;
};
} // namespace qing
