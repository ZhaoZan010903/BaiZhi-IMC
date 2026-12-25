#include <baizhi/session.hpp>
#include "lexicon.hpp"
#include "context.hpp"
#include "custom.hpp"
#include "modes.hpp"
#include "emoji.hpp"
#include "arithmetic.hpp"
#include "terms.hpp"
#include "intelligence.hpp"
#include "quick.hpp"
#include "schemes.hpp"
#include "trends.hpp"
#include <utility>
#if defined(__ANDROID__) || defined(BAIZHI_UTF16)
#include "hant.hpp"
#endif

namespace baizhi {
namespace {
static_assert(View::emojiSlots<=32 && View::emojiGroups==std::size(emoji_data::titles));
std::wstring traditional(std::wstring_view text) {
#if defined(__ANDROID__) || defined(BAIZHI_UTF16)
    return hant::convert(text);
#else
    if (text.empty()) return {};
    wchar_t buffer[format::maxComposition*2+2];
    const int len=LCMapStringEx(L"zh-CN",LCMAP_TRADITIONAL_CHINESE,text.data(),int(text.size()),
                                buffer,ARRAYSIZE(buffer),nullptr,nullptr,0);
    return len>0 ? std::wstring(buffer,len) : std::wstring(text);
#endif
}
// The decoder proposes at most one edit. Locate its differing span without
// aligning the syllable separators, then project it back onto the reading.
// Only the extra letters are struck. Removing them leaves the corrected text.
void markEdit(View& v) {
    if(v.preedit.size()>format::maxComposition) return;
    wchar_t letters[format::maxComposition+2]{};
    unsigned positions[format::maxComposition+2]{};
    unsigned n=0;
    for (unsigned i=0; i<v.reading.size(); ++i) {
        if (v.reading[i]==L'\'') continue;
        if (n>=format::maxComposition+1) return;
        positions[n]=i;
        letters[n++]=v.reading[i];
    }
    positions[n]=unsigned(v.reading.size());
    std::wstring_view fixed(letters,n);
    std::wstring_view raw=v.preedit;
    wchar_t typed[format::maxComposition];
    unsigned breaks[format::maxComposition], breakCount=0;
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
    Wubi86 wubi;
    Preferences prefs;
    Habits habits;
    AdaptiveRanker adaptive;
    Intelligence brain;
    UserLexicon user;
    Modes modes;
    std::vector<uint32_t> pieces;
    std::string joinedCode;
    std::wstring joinedText;
    std::string raw;
    History previous;
    std::array<Intelligence::SavedField,Session::fieldSlots> fields{};
    // One short Han choice in RAM. Backspace alone never trains: require
    // complete erasure and a different confirmation for the same spelling.
    struct Correction {
        std::string code;
        std::wstring original;
        unsigned scheme{},erased{},context{};
        std::chrono::steady_clock::time_point time;
        bool recent() const {
            return !original.empty() && std::chrono::steady_clock::now()-time<std::chrono::seconds(4);
        }
    } correction;
    std::vector<Candidate> choices;
    std::shared_ptr<DecodeCache> cache;
    unsigned revision{},ruleRevision{};
    View view;
    // A click (or a slot key) can arrive from the page painted before a
    // privacy change. Keep only the changed slot numbers until the next
    // action. Never keep a second copy of the old page between keystrokes.
    struct Repaint {
        unsigned changed{};
        bool selected{}, refreshed{};
        bool slot(unsigned i) const {return i<View::emojiSlots && (changed & (1u<<i));}
    } repaint;
    bool singleQuote{}, doubleQuote{}, lastDigit{}, picking{};
    unsigned group{};
    std::string beforeEmoji;
    uint32_t readingRecord{};
    bool pathReading{};
    uint16_t readingTrend=UINT16_MAX,readingTopic=UINT16_MAX;
    bool latinReading{};
    bool initialized{}, startEnglish{};
    unsigned options{};
    void discardContext() {
        fields={};
        cache.reset();
        previous.clear();
        brain.reset();
        correction={};
        pieces.clear();joinedCode.clear();joinedText.clear();
        if(view.continuation) clear();
    }
    void refreshCandidates() {
        auto old=std::move(view.items);
        const int selected=view.selected,page=view.page;
        auto guard=repaint;
        cache.reset();
        choices.clear();
        update();
        guard.refreshed=true;
        for(unsigned i=0;i<std::max(old.size(),view.items.size());++i)
            if(page!=view.page || i>=old.size() || i>=view.items.size() || old[i]!=view.items[i])
                guard.changed|=1u<<i;
        guard.selected|=selected!=view.selected || guard.slot(unsigned(view.selected));
        repaint=guard;
    }
    void refresh(bool active=false) {
        // Keep a live composition bound to its original layout. Privacy and
        // disabled prediction settings take effect immediately and remain in
        // force through the final partial commit, even if toggled back on.
        const auto requested=modes.flags();
        if(view.continuation && !(requested & Modes::Continuous)) clear();
        const unsigned next=active ? (options|(requested&Modes::protection)):requested;
        const bool stale=brain.takeExpiry() || ((options^next)&(Modes::Scheme|Modes::protection));
        const auto rules=brain.memory.ruleRevision();
        const bool removed=std::exchange(ruleRevision,rules)!=rules;
        if(stale) discardContext();
        if(active) {
            options=next;
            if(stale || (removed && !(next&Modes::NoLearning))) refreshCandidates();
            return;
        }
        const bool english=(next&Modes::StartEnglish)!=0;
        adaptive.typos=!(next&Modes::NoTypos);
        options=next;
        if (!initialized || english!=startEnglish) modes.chinese=!english;
        initialized=true;
        startEnglish=english;
        if (view.scheme==3 && (options&Modes::Scheme)!=Modes::Scheme) wubi.unload();
        view.scheme=(options&Modes::Scheme)>>5;
        reflect();
    }

    void reflect() {
        view.preferredScheme=modes.scheme();
        view.shiftEnabled=!(modes.flags()&Modes::NoShift);
        view.chinese=modes.chinese;
        view.chinesePunctuation=modes.cnPunct();
        view.fullWidth=modes.wide();
        view.emoji=picking;
        view.emojiGroup=group;
        view.names=brain.names;
        view.statusBarVisible=modes.statusBarVisible();
        view.inlineMode=modes.inlineMode();
    }

    int pageSize() const {return picking ? View::emojiSlots : View::columns;}
    size_t inputLimit() const {
        return view.scheme || view.tools || picking || (options&Modes::NoLongSentences)
            ? format::maxInput : format::maxComposition;
    }
    const Candidate* selected() const {
        const size_t index=size_t(view.page)*pageSize()+view.selected;
        return index<choices.size() ? &choices[index] : nullptr;
    }
    void displayReading() {
        auto& v=view;
        v.strikeStart=v.insertStart=-1;
        v.strikeLength=v.insertLength=0;
        v.markedReading.clear();
        v.inlinePreedit.clear();
        if (picking || raw.empty()) return;
        if (v.editCaret>=0 || v.scheme || v.tools) {
            if (v.inlineMode) v.inlinePreedit=v.preedit;
            return;
        }
        const auto* choice=selected();
        const auto record=choice && choice->used==raw.size() ? choice->record : 0;
        const bool latin=choice && !record && choice->used==raw.size() && vocabulary::latin(choice->text);
        const auto trend=choice ? choice->trendOffset : UINT16_MAX;
        const auto topic=choice ? choice->topicId : UINT16_MAX;
        const bool path=choice && choice->path && !choice->path->display.empty();
        if (path || pathReading || latin!=latinReading || record!=readingRecord || trend!=readingTrend || topic!=readingTopic) {
            if (trend!=UINT16_MAX) v.reading=trend_data::reading(trend,raw);
            else if (topic!=UINT16_MAX) v.reading=topics::reading(topic);
            else if (latin) v.reading=v.preedit;
            else {
                auto exact=record || path ? candidateReading(lex,*choice,raw) : std::wstring{};
                v.reading=exact.empty() ? spaced(lex,raw) : std::move(exact);
            }
            readingRecord=record;
            pathReading=path;
            readingTrend=trend;
            readingTopic=topic;
            latinReading=latin;
        }
        if ((record || path) && choice->corrected) markEdit(v);
        else if (v.inlineMode) v.inlinePreedit=v.preedit;
    }
    std::wstring display(const Candidate& choice) const {
        return (options&Modes::Traditional) && !picking && !choice.transient
            ? traditional(choice.text) : choice.text;
    }
    void render() {
        reflect();
        auto& v = view;
        const auto perPage=pageSize();
        v.pageCount=int((choices.size()+perPage-1)/perPage);
        size_t start = static_cast<size_t>(v.page) * perPage;
        v.items.resize(std::min<size_t>(perPage,choices.size()-std::min(start,choices.size())));
        v.suggestion=-1;
        v.temporary=0;
        for (size_t i=0; i<v.items.size(); ++i) {
            auto& choice=choices[start+i];
            if(choice.transient) v.temporary|=1u<<i;
            if(choice.suggested && v.suggestion<0) v.suggestion=int(i);
            v.items[i]=display(choice);
        }
        v.selected = std::clamp(v.selected, 0, std::max(0, int(v.items.size())-1));
        v.hasNext = start + perPage < choices.size();
        displayReading();
        if(v.continuation) v.reading=L"接着写";
        else if(!v.scheme && !picking && !brain.names && raw=="v" && choices.empty())
            v.reading=L"v   ·   ve 表情面板    vx 搜索    vy 颜文字    vf 符号    v= 算式";
        else if(brain.names && !picking && !raw.empty() && !v.tools) {
            v.reading=L"人名  ·  "+v.preedit;
            if(auto choice=selected(); choice && choice->corrected && choice->path &&
                    !choice->path->display.empty())
                v.reading+=L" → "+choice->path->display;
            v.strikeLength=v.insertLength=0;
        }
    }
    void clear() {
        ++revision;
        repaint={};
        cache.reset();
        raw.clear();
        pieces.clear();
        joinedCode.clear();
        joinedText.clear();
        choices.clear();
        view.editCaret=-1;
        view.preedit.clear();
        view.reading.clear();
        view.items.clear();
        view.tools=view.arithmetic=false;
        view.temporary=0;
        view.continuation=false;
        view.suggestion=-1;
        view.page=view.selected=view.pageCount=0;
        view.emojiCommand=false;
        view.hasNext=false;
        readingRecord=0;
        beforeEmoji.clear();
        picking=false;
        group=0;
        reflect();
        displayReading();
    }
    void update() {
        ++revision;
        repaint={};
        view.continuation=false;
        view.tools=view.arithmetic=false;
        view.page = view.selected = 0;
        view.preedit.assign(raw.begin(),raw.end());
        if(!view.editable()) view.editCaret=-1;
        if(picking) {
            auto query=std::string_view(raw).substr(view.emojiCommand?2:0);
            if(view.emojiCommand && (raw=="vemoji" || raw=="vemjio")) query={};
            view.reading=query.empty()? std::wstring(emoji_data::titles[group])+L"  ·  输入拼音或英文"
                                      : L"表情  ·  "+std::wstring(query.begin(),query.end());
            choices=emoji_data::choose(query,group,(options&Modes::NoLearning) ? nullptr : modes.data->recent);
            if(choices.empty()) view.reading+=L"  ·  无匹配";
            render();
            return;
        }
        if(raw.size()>1 && raw.front()=='v' && (!view.scheme || raw[1]=='=')) {
            choices.clear();
            std::wstring title;
            view.arithmetic=arithmetic::active(raw);
            if(view.arithmetic) arithmetic::update(raw,choices,title);
            else if(!brain.names) symbols::command(raw,(options&Modes::NoLearning)?nullptr:modes.data->recent,choices,title);
            if(!title.empty()) {
                if(!view.arithmetic) user.add(choices,raw);
                view.tools=true;
                view.reading=title+L"  ·  "+view.preedit;
                if(!view.arithmetic && choices.empty()) view.reading+=L"  ·  无匹配";
                render();
                return;
            }
        }
        const Preferences neutral;
        const Habits empty;
        const auto& ranking=options&Modes::NoLearning ? neutral : prefs;
        const auto& memory=options&Modes::NoLearning ? empty : habits;
        const auto prior=options&Modes::NoContext ? std::wstring_view{} : std::wstring_view(previous.text);
        const auto* model=adaptive && !(options&(Modes::NoLearning|Modes::NoAdaptive)) ? &adaptive : nullptr;
        const DecodeOptions decoding{
            .typoCorrections=!(options&Modes::NoCorrection),
            .fuzzy=!(options&Modes::NoFuzzy),
            .longSentences=!(options&Modes::NoLongSentences),
            .contextModel=!(options&(Modes::NoContext|Modes::NoNeural|Modes::NoAdaptive|Modes::Cautious)),
            .priorReading=previous.reading,
            .model=model,
            .live=view.scheme?DecodeContext{}:brain.context(options),
            .cache=view.scheme?nullptr:&cache,
            .trace=view.scheme?nullptr:brain.history(options)
        };
        readingRecord=0;
        readingTrend=readingTopic=UINT16_MAX;
        if (view.scheme==3) {
            choices=wubi.decode(raw);
            view.reading=wubi.loaded() ? view.preedit : L"五笔词库不可用";
            const unsigned day=model ? Habits::today() : 0;
            for (auto& c:choices) {
                const auto code=scopedCode(3,std::string_view(raw).substr(0,c.used));
                float personal=ranking.bonus(code,c.text)+memory.boost(code,c.text,prior);
                c.score+=model ? model->score(lex,3,prior,raw,c,day,personal) : personal;
            }
            if (choices.size()>1) std::stable_sort(choices.begin(),choices.end(),
                [](const Candidate& a,const Candidate& b){return a.score>b.score;});
        } else if (view.scheme) {
            choices=decodeDouble(lex,ranking,memory,raw,prior,view.scheme==1,&view.reading,decoding);
        } else {
            choices=decode(lex,ranking,memory,raw,prior,&view.reading,decoding,std::move(choices));
            // Track the owner of the current reading before supplementary
            // words reorder the list. A new first choice needs its own split.
            readingRecord=!choices.empty() && choices.front().used==raw.size() ? choices.front().record : 0;
            pathReading=!choices.empty() && choices.front().path && !choices.front().path->display.empty();
            supplement(raw,choices,!(options&Modes::NoEnglish));
            if (!(options&Modes::NoTrends))
                addTrends(raw,choices,ranking,memory,prior,!(options&Modes::NoEmoji));
        }
        auto topic=view.scheme ? topics::Hit{} : brain.augment(options,raw,choices,ranking,memory,prior);
        latinReading=false;
        if(auto icon=emoji_data::direct(raw); !(options&Modes::NoEmoji) && !icon.empty()) {
            auto where=std::min<size_t>(choices.size(),2);
            choices.insert(choices.begin()+where,{std::wstring(icon),unsigned(raw.size()),0});
        }
        if (!(options&Modes::NoQuick)) quick::add(raw,choices);
        const auto* symbol=(!view.scheme && !brain.names) ? symbols::lookup(raw) : nullptr;
        symbols::preferName(symbol,raw,choices);
        brain.rank(lex,options,view.scheme,raw,choices,topic,&ranking,&memory,prior,model);
        if(symbol) symbols::add(symbol,raw,choices);
        if (!view.scheme) user.add(choices,raw);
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
        const int size=pageSize();
        const int next=std::clamp(view.page*size+view.selected+direction,0,int(choices.size())-1);
        const bool changed=next/size!=view.page;
        view.page=next/size;
        view.selected=next%size;
        if (changed) render();
        else displayReading();
    }
    std::wstring take(int item,bool explicitPick=true) {
        if (item < 0 || item >= static_cast<int>(view.items.size())) return {};
        unsigned index = view.page * pageSize() + item;
        auto& c = choices[index];
        std::wstring result = view.items[item];
        auto disabled=options|modes.flags();
        // A space or punctuation press over an automatic edit should not
        // teach the same mistake to future sessions. Explicit clicks,
        // number keys and choosing another candidate still train normally.
        if (c.corrected && !explicitPick && !index) disabled|=Modes::NoLearning;
        const bool safe=!language::sensitive(c.text);
        const bool learn=!(disabled&Modes::NoLearning) && safe;
        if (c.transient) {
            correction={};
            clear();
            previous.clear();
            brain.reset();
            return result;
        }
        if(picking || view.tools || (c.used==raw.size() && result==emoji_data::direct(raw))) {
            correction={};
            if (learn) modes.used(emoji_data::indexOf(result));
            clear();
            previous.clear();
            brain.reset();
            return result;
        }
        auto code = std::string_view(raw).substr(0,c.used);
        if((disabled&Modes::AutoSpace) && brain.hasSentence() &&
           ((brain.afterLatin() && vocabulary::han(result)) || (!brain.afterLatin() && vocabulary::latin(result))))
            result.insert(result.begin(),L' ');
        const bool auxiliary=c.suggested && (brain.names || c.text.size()>1);
        const bool replaced=learn && correction.erased==correction.original.size() && correction.recent() &&
            correction.scheme==view.scheme && correction.code==code &&
            c.text!=correction.original && c.used==raw.size() && vocabulary::han(c.text);
        Candidate rejected{replaced?std::move(correction.original):std::wstring{},c.used,0};
        const auto& rival=replaced ? rejected:choices.front();
        const auto replacedContext=replaced?correction.context:0u;
        correction={};
        if(learn && !c.corrected && !(disabled&Modes::NoAdaptive) && c.used==raw.size() && code.size()<=24 &&
           c.text.size()<=4 && vocabulary::han(c.text) && !code.empty() && result.size()==c.text.size())
            correction={std::string(code),c.text,view.scheme,0,view.scheme?0u:brain.choiceContext(disabled),
                        std::chrono::steady_clock::now()};
        brain.learn(lex,disabled,view.scheme,code,c,rival,replaced || index!=0,view.suggestion>=0,replaced,replacedContext);
        if (learn && !auxiliary && !code.empty() && !replacedContext) {
            auto scoped=scopedCode(view.scheme,code);
            prefs.learn(scoped,c.text,replaced || index != 0);
            const auto prior=(disabled&Modes::NoContext) ? std::wstring_view{} : std::wstring_view(previous.text);
            if (!(disabled&Modes::NoAdaptive) && adaptive)
                adaptive.learn(lex,view.scheme,prior,code,c,rival);
            habits.selected(scoped,c.text,prior,replaced || index != 0);
            if (!view.scheme && c.record && !c.correctedTail)
                habits.connect(prior,lex.size(),c.record,index!=0);
        }
        if (learn && !auxiliary && view.scheme!=3 && (c.used<raw.size() || !pieces.empty())) {
            // A recalled phrase has a record for its corrected tail only.
            pieces.push_back(c.correctedTail ? 0 : c.record);
            joinedCode+=code;
            joinedText+=c.text;
            if (c.used==raw.size() && joinedCode.size()<=format::maxInput) {
                auto scoped=scopedCode(view.scheme,joinedCode);
                habits.remember(scoped,joinedText,pieces,lex.size(),c.corrected ? c.used : 0);
                habits.selected(scoped,joinedText,{},true);
            }
        }
        view.editCaret=-1;
        cache.reset();
        raw.erase(0,c.used);
        if ((safe || language::contextOnly(c)) && !(disabled&Modes::NoContext)) previous.push(lex,c);
        else previous.clear();
        if (!raw.empty()) update();
        else clear();
        return result;
    }
};

Session::Session() : p(std::make_unique<State>()) {}
Session::~Session() = default;
void Session::prepareModes() { p->modes.open({}); p->refresh(); }
void Session::refreshModes() { p->refresh(composing() || emoji()); }
void Session::setEditorFlags(unsigned flags) {
    forgetFields();
    reset();
    p->modes.setEditorFlags(flags);
    refreshModes();
}
unsigned Session::modeFlags() const { return p->options; }
bool Session::canBufferLetter() const { return p->raw.size()<p->inputLimit(); }
bool Session::shiftEnabled() const { return !(p->modes.flags()&Modes::NoShift); }
bool Session::statusBarVisible() const { return p->modes.statusBarVisible(); }
bool Session::inlineMode() const { return p->modes.inlineMode(); }
void Session::toggleStatusBar() { p->modes.toggleStatusBar(); p->reflect(); }
bool Session::open(const std::wstring& path, const std::wstring& profile) {
    forgetFields();
    reset();
    if (!p->lex.open(path)) return false;
    p->wubi.prepare(path);
    p->prefs.open(profile);
    p->habits.open(profile);
    p->adaptive.open(profile);
    p->brain.memory.open(profile);
    p->brain.reset();
    p->user.open(profile);
    p->modes.open(profile);
    p->refresh();
    return true;
}
bool Session::replaceSpelling(std::string_view keys) {
    refreshModes();
    if (emoji() || !chinese() || p->view.scheme || keys.size()>p->inputLimit() ||
        keys.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=keys.npos) return false;
    if (keys.empty()) p->clear();
    else {
        if (p->raw.empty()) p->user.refresh();
        p->lastDigit=false;
        p->view.editCaret=-1;
        p->raw=keys;
        p->update();
    }
    return true;
}
void Session::reset() {
    p->correction={};
    p->brain.reset();
    p->clear();
    p->previous.clear();
    p->singleQuote = p->doubleQuote = p->lastDigit = false;
}
void Session::boundary() {
    refreshModes();
    p->correction={};
    p->brain.names=false;
    p->clear();
    p->previous.clear();
    p->brain.boundary(p->options);
    if ((p->options&Modes::Continuous) && !p->view.scheme && !(p->options&(Modes::NoContext|Modes::NoDialogue))) {
        p->brain.rank(p->lex,p->options,0,{},p->choices);
        p->view.continuation=!p->choices.empty();
        p->render();
    }
}
bool Session::pauseField(unsigned slot) {
    if(slot>=fieldSlots) return false;
    refreshModes();
    p->fields[slot]={};
    bool saved=chinese() && !composing() && !emoji() && !p->view.scheme &&
               p->brain.save(p->fields[slot],p->options);
    reset();
    return saved;
}
bool Session::resumeField(unsigned slot) {
    if(slot>=fieldSlots || composing() || emoji()) return false;
    refreshModes();
    reset();
    bool ok=chinese() && !p->view.scheme &&
            p->brain.restore(p->fields[slot],p->lex,p->options);
    forgetField(slot);
    return ok;
}
void Session::forgetField(unsigned slot) {
    if(slot<fieldSlots) p->fields[slot]={};
}
void Session::forgetFields() {p->fields={};}
void Session::clearLearning(bool rules) {
    forgetFields();
    p->prefs.clear();p->habits.clear();p->adaptive.clear();p->brain.memory.reset(rules);
    for(auto& icon:p->modes.data->recent) InterlockedExchange(&icon,0);
    reset();
}
const View& Session::view() const { return p->view; }
bool Session::gameChatEnabled() const {return !(p->modes.flags()&Modes::NoGameChat);}
unsigned Session::candidateCount() const {return unsigned(p->choices.size());}
unsigned Session::candidateRevision() const {return p->revision;}
unsigned Session::candidateIndex() const {return p->view.page*p->pageSize()+p->view.selected;}
std::wstring Session::candidateText(unsigned index) const {
    if (index>=candidateCount()) return {};
    const unsigned start=p->view.page*p->pageSize();
    if (index>=start && index-start<p->view.items.size()) return p->view.items[index-start];
    return p->display(p->choices[index]);
}
bool Session::highlight(unsigned index) {
    refreshModes();
    const auto stale=std::exchange(p->repaint,{});
    if(stale.refreshed && (index>=p->view.items.size() || stale.slot(index))) return false;
    if (index>=candidateCount()) return false;
    if (index!=candidateIndex()) p->step(int(index)-int(candidateIndex()));
    return true;
}
bool Session::composing() const { return !p->raw.empty(); }
bool Session::chinese() const { return p->modes.chinese; }
bool Session::chinesePunctuation() const {return p->modes.cnPunct();}
bool Session::fullWidth() const {return p->modes.wide();}
bool Session::emoji() const {return p->picking;}
void Session::toggle() { p->modes.chinese=!chinese(); reset(); }
void Session::passed(unsigned vk) {
    p->cache.reset();
    if(vk==VK_BACK && !composing() && p->correction.erased<p->correction.original.size() &&
       p->correction.recent())
        ++p->correction.erased;
    else p->correction={};
    p->brain.reset();
    if(p->view.continuation) p->clear();
    p->previous.clear();
    p->lastDigit=(vk>='0' && vk<='9') || (vk>=VK_NUMPAD0 && vk<=VK_NUMPAD9);
}

bool Session::wants(unsigned vk, bool shift) const {
    if(vk==VK_TAB) return false;
    if(p->view.continuation && vk==VK_ESCAPE) return true;
    if(!emoji() && (p->view.arithmetic || (p->raw=="v" && !p->view.scheme)) &&
       arithmetic::key(vk,shift,p->view.arithmetic)) return true;
    if (vk >= 'A' && vk <= 'Z') return emoji() || (chinese() && (!shift || composing())) || fullWidth();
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
    if (p->view.editCaret>=0 && (vk==VK_HOME || vk==VK_END || vk==VK_DELETE)) return true;
    switch (vk) {
    case VK_ESCAPE: case VK_RETURN: case VK_SPACE: case VK_BACK:
    case VK_OEM_MINUS: case VK_OEM_PLUS: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: return true;
    default: return false;
    }
}
std::wstring Session::click(int index) {
    refreshModes();
    const auto stale=std::exchange(p->repaint,{});
    if((index>=0 && stale.slot(unsigned(index))) || (index==-3 && stale.selected) ||
       (index<=pinCommand && index>=demoteCommand-4 && stale.slot(unsigned(-index)%10))) return {};
    if(index==editCommand || (index<=caretCommand && index>=caretCommand-int(format::maxComposition))) {
        auto& view=p->view;
        if(!view.editable()) return {};
        if(index==editCommand) view.editCaret=view.editCaret<0 ? int(p->raw.size()):-1;
        else {
            auto offset=caretCommand-index;
            if(offset>int(p->raw.size())) return {};
            view.editCaret=offset;
        }
        // Do not decode, train, or change the selected word on cursor motion.
        p->displayReading();
        return {};
    }
    if(index==mathCommand && !emoji() && !composing() && chinese()) {
        p->raw="v=";p->update();return {};
    }
    if(index==nameCommand && !emoji() && !p->view.scheme && !p->view.tools) {
        p->cache.reset();
        p->brain.names=!p->brain.names;
        if(composing()) p->update();
        else p->reflect();
        return {};
    }
    if(index<=pinCommand && index>=demoteCommand-4 && !emoji() && composing() &&
       !((p->options|p->modes.flags())&Modes::NoLearning)) {
        int slot=(-index)%10, action=index+slot;
        unsigned n=p->view.page*View::columns+slot;
        if(slot>=View::columns || n>=p->choices.size()) return {};
        const auto& c=p->choices[n];
        if(p->view.tools || c.transient || c.used!=p->raw.size() || language::sensitive(c.text)) return {};
        p->cache.reset();
        if(action==rememberName && !p->view.scheme) p->brain.rememberName(p->lex,p->raw,c.text);
        else if(action==unpinCommand || action==pinCommand || action==suppressCommand ||
                action==forgetCommand || action==promoteCommand || action==demoteCommand) {
            unsigned kind=action==pinCommand?Personal::Pin:action==suppressCommand?Personal::Hidden:
                          action==promoteCommand?Personal::Higher:action==demoteCommand?Personal::Lower:0u;
            if(action==forgetCommand) {
                auto scoped=scopedCode(p->view.scheme,p->raw);
                p->prefs.forget(scoped,c.text); p->habits.forget(scoped,c.text,p->previous.text,p->lex);
                p->adaptive.forget(p->view.scheme,p->previous.text,c.text);
                p->brain.memory.forget(fingerprint(c.text,2166136261u^p->view.scheme));
                if(!p->view.scheme) p->brain.forgetPreference(p->lex,c.text);
            }
            // Publish the invalidation only after removing all associated
            // rows, including phrases which had no explicit rule.
            p->brain.memory.set(p->view.scheme,p->raw,c.text,kind);
            p->ruleRevision=p->brain.memory.ruleRevision();
            if(action==forgetCommand) {
                p->brain.memory.invalidate();
                p->discardContext();
            }
        }
        p->update();
        return {};
    }
    if (index<=schemeCommand && index>=schemeCommand-3) {
        p->modes.set(Modes::Scheme,unsigned(schemeCommand-index)<<5);
        // Keep the current decoding and learned key namespace until commit.
        refreshModes();
        p->reflect();
        return {};
    }
    if (index == -13) {
        p->modes.toggleInline();
        p->render();
        return {};
    }
    if(index==-3) {
        std::wstring literal=emoji() && !p->view.emojiCommand ?
            std::wstring(p->beforeEmoji.begin(),p->beforeEmoji.end()) : p->view.preedit;
        // An unambiguous Chinese phrase can be followed by English without
        // dropping it. Preserve a lone key or an unconfirmed typo literally.
        if (auto c=p->selected(); !emoji() && c && c->used==p->raw.size() && !c->corrected &&
            !c->transient && c->text.size()>1 && c->text.front()>=0x3400 && p->raw.size()>1)
            literal=p->take(p->view.selected);
        toggle(); return literal;
    }
    if(index==-4 || index==-5) {
        if(index==-4) p->modes.marks(); else p->modes.width();
        p->singleQuote=p->doubleQuote=p->lastDigit=false;
        p->reflect(); return {};
    }
    if(index==-6 && !emoji()) {
        p->view.editCaret=-1;
        p->picking=true; p->group=0; p->beforeEmoji=p->raw;
        p->update(); return {};
    }
    if(emoji() && (index==-7 || (index<=emojiGroupCommand && index>emojiGroupCommand-View::emojiGroups))) {
        p->group=index==-7 ? (p->group+1)%View::emojiGroups : unsigned(emojiGroupCommand-index);
        p->raw.resize(p->view.emojiCommand ? 2 : 0);
        p->update(); return {};
    }
    if((index==-6 || index==-8) && emoji()) {
        if (p->view.emojiCommand) {p->clear();return {};}
        p->raw=std::move(p->beforeEmoji); p->picking=false;
        if(p->raw.empty()) p->clear(); else p->update();
        return {};
    }
    if (index == -1 || index == -2) { p->page(index == -1 ? -1 : 1); return {}; }
    return p->take(index);
}
std::wstring Session::key(unsigned vk, bool shift) {
    refreshModes();
    if (!wants(vk,shift)) return {};
    const auto stale=std::exchange(p->repaint,{});
    if(!shift && vk>='1' && vk<='5' && stale.slot(vk-'1')) return {};
    if(stale.selected && (vk==VK_SPACE || (emoji() && vk==VK_RETURN))) return {};
    auto& v = p->view;
    auto& raw = p->raw;
    p->lastDigit=false;
    if(emoji()) {
        if(vk==VK_ESCAPE || (vk==VK_BACK && raw.empty())) return click(-8);
        if(vk==VK_BACK) {
            raw.pop_back();
            if(v.emojiCommand && raw.size()==1) {
                p->picking=v.emojiCommand=false;
                p->group=0;
            }
            p->update(); return {};
        }
        if(vk==VK_RETURN && v.emojiCommand) {
            auto literal=v.preedit;
            reset();return literal;
        }
        if(vk==VK_RETURN || vk==VK_SPACE) return p->take(v.selected);
        if(vk>='1' && vk<='5') return p->take(vk-'1');
        if(vk>='A' && vk<='Z') {
            if(raw.size()<format::maxInput) raw+=char(vk-'A'+'a');
            p->update(); return {};
        }
        if(vk==VK_OEM_MINUS || vk==VK_PRIOR) p->page(-1);
        else if(vk==VK_OEM_PLUS || vk==VK_NEXT) p->page(1);
        else p->step(vk==VK_UP ? -View::columns : vk==VK_DOWN ? View::columns : vk==VK_LEFT ? -1 : 1);
        return {};
    }
    if (vk == VK_ESCAPE) { reset(); return {}; }
    if(v.editCaret>=0 && !shift) {
        auto& caret=v.editCaret;
        const int length=int(raw.size());
        if(vk==VK_HOME || vk==VK_END || vk==VK_LEFT || vk==VK_RIGHT) {
            if(vk==VK_HOME) caret=0;
            else if(vk==VK_END) caret=length;
            else caret=std::clamp(caret+(vk==VK_LEFT?-1:1),0,length);
            return {};
        }
        if(vk==VK_BACK || vk==VK_DELETE) {
            if(vk==VK_BACK) {
                if(!caret) return {};
                --caret;
            } else if(caret==length) return {};
            raw.erase(size_t(caret),1);
            // Never leave an initial or doubled syllable separator.
            if(size_t(caret)<raw.size() && raw[caret]=='\'' && (!caret || raw[caret-1]=='\''))
                raw.erase(size_t(caret),1);
            if(raw.empty()) {p->brain.names=false;p->clear();} else p->update();
            return {};
        }
        if((vk>='A' && vk<='Z') || vk==VK_OEM_7) {
            if(raw.size()>=p->inputLimit()) return {};
            if(vk==VK_OEM_7 && (!caret || raw[caret-1]=='\'' || (caret<length && raw[caret]=='\''))) return {};
            const char letter=vk==VK_OEM_7 ? '\'':char(vk-'A'+'a');
            raw.insert(size_t(caret),1,letter);
            ++caret;
            p->update();
            return {};
        }
    }
    if(v.arithmetic || (!v.scheme && raw=="v")) {
        if(char c=arithmetic::key(vk,shift,v.arithmetic)) {
            if(c=='=' && v.arithmetic) return p->take(v.selected);
            if(raw.size()<format::maxInput) {raw+=c;p->update();}
            return {};
        }
        if(v.arithmetic) {
            if(vk==VK_BACK && raw=="v=") {reset();return {};}
            if(vk==VK_SPACE) return p->take(v.selected);
            if((vk>='A' && vk<='Z') || vk==VK_OEM_7) return {};
        }
        if(!v.scheme && shift && (vk=='E' || vk=='X' || vk=='Y')) shift=false;
    }
    if(v.tools && shift && vk>='A' && vk<='Z') shift=false;
    if (chinese() && !shift && vk >= 'A' && vk <= 'Z') {
        if (raw.empty() && !v.scheme) p->user.refresh();
        std::wstring overflow;
        if (!canBufferLetter()) {
            overflow = v.preedit;
            reset();
        }
        raw += char(vk - 'A' + 'a');
        if (raw=="ve" && !v.scheme && !p->brain.names) {
            p->picking=v.emojiCommand=true;
            p->group=0;
        }
        p->update();
        return overflow;
    }
    if (vk == VK_OEM_7 && !shift && composing()) {
        if (raw.back() != '\'' && raw.size() < p->inputLimit()) {
            raw += '\'';
            p->update();
        }
        return {};
    }
    if (composing() && !shift && (vk==VK_OEM_4 || vk==VK_OEM_6)) {
        if(stale.selected) return {};
        const auto* choice=p->selected();
        if (choice && choice->used==raw.size() && !choice->transient) {
            auto part=quick::character(v.items[v.selected],vk==VK_OEM_6);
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
            if(stale.selected) return {};
            if (!v.items.empty()) text = p->take(v.selected,false);
            if (composing()) text += v.preedit;
        }
        if (vk == VK_OEM_7 && chinesePunctuation()) {
            bool& close = shift ? p->doubleQuote : p->singleQuote;
            if (close) mark = shift ? L"”" : L"’";
            close = !close;
        }
        if(mark.empty() || (mark==L"/" && fullWidth())) text+=fullWidth()?widen(ch):ch;
        else text+=mark;
        // Classify the emitted mark, not its physical key. Shift + period
        // closes a Chinese book title and must not trigger a next-turn reply.
        const wchar_t emitted=mark.empty()?ch:mark.front();
        if(std::wstring_view(L"。！？；.!?;").find(emitted)!=std::wstring_view::npos)
            boundary();
        else {
            p->correction={};
            if(std::wstring_view(L"，、：《》【】｛｝（）“”‘’").find(emitted)!=std::wstring_view::npos)
                p->brain.clause(p->options);
            else p->brain.reset();
            p->clear();p->previous.clear();
        }
        return text;
    }
    if (vk == VK_BACK) {
        raw.pop_back();
        if (raw.empty()) {p->brain.names=false;p->clear();} else p->update();
    } else if (vk == VK_RETURN || (vk == VK_SPACE && v.items.empty())) {
        auto literal = v.preedit;
        reset();
        return literal;
    } else if (vk == VK_SPACE) {
        return p->take(v.selected,false);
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
