#include <jni.h>
#include <baizhi/session.hpp>
#include <t9.hpp>
#include <custom.hpp>
#include <modes.hpp>
#include <adaptive.hpp>
#include <personal.hpp>
#include <symbols.hpp>
#include "hant.hpp"

namespace {
using namespace baizhi;
using Text = std::u16string;
Text read(JNIEnv* env,jstring str) {
    if (!str) return {};
    Text s(env->GetStringLength(str),0);
    env->GetStringRegion(str,0,s.size(),reinterpret_cast<jchar*>(s.data()));
    return s;
}
jstring java(JNIEnv* env,std::u16string_view s) {
    return env->NewString(reinterpret_cast<const jchar*>(s.empty() ? u"" : s.data()),s.size());
}

struct Engine {
    Text dir;
    Session session;
    T9 t9;
    bool opened{};
    // One key per raw character, including explicit apostrophes. This keeps
    // partial candidate consumption and the 96-character bound in sync.
    std::string digits;
    std::vector<std::string> alternatives;

    void clearDigits() {
        digits.clear();
        alternatives.clear();
    }

    void resolve(bool replace=true) {
        // Only decode the open segment. The preceding letters may have been
        // chosen manually, so rebuilding them from their digits would be lossy.
        const auto split=digits.rfind('\'');
        const size_t start=split==digits.npos ? 0 : split+1;
        const auto& raw=session.view().preedit;
        if (start>raw.size()) {clearDigits(); return;}
        std::string prefix(raw.begin(),raw.begin()+start);
        const auto tail=std::string_view(digits).substr(start);
        unsigned flags=session.modeFlags();
        alternatives=t9.spellings(tail,!(flags&Modes::NoLearning),!(flags&Modes::NoTrends));
        if (start) for (auto& code:alternatives) code.insert(0,prefix);
        if (!replace) return;
        if (!alternatives.empty()) session.replaceSpelling(alternatives.front());
        else {
            // A trailing separator keeps the prefix until the next key.
            // A run without a dictionary hit still has an editable spelling.
            for (char c:tail) prefix+=t9_data::bases[c-'2'];
            session.replaceSpelling(prefix);
        }
    }

    void learnSegments(std::string_view spelling) {
        // The digit index only accepts 2–9. Learn the committed pieces, never
        // the apostrophes, the pending suffix or a selection abandoned by Back.
        const std::string_view keys(digits);
        size_t from=0;
        for (size_t i=0;i<=spelling.size();++i) {
            if (i<spelling.size() && spelling[i]!='\'') continue;
            if (i>from) t9.learn(keys.substr(from,i-from),spelling.substr(from,i-from));
            from=i+1;
        }
    }

    Text tick(int action,int value,bool shift) {
        if(action==10) {session.boundary();clearDigits();return {};}
        if(action==8 || action==9) {
            clearDigits();
            if(action==8) session.pauseField(0);
            else session.resumeField(0);
            return {};
        }
        if(action==7) {session.passed(VK_BACK);clearDigits();return {};}
        if (action==2 || action==5) {
            clearDigits();
            if (action==5) session.setEditorFlags(value);
            else {
                session.forgetFields();
                session.reset();
                session.refreshModes();
            }
            return {};
        }
        if (action==3 || action==4) {
            if (session.emoji() || !session.chinese() || session.view().scheme) return {};
            if (action==4) {
                if (size_t(value)<alternatives.size()) session.replaceSpelling(alternatives[value]);
            } else if (value>=2 && value<=9 && digits.size()<t9_data::limit) {
                if (!opened) opened=t9.open(dir+u"/t9.lex",dir+u"/user.t9");
                digits+=char('0'+value);
                resolve();
            }
            return {};
        }
        if (action!=0 && action!=1) return {};
        const bool wasEmoji=session.emoji();
        if (action==0 && value==VK_OEM_7 && !shift && !digits.empty() && !wasEmoji) {
            if (digits.back()!='\'' && digits.size()<t9_data::limit) {
                session.key(VK_OEM_7,false);
                digits+='\'';
                alternatives.clear();
            }
            return {};
        }
        if (action==0 && value==VK_BACK && !digits.empty() && !wasEmoji) {
            const bool unlock=digits.back()=='\'';
            digits.pop_back();
            if (unlock) session.key(VK_BACK,false);
            resolve(!unlock); // Keep the earlier choice when unlocking it.
            return {};
        }
        const unsigned slot=action==1 && value>=0 ? unsigned(value) : 0;
        const bool choose=!wasEmoji && !digits.empty() && !session.view().items.empty() &&
            slot<session.view().items.size() && !(session.view().temporary&(1u<<slot)) &&
            ((action==1 && value>=0) || (action==0 && value==VK_SPACE));
        std::string spelling;
        if (choose) {
            const auto& raw=session.view().preedit;
            spelling.assign(raw.begin(),raw.end());
        }
        Text commit;
        if (action==1) commit=session.click(value);
        else if (session.wants(value,shift)) commit=session.key(value,shift);
        else if (char16_t c=printable(value,shift)) {
            commit+=c;
            session.passed(value);
        }
        if (!digits.empty() && !session.emoji()) {
            const size_t remain=session.view().preedit.size();
            if (remain<digits.size()) {
                const size_t used=digits.size()-remain;
                if (choose && !commit.empty() && !(session.modeFlags()&Modes::NoLearning))
                    learnSegments(std::string_view(spelling).substr(0,used));
                if (!remain) clearDigits();
                else {
                    digits.erase(0,used);
                    resolve(false); // Keep the precise uncommitted suffix selected by Session.
                }
            } else if (remain!=digits.size()) clearDigits();
        }
        return commit;
    }
};
}

extern "C" JNIEXPORT jlong JNICALL Java_im_baizhi_Bridge_create(JNIEnv* env,jclass,jstring dir,jint flags) {
    auto e=std::make_unique<Engine>();
    e->dir=read(env,dir);
    auto user=e->dir+u"/user";
    if (!e->session.open(e->dir+u"/baizhi.lex",user)) return 0;
    e->session.setEditorFlags(flags);
    return reinterpret_cast<jlong>(e.release());
}

extern "C" JNIEXPORT void JNICALL Java_im_baizhi_Bridge_destroy(JNIEnv*,jclass,jlong pointer) {
    delete reinterpret_cast<Engine*>(pointer);
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_im_baizhi_Bridge_tick(
        JNIEnv* env,jclass,jlong pointer,jint action,jint value,jboolean shift,jintArray meta) {
    auto& e=*reinterpret_cast<Engine*>(pointer);
    auto commit=e.tick(action,value,shift);
    const auto& v=e.session.view();
    const int flags=v.chinese | (v.chinesePunctuation<<1) | (v.fullWidth<<2) | (v.emoji<<3) |
                    (v.inlineMode<<4) | ((v.page>0)<<5) | (v.hasNext<<6) |
                    (v.names<<7) | (v.continuation<<8) | ((v.suggestion+1)<<9) |
                    (v.tools<<12) | (v.arithmetic<<13) | int(v.temporary<<14);
    const jint info[]={flags,v.strikeStart,v.strikeLength,v.insertStart,v.insertLength,jint(v.items.size())};
    env->SetIntArrayRegion(meta,0,6,info);
    if(env->ExceptionCheck()) return nullptr;
    auto array=env->NewObjectArray(5+v.items.size()+(v.emoji?0:e.alternatives.size()),
                                   env->FindClass("java/lang/String"),nullptr);
    if (!array) return nullptr;
    int pos=0;
    auto put=[&](std::u16string_view str) {
        jstring item=java(env,str);
        if(!item) return false;
        env->SetObjectArrayElement(array,pos++,item);
        env->DeleteLocalRef(item);
        return !env->ExceptionCheck();
    };
    if(!put(commit) || !put(v.preedit) || !put(v.markedReading.empty()?v.reading:v.markedReading) ||
       !put(v.inlinePreedit) || !put(v.emoji?Text{}:Text(e.digits.begin(),e.digits.end()))) return nullptr;
    for (auto& word:v.items) if(!put(word)) return nullptr;
    if (!v.emoji) for (auto& code:e.alternatives) if(!put(Text(code.begin(),code.end()))) return nullptr;
    return array;
}

extern "C" JNIEXPORT jstring JNICALL Java_im_baizhi_Bridge_emojiName(JNIEnv* env,jclass,jstring glyph) {
    auto label=emoji_data::nameOf(read(env,glyph));
    return label.empty() ? nullptr : java(env,label);
}

// Titles and whole UTF-16 strings come from the same tables as Windows.
extern "C" JNIEXPORT jobjectArray JNICALL Java_im_baizhi_Bridge_symbols(JNIEnv* env,jclass,jint group) {
    symbols::List items;
    if(group==-1) for(auto& section:symbols::sections) items.push_back(section.title);
    else if(unsigned(group)<symbols::Count) items=symbols::section(unsigned(group));
    auto array=env->NewObjectArray(jsize(items.size()),env->FindClass("java/lang/String"),nullptr);
    if(!array) return nullptr;
    for(size_t i=0;i<items.size();++i) {
        auto word=java(env,items[i]);
        if(!word) return nullptr;
        env->SetObjectArrayElement(array,jsize(i),word);
        env->DeleteLocalRef(word);
    }
    return array;
}

extern "C" JNIEXPORT jstring JNICALL Java_im_baizhi_Bridge_dictionary(JNIEnv* env,jclass,jstring dir,jstring content) {
    auto user=read(env,dir)+u"/user";
    if (content) {
        Text error;
        baizhi::UserLexicon::save(user,read(env,content),error);
        return java(env,error);
    }
    baizhi::UserLexicon words;
    words.open(user);
    return java(env,words.source());
}

extern "C" JNIEXPORT jstring JNICALL Java_im_baizhi_Bridge_traditional(JNIEnv* env,jclass,jstring text) {
    return java(env,baizhi::hant::convert(read(env,text)));
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_im_baizhi_Bridge_learning(
        JNIEnv* env,jclass,jstring dir,jint action,jstring row) {
    auto folder=read(env,dir), user=folder+u"/user";
    Personal data;
    if(!data.open(user)) return nullptr;
    if(action==1 || action==2) {
        // Clearing a profile needs no dictionary. In particular, avoid a
        // second 183 MB mapping and a third personal map on 32-bit Android.
        Preferences prefs,t9;
        Habits habits;
        AdaptiveRanker adaptive;
        Modes settings;
        prefs.open(user);habits.open(user);adaptive.open(user);settings.open(user);
        t9.open(user+u".t9");
        prefs.clear();habits.clear();adaptive.clear();t9.clear();
        for(auto& icon:settings.data->recent) InterlockedExchange(&icon,0);
        data.reset(action==2);
    }
    const auto remove=row?read(env,row):Text{};
    std::vector<Text> entries;
    data.list([&](const Personal::Rule& r) {
        constexpr const char16_t* types[]{u"",u"短码",u"固定",u"人名",u"隐藏",u"优先",u"降权",u"英文"};
        constexpr const char16_t* schemes[]{u"全拼",u"小鹤",u"自然码",u"五笔"};
        Text label=Text(types[r.kind])+u" · "+schemes[r.scheme]+u"  ";
        label.append(r.key().begin(),r.key().end());label+=u"  →  ";label+=r.text();
        if(action==3 && remove==label) data.set(r.scheme,r.key(),r.text(),0);
        else entries.push_back(std::move(label));
    });
    std::sort(entries.begin(),entries.end());
    auto array=env->NewObjectArray(jsize(entries.size()),env->FindClass("java/lang/String"),nullptr);
    if(!array) return nullptr;
    for(size_t i=0;i<entries.size();++i) {
        auto item=java(env,entries[i]);
        if(!item) return nullptr;
        env->SetObjectArrayElement(array,jsize(i),item);
        env->DeleteLocalRef(item);
        if(env->ExceptionCheck()) return nullptr;
    }
    return array;
}
