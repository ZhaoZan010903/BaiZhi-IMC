#pragma once

#include <memory>

namespace baizhi {
// A non-activating, per-input-thread window. Only its position is persisted here.
class StatusBar {
public:
    StatusBar();
    ~StatusBar();
    StatusBar(const StatusBar&) = delete;
    StatusBar& operator=(const StatusBar&) = delete;

    // -3 language, -4 punctuation, -5 width, -6 emoji, plus CandidateWindow menu commands.
    void show(bool chinese, bool chinesePunctuation, bool fullWidth, bool emoji,
              void (*callback)(void*, int), void* context, bool shiftEnabled = true, bool inlineMode = false,
              unsigned scheme = 0);
    void hide();
    void resetPosition();

private:
    friend struct StatusBarTest;
    struct Bar;
    std::unique_ptr<Bar> bar_;
};
} // namespace baizhi
