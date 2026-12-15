#pragma once
#include "lexicon.hpp"
#include "lookup.hpp"
#include <iterator>
#include <string_view>
namespace qing::emoji_data {
struct Icon { const wchar_t* glyph; unsigned group; const char* keywords; };
inline constexpr Icon icons[]{
#include "emoji.inc"
};
inline constexpr const wchar_t* titles[]{L"常用",L"表情",L"人物与手势",L"动物与自然",
    L"美食",L"旅行",L"活动",L"物品",L"符号",L"旗帜"};
struct Alias { const char* word; const wchar_t* glyph; };
inline constexpr Alias aliases[]{
    {"xiaoku",L"😂"},{"haha",L"😄"},{"kaixin",L"😆"},{"weixiao",L"😊"},{"xiao",L"😊"},
    {"dianzan",L"👍"},{"zan",L"👍"},{"aixin",L"❤️"},{"hongxin",L"❤️"},{"ai",L"❤️"},
    {"bixin",L"🫶"},{"ku",L"😭"},{"daku",L"😭"},{"liulei",L"😢"},{"nanguo",L"😔"},
    {"wuyu",L"😑"},{"wu",L"🙈"},{"wulian",L"🤦"},{"han",L"😅"},{"gan'ga",L"😅"},
    {"ganga",L"😅"},{"xiexie",L"🙏"},{"baibai",L"👋"},{"zaijian",L"👋"},{"nihao",L"👋"},
    {"haode",L"👌"},{"ok",L"👌"},{"nice",L"👍"},{"yes",L"✅"},{"dui",L"✅"},{"cuo",L"❌"},
    {"laile",L"🙋"},{"guzhang",L"👏"},{"jiayou",L"💪"},{"woquan",L"✊"},{"woshou",L"🤝"},
    {"woaini",L"😘"},{"qinqin",L"😘"},{"baobao",L"🤗"},{"haixiu",L"☺️"},{"diaopi",L"😜"},
    {"jingya",L"😮"},{"zhenjing",L"😱"},{"shocked",L"😱"},{"shengqi",L"😡"},{"fennu",L"😠"},
    {"touxiao",L"🤭"},{"sikao",L"🤔"},{"yiwen",L"❓"},{"wenhao",L"❓"},{"kun",L"😴"},
    {"wanan",L"🌙"},{"mei",L"😍"},{"shuai",L"😎"},{"doge",L"🐶"},{"gou",L"🐶"},
    {"mao",L"🐱"},{"tutu",L"🐰"},{"xiongmao",L"🐼"},{"maomi",L"🐱"},{"gougou",L"🐶"},
    {"meigui",L"🌹"},{"hua",L"🌹"},{"taiyang",L"☀️"},{"yueliang",L"🌙"},{"xingxing",L"⭐"},
    {"shandian",L"⚡"},{"huo",L"🔥"},{"baoza",L"💥"},{"qiqiu",L"🎈"},{"liwu",L"🎁"},
    {"shengrikuaile",L"🎂"},{"dangao",L"🎂"},{"qingzhu",L"🎉"},{"gongxi",L"🎉"},
    {"hongbao",L"🧧"},{"xinniankuaile",L"🧨"},{"facaile",L"💰"},{"qian",L"💰"},
    {"kafei",L"☕"},{"pijiu",L"🍺"},{"ganbei",L"🍻"},{"nai'cha",L"🧋"},{"naicha",L"🧋"},
    {"pingguo",L"🍎"},{"xigua",L"🍉"},{"dan",L"🥚"},{"huojian",L"🚀"},{"feiji",L"✈️"},
    {"dianhua",L"📞"},{"shouji",L"📱"},{"diannao",L"💻"},{"shijian",L"⏰"},{"guoqi",L"🇨🇳"},
    {"love",L"❤️"},{"heart",L"❤️"},{"smile",L"😊"},{"cry",L"😭"},{"laugh",L"😂"},
    {"emoji",L"😀"},{"biaoqing",L"😀"}
};
inline constexpr LetterIndex<std::size(aliases)> aliasIndex([](size_t i){return aliases[i].word;});
inline std::wstring_view direct(std::string_view key) {
    if (key.size()<2 || key.size()>16) return {};
    for (auto i=aliasIndex.first(key);i;i=aliasIndex.next[i])
        if (key==aliases[i-1].word) return aliases[i-1].glyph;
    return {};
}
inline unsigned indexOf(std::wstring_view glyph) {
    for (unsigned i=0;i<std::size(icons);++i) if (glyph==icons[i].glyph) return i+1;
    return 0;
}
inline bool tokenMatch(std::string_view tokens,std::string_view raw,bool exact) {
    while (!tokens.empty()) {
        auto pos=tokens.find(' ');
        auto token=tokens.substr(0,pos);
        if (exact ? token==raw : token.starts_with(raw)) return true;
        if (pos==tokens.npos) break;
        tokens.remove_prefix(pos+1);
    }
    return false;
}
inline std::vector<Candidate> choose(std::string_view raw,unsigned category,const LONG* recent) {
    std::vector<Candidate> result;
    auto add=[&](std::wstring_view glyph){
        if (!glyph.empty()) result.push_back({std::wstring(glyph),unsigned(raw.size()),0});
    };
    auto unique=[&](std::wstring_view glyph) {
        for (auto& c:result) if(c.text==glyph) return;
        add(glyph);
    };
    if (raw.empty()) {
        if (!category) {
            if(recent) for(int i=0;i<15;++i) {
                auto number=static_cast<unsigned>(static_cast<const volatile LONG*>(recent)[i]);
                if(number && number<=std::size(icons)) unique(icons[number-1].glyph);
            }
            for(auto& a:aliases) unique(a.glyph);
        } else for(auto& e:icons) if(e.group==category) add(e.glyph);
    } else {
        add(direct(raw));
        for(bool exact : {true,false}) {
            for(auto& a:aliases) if (tokenMatch(a.word,raw,exact)) unique(a.glyph);
            for(auto& e:icons) {
                if(tokenMatch(e.keywords,raw,exact)) unique(e.glyph);
                if(result.size()>=120) break;
            }
            if(result.size()>=120) break;
        }
    }
    return result;
}
}
