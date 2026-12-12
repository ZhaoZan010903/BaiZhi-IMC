#include <qing/session.hpp>
#include "lexicon.hpp"
#include "custom.hpp"
#include "modes.hpp"
#include "emoji.hpp"
#include "terms.hpp"
#include "quick.hpp"
#include <utility>

namespace qing {
namespace {
constexpr int perPage = 5;
// The decoder proposes at most one edit. Locate its differing span without
// aligning the syllable separators, then project it back onto the reading.
// Only the extra letters are struck. Removing them leaves the corrected text.
void markEdit(View& v) {
    wchar_t letters[format::maxInput+2]{};
    unsigned positions[format::maxInput+2]{};
    unsigned n=0;
    for (unsigned i=0; i<v.reading.size(); ++i) {
        if (v.reading[i]==L'\'') continue;
        if (n>=format::maxInput+1) return;
        positions[n]=i;
        letters[n++]=v.reading[i];
    }
    positions[n]=unsigned(v.reading.size());
    std::wstring_view fixed(letters,n);
    std::wstring_view raw=v.preedit;
    wchar_t typed[format::maxInput];
    unsigned breaks[format::maxInput], breakCount=0;
    const bool explicitSplit=raw.find(L'\'')!=raw.npos;
    if (explicitSplit) {
        unsigned size=0;
        for (auto ch:raw) {
            if (ch==L'\'') breaks[breakCount++]=size;
            else typed[size++]=ch;
        }
        raw={typed,size};
    }
    if (v.inlineMode) v.inlinePreedit=explicitSplit ? std::wstring_view(v.reading) : fixed;
    unsigned left=0,rawEnd=unsigned(raw.size()),right=n;
    while (left<rawEnd && left<n && raw[left]==fixed[left]) ++left;
    while (rawEnd>left && right>left && raw[rawEnd-1]==fixed[right-1]) {
        --rawEnd; --right;
    }
    if (left==rawEnd && left==right) return;
    // A stale dictionary offset must never strike an entire learned phrase.
    if (rawEnd-left>2 || right-left>2) {
        if (v.inlineMode) v.inlinePreedit=v.preedit;
        return;
    }
    const auto splitAt=[&](unsigned i) {
        return i && i<n && positions[i]>positions[i-1]+1;
    };
    // Identical adjacent letters can belong to different syllables. In
    // zhon'guo the first g is missing, in zhong'uo it is the second one.
    if (explicitSplit && right!=rawEnd) {
        auto aligned=[&] {
            for (unsigned i=0;i<breakCount;++i) {
                const auto edge=breaks[i];
                if (edge==left && rawEnd==left && splitAt(right)) continue;
                if (!splitAt(edge<=left ? edge : edge-rawEnd+right)) return false;
            }
            return true;
        };
        while (left && !aligned() && raw[rawEnd-1]==fixed[right-1]) {
            --left; --rawEnd; --right;
        }
    }
    v.markedReading=v.reading;
    if (rawEnd>left) {
        auto at=positions[left];
        if (right==left && splitAt(left) &&
            std::find(breaks,breaks+breakCount,rawEnd)!=breaks+breakCount) --at;
        v.strikeStart=int(at);
        v.strikeLength=int(rawEnd-left);
        v.markedReading.insert(at,raw,left,rawEnd-left);
    }
    if (right>left) {
        v.insertStart=int(positions[left])+v.strikeLength;
        v.insertLength=int(positions[right-1]+1-positions[left]);
    }
}
std::wstring_view punctuation(unsigned vk, bool shift) {
    switch (vk) {
    case VK_OEM_COMMA: return shift ? L"《" : L"，";
    case VK_OEM_PERIOD: return shift ? L"》" : L"。";
    case VK_OEM_1: return shift ? L"：" : L"；";
    case VK_OEM_2: return shift ? L"？" : L"/";
    case VK_OEM_3: return shift ? L"～" : L"·";
    case VK_OEM_4: return shift ? L"｛" : L"【";
    case VK_OEM_6: return shift ? L"｝" : L"】";
    case VK_OEM_5: return shift ? L"｜" : L"、";
    case VK_OEM_7: return shift ? L"“" : L"‘";
    case VK_OEM_MINUS: return shift ? L"——" : L"";
    case '1': return shift ? L"！" : L"";
    case '4': return shift ? L"￥" : L"";
    case '6': return shift ? L"……" : L"";
    case '9': return shift ? L"（" : L"";
    case '0': return shift ? L"）" : L"";
    default: return {};
    }
}
}

struct Session::State {
    Lexicon lex;
    Preferences prefs;
    Habits habits;
    UserLexicon user;
    Modes modes;
    std::vector<uint32_t> pieces;
    std::string joinedCode;
    std::wstring joinedText;
    std::string raw;
    std::wstring previous;
    std::vector<Candidate> choices;
    View view;
    bool singleQuote{}, doubleQuote{}, lastDigit{}, picking{};
    unsigned group{};
    std::string beforeEmoji;
    uint32_t readingRecord{};
    bool latinReading{};

    void reflect() {
        view.chinese=modes.chinese;
        view.chinesePunctuation=modes.cnPunct();
        view.fullWidth=modes.wide();
        view.emoji=picking;
        view.statusBarVisible=modes.statusBarVisible();
        view.inlineMode=modes.inlineMode();
    }

    const Candidate* selected() const {
        const size_t index=size_t(view.page)*perPage+view.selected;
        return index<choices.size() ? &choices[index] : nullptr;
    }
    void displayReading() {
        auto& v=view;
        v.strikeStart=v.insertStart=-1;
        v.strikeLength=v.insertLength=0;
        v.markedReading.clear();
        v.inlinePreedit.clear();
        if (picking || raw.empty()) return;
        const auto* choice=selected();
        const auto record=choice && choice->used==raw.size() ? choice->record : 0;
        const bool latin=choice && !choice->transient && !record && choice->used==raw.size() &&
            !choice->text.empty() && choice->text.front()<128 &&
            std::all_of(choice->text.begin(),choice->text.end(),[](wchar_t ch){return ch<128;});
        if (latin!=latinReading || record!=readingRecord) {
            if (latin) v.reading=v.preedit;
            else {
                auto exact=record ? candidateReading(lex,*choice,raw) : std::wstring{};
                v.reading=exact.empty() ? spaced(lex,raw) : std::move(exact);
            }
            readingRecord=record;
            latinReading=latin;
        }
        if (record && choice->corrected) markEdit(v);
        else if (v.inlineMode) v.inlinePreedit=v.preedit;
    }
    void render() {
        reflect();
        auto& v = view;
        size_t start = static_cast<size_t>(v.page) * perPage;
        v.items.resize(std::min<size_t>(perPage,choices.size()-std::min(start,choices.size())));
        for (size_t i=0; i<v.items.size(); ++i) v.items[i]=choices[start+i].text;
        v.selected = std::clamp(v.selected, 0, std::max(0, int(v.items.size())-1));
        v.hasNext = start + perPage < choices.size();
        displayReading();
    }
    void clear() {
        raw.clear();
        pieces.clear();
        joinedCode.clear();
        joinedText.clear();
        choices.clear();
        view.preedit.clear();
        view.reading.clear();
        view.items.clear();
        view.page=view.selected=0;
        view.hasNext=false;
        readingRecord=0;
        beforeEmoji.clear();
        picking=false;
        group=0;
        reflect();
        displayReading();
    }
    void update() {
        view.page = view.selected = 0;
        view.preedit.assign(raw.begin(),raw.end());
        if(picking) {
            view.reading=raw.empty()? std::wstring(emoji_data::titles[group])+L"  ·  输入拼音或英文"
                                    : L"表情  ·  "+view.preedit;
            choices=emoji_data::choose(raw,group,modes.data->recent);
            if(choices.empty()) view.reading+=L"  ·  无匹配";
            render();
            return;
        }
        choices = decode(lex, prefs, habits, raw, previous, &view.reading);
        latinReading=false;
        readingRecord=!choices.empty() && choices.front().used==raw.size() ? choices.front().record : 0;
        supplement(raw,choices);
        if(auto icon=emoji_data::direct(raw); !icon.empty()) {
            auto where=std::min<size_t>(choices.size(),2);
            choices.insert(choices.begin()+where,{std::wstring(icon),unsigned(raw.size()),0});
        }
        quick::add(raw,choices);
        user.add(choices,raw);
        render();
    }
    void page(int direction) {
        if ((direction > 0 && view.hasNext) || (direction < 0 && view.page)) {
            view.page += direction;
            view.selected = 0;
            render();
        }
    }
    void step(int direction) {
        if (view.items.empty()) return;
        int next = view.selected + direction;
        if (next < 0 && view.page) { page(-1); view.selected = perPage-1; }
        else if (next == static_cast<int>(view.items.size())) page(1);
        else if (next >= 0) view.selected = next;
        displayReading();
    }
    std::wstring take(int item) {
        if (item < 0 || item >= static_cast<int>(view.items.size())) return {};
        unsigned index = view.page * perPage + item;
        auto& c = choices[index];
        std::wstring result = c.text;
        if (c.transient) {
            clear();
            previous.clear();
            return result;
        }
        if(picking || (c.used==raw.size() && result==emoji_data::direct(raw))) {
            modes.used(emoji_data::indexOf(result));
            clear();
            previous.clear();
            return result;
        }
        auto code = std::string_view(raw).substr(0,c.used);
        prefs.learn(code, result, index != 0);
        habits.selected(code,result,previous,index != 0);
        if (c.used<raw.size() || !pieces.empty()) {
            // A recalled phrase has a record for its corrected tail only.
            pieces.push_back(c.correctedTail ? 0 : c.record);
            joinedCode+=code;
            joinedText+=result;
            if (c.used==raw.size() && joinedCode.size()<=format::maxInput) {
                habits.remember(joinedCode,joinedText,pieces,lex.size(),c.corrected ? c.used : 0);
                habits.selected(joinedCode,joinedText,{},true);
            }
        }
        raw.erase(0,c.used);
        previous += result;
        if (previous.size() > 8) previous.erase(0,previous.size()-8);
        if (!raw.empty()) update();
        else clear();
        return result;
    }
};

Session::Session() : p(std::make_unique<State>()) {}
Session::~Session() = default;
void Session::prepareModes() { p->modes.open({}); p->reflect(); }
bool Session::statusBarVisible() const { return p->modes.statusBarVisible(); }
bool Session::inlineMode() const { return p->modes.inlineMode(); }
void Session::toggleStatusBar() { p->modes.toggleStatusBar(); p->reflect(); }
bool Session::open(const std::wstring& path, const std::wstring& profile) {
    reset();
    if (!p->lex.open(path)) return false;
    p->prefs.open(profile);
    p->habits.open(profile);
    p->user.open(profile);
    p->modes.open(profile);
    p->reflect();
    return true;
}
void Session::reset() {
    p->clear();
    p->previous.clear();
    p->singleQuote = p->doubleQuote = p->lastDigit = false;
}
const View& Session::view() const { return p->view; }
bool Session::composing() const { return !p->raw.empty(); }
bool Session::chinese() const { return p->modes.chinese; }
bool Session::chinesePunctuation() const {return p->modes.cnPunct();}
bool Session::fullWidth() const {return p->modes.wide();}
bool Session::emoji() const {return p->picking;}
void Session::toggle() { p->modes.chinese=!chinese(); reset(); }
void Session::passed(unsigned vk) {
    p->lastDigit=(vk>='0' && vk<='9') || (vk>=VK_NUMPAD0 && vk<=VK_NUMPAD9);
}

bool Session::wants(unsigned vk, bool shift) const {
    if(vk==VK_TAB) return false;
    if (vk >= 'A' && vk <= 'Z') return emoji() || (chinese() && !shift) || fullWidth();
    if(emoji()) {
        if(vk==VK_ESCAPE || vk==VK_BACK || vk==VK_RETURN || vk==VK_SPACE ||
           vk==VK_NEXT || vk==VK_PRIOR || vk==VK_LEFT || vk==VK_RIGHT ||
           vk==VK_UP || vk==VK_DOWN || vk==VK_OEM_PLUS || vk==VK_OEM_MINUS ||
           (vk>='1' && vk<='5')) return true;
        return false;
    }
    if (p->lastDigit && !composing() && !fullWidth() &&
        ((vk==VK_OEM_PERIOD && !shift) || (vk==VK_OEM_1 && shift))) return false;
    if (fullWidth() && printable(vk,shift)) return true;
    if ((chinesePunctuation() || composing()) && !punctuation(vk,shift).empty()) return true;
    if (shift) return false;
    if (!composing()) return false;
    if (vk >= '0' && vk <= '9') return true;
    switch (vk) {
    case VK_ESCAPE: case VK_RETURN: case VK_SPACE: case VK_BACK:
    case VK_OEM_MINUS: case VK_OEM_PLUS: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: return true;
    default: return false;
    }
}
std::wstring Session::click(int index) {
    if (index == -13) {
        p->modes.toggleInline();
        p->render();
        return {};
    }
    if(index==-3) {
        std::wstring literal=emoji() ? std::wstring(p->beforeEmoji.begin(),p->beforeEmoji.end()) : p->view.preedit;
        toggle(); return literal;
    }
    if(index==-4 || index==-5) {
        if(index==-4) p->modes.marks(); else p->modes.width();
        p->singleQuote=p->doubleQuote=p->lastDigit=false;
        p->reflect(); return {};
    }
    if(index==-6 && !emoji()) {
        p->picking=true; p->group=0; p->beforeEmoji=p->raw;
        p->update(); return {};
    }
    if(index==-7 && emoji()) {
        p->group=(p->group+1)%std::size(emoji_data::titles);
        p->raw.clear(); p->update(); return {};
    }
    if((index==-6 || index==-8) && emoji()) {
        p->raw=std::move(p->beforeEmoji); p->picking=false;
        if(p->raw.empty()) p->clear(); else p->update();
        return {};
    }
    if (index == -1 || index == -2) { p->page(index == -1 ? -1 : 1); return {}; }
    return p->take(index);
}
std::wstring Session::key(unsigned vk, bool shift) {
    if (!wants(vk,shift)) return {};
    auto& v = p->view;
    auto& raw = p->raw;
    p->lastDigit=false;
    if(emoji()) {
        if(vk==VK_ESCAPE || (vk==VK_BACK && raw.empty())) return click(-8);
        if(vk==VK_BACK) {raw.pop_back(); p->update(); return {};}
        if(vk==VK_RETURN || vk==VK_SPACE) return p->take(v.selected);
        if(vk>='1' && vk<='5') return p->take(vk-'1');
        if(vk>='A' && vk<='Z') {
            if(raw.size()<format::maxInput) raw+=char(vk-'A'+'a');
            p->update(); return {};
        }
        if(vk==VK_OEM_MINUS || vk==VK_PRIOR) p->page(-1);
        else if(vk==VK_OEM_PLUS || vk==VK_NEXT) p->page(1);
        else p->step((vk==VK_LEFT || vk==VK_UP) ? -1 : 1);
        return {};
    }
    if (vk == VK_ESCAPE) { reset(); return {}; }
    if (chinese() && !shift && vk >= 'A' && vk <= 'Z') {
        if (raw.empty()) p->user.refresh();
        std::wstring overflow;
        if (raw.size() >= format::maxInput) {
            overflow = v.preedit;
            reset();
        }
        raw += char(vk - 'A' + 'a');
        p->update();
        return overflow;
    }
    if (vk == VK_OEM_7 && !shift && composing()) {
        if (raw.back() != '\'' && raw.size() < format::maxInput) {
            raw += '\'';
            p->update();
        }
        return {};
    }
    if (composing() && !shift && (vk==VK_OEM_4 || vk==VK_OEM_6)) {
        const auto* choice=p->selected();
        if (choice && choice->used==raw.size() && !choice->transient) {
            auto part=quick::character(choice->text,vk==VK_OEM_6);
            if (!part.empty()) {
                std::wstring result(part);
                reset();
                return result;
            }
        }
    }
    bool selectKey=composing() && !shift && (vk==VK_SPACE || vk==VK_OEM_MINUS ||
                   vk==VK_OEM_PLUS || (vk>='0' && vk<='9'));
    auto ch=printable(vk,shift);
    if (!selectKey && ch) {
        auto mark = chinesePunctuation() ? punctuation(vk,shift) : std::wstring_view{};
        std::wstring text;
        if (composing()) {
            if (!v.items.empty()) text = p->take(v.selected);
            if (composing()) text += v.preedit;
        }
        if (vk == VK_OEM_7 && chinesePunctuation()) {
            bool& close = shift ? p->doubleQuote : p->singleQuote;
            if (close) mark = shift ? L"”" : L"’";
            close = !close;
        }
        if(mark.empty() || (mark==L"/" && fullWidth())) text+=fullWidth()?widen(ch):ch;
        else text+=mark;
        p->clear();
        p->previous.clear();
        return text;
    }
    if (vk == VK_BACK) {
        raw.pop_back();
        if (raw.empty()) p->clear(); else p->update();
    } else if (vk == VK_RETURN || (vk == VK_SPACE && v.items.empty())) {
        auto literal = v.preedit;
        reset();
        return literal;
    } else if (vk == VK_SPACE) {
        return p->take(v.selected);
    } else if (vk >= '1' && vk <= '5' && vk-'1' < v.items.size()) {
        return p->take(vk-'1');
    } else if (vk >= '0' && vk <= '9') {
        auto text = v.preedit + (fullWidth()?widen(wchar_t(vk)):wchar_t(vk));
        reset();
        return text;
    } else if (vk == VK_PRIOR || vk == VK_OEM_MINUS) p->page(-1);
    else if (vk == VK_NEXT || vk == VK_OEM_PLUS) p->page(1);
    else if (vk == VK_LEFT || vk == VK_UP) p->step(-1);
    else if (vk == VK_RIGHT || vk == VK_DOWN) p->step(1);
    return {};
}
}
