#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace baizhi {
struct View {
    static constexpr int columns=5, emojiRows=5, emojiSlots=columns*emojiRows, emojiGroups=10;
    std::wstring preedit;
    std::vector<std::wstring> items;
    int selected = 0;
    int page = 0;
    bool hasNext = false;
    std::wstring reading;
    // The raw editing buffer is always preedit. Display-only annotations never
    // become part of a host composition, personal word or literal commit.
    std::wstring inlinePreedit, markedReading;
    int strikeStart = -1, strikeLength = 0, insertStart = -1, insertLength = 0;
    bool inlineMode = false;
    bool chinese = true;
    bool chinesePunctuation = true;
    bool fullWidth = false;
    bool emoji = false;
    bool tools = false, arithmetic = false;
    unsigned temporary = 0; // Bit per visible slot without word-learning actions.
    bool statusBarVisible = true;
    unsigned scheme = 0;
    bool shiftEnabled = true;
    bool names = false, continuation = false;
    int suggestion = -1;
    unsigned preferredScheme = 0; // A menu change takes effect on the next composition.
    int pageCount=0;
    unsigned emojiGroup=0;
    bool emojiCommand=false; // 've' is part of preedit, never part of the search.
    int editCaret=-1; // Offset in the raw input. Negative keeps ordinary candidate navigation.
    bool editable() const {
        return !preedit.empty() && !scheme && !emoji && !tools && !continuation && preedit.front()!=L'v';
    }
};

class Session {
public:
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Optional override for tests. An empty path uses the per-user LocalAppData directory.
    bool open(const std::wstring& lexPath, const std::wstring& profilePath = {});
    // Read only the 64-byte preferences block on focus. Defer the dictionary
    // and personal ranking until a key needs them.
    void prepareModes();
    void refreshModes();
    // Reset for a host-configured editor. Its privacy flags belong only to
    // this session. Desktop callers continue to use shared preferences.
    void setEditorFlags(unsigned flags);
    unsigned modeFlags() const;
    // Whether a regular letter fits the current layout without overflowing.
    bool canBufferLetter() const;
    bool shiftEnabled() const;
    bool statusBarVisible() const;
    bool gameChatEnabled() const;
    bool inlineMode() const;
    void toggleStatusBar();
    bool wants(unsigned vk, bool shift) const;
    void passed(unsigned vk);
    std::wstring key(unsigned vk, bool shift);
    static constexpr int schemeCommand = -20; // Subtract layout index (0..3).
    static constexpr int nameCommand = -30;
    static constexpr int mathCommand = -31;
    static constexpr int editCommand=-300, caretCommand=-400; // Subtract the raw offset from caretCommand.
    static constexpr int emojiGroupCommand=-200; // Subtract the zero-based group.
    // Right-click actions encode the visible slot (0..4) in the units digit.
    static constexpr int pinCommand=-40, unpinCommand=-50, rememberName=-60,
        suppressCommand=-70, forgetCommand=-80, promoteCommand=-110, demoteCommand=-120;
    void boundary();
    // Optional per-editor, in-memory history. Hosts provide slot numbers
    // only after verifying document identity and the unchanged caret.
    static constexpr unsigned fieldSlots=4;
    bool pauseField(unsigned slot);
    bool resumeField(unsigned slot);
    void forgetField(unsigned slot);
    void forgetFields();
    void clearLearning(bool rules=false);
    std::wstring click(int index);
    const View& view() const;
    // TSF clients can draw a different number of rows. Use absolute indices
    // and the same display conversion as the local popup for every page.
    unsigned candidateCount() const;
    unsigned candidateIndex() const;
    unsigned candidateRevision() const;
    std::wstring candidateText(unsigned index) const;
    bool highlight(unsigned index);
    bool composing() const;
    bool chinese() const;
    bool chinesePunctuation() const;
    bool fullWidth() const;
    bool emoji() const;
    void toggle();
    // Replace an in-progress phonetic reading in one pass (e.g. a T9 choice).
    bool replaceSpelling(std::string_view keys);
    void reset();
private:
    struct State;
    std::unique_ptr<State> p;
};
}
