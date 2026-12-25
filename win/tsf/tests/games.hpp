#pragma once
#include "../ui_api.hpp"
#include "personal.hpp"

// Registered on the real TSF thread manager of the private test document.
// No game, installed profile, desktop-wide hook or keyboard queue is used.
struct ChatUI final : ITfUIElementSink {
    ITfUIElementMgr* ui{};
    ULONG refs=1;
    UINT starts{},updates{},ends{};
    DWORD id=DWORD(-1),flags{};
    BOOL popup=FALSE;
    bool tryReentry{};
    ComPtr<ITfCandidateListUIElementBehavior> last;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if(iid!=IID_IUnknown && iid!=__uuidof(ITfUIElementSink)) return E_NOINTERFACE;
        *out=static_cast<ITfUIElementSink*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override {return --refs;}
    HRESULT STDMETHODCALLTYPE BeginUIElement(DWORD next,BOOL* show) override {
        CHECK(show && starts==ends);
        id=next;
        *show=popup;
        ++starts;
        return S_OK;
    }
    void get() {
        ComPtr<ITfUIElement> element;
        HR(ui->GetUIElement(id,element.GetAddressOf()));
        ComPtr<ITfCandidateListUIElement> basic;
        HR(element->QueryInterface(candidate_list,reinterpret_cast<void**>(basic.GetAddressOf())));
        HR(element->QueryInterface(candidate_behavior,reinterpret_cast<void**>(last.ReleaseAndGetAddressOf())));
        CHECK(basic.Get()==last.Get());
    }
    HRESULT STDMETHODCALLTYPE UpdateUIElement(DWORD event) override {
        CHECK(id==event && starts==ends+1);
        get();
        HR(last->GetUpdatedFlags(&flags));
        CHECK(flags);
        ++updates;
        if (tryReentry) {
            tryReentry=false;
            CHECK(last->Finalize()==TF_E_LOCKED);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndUIElement(DWORD event) override {
        CHECK(id==event && starts==ends+1);
        ++ends;
        return S_OK;
    }
    std::wstring word(UINT index) {
        BSTR str{};
        HR(last->GetString(index,&str));
        CHECK(str);
        std::wstring s(str,SysStringLen(str));
        SysFreeString(str);
        return s;
    }
    UINT selected() {
        UINT n{};
        HR(last->GetSelection(&n));
        return n;
    }
};

enum class Client { uiOnly, added, ordinary };
static void game_chat_test(IClassFactory* factory,Client mode,bool bench=false) {
    using namespace baizhi;
    using game_chat::Programs;
    const bool uiOnly=mode==Client::uiOnly;
    const bool ordinary=mode==Client::ordinary;
    Modes settings;
    settings.open({});
    settings.set(Modes::Known,Modes::NoLearning|(ordinary ? Modes::HideBar : 0));
    if (mode==Client::added) {
        CHECK(game_chat::builtIn(L"DeltaForceClient-Win64-Shipping.exe"));
        CHECK(game_chat::builtIn(L"WoW.exe") && game_chat::builtIn(L"WowClassic.exe"));
        CHECK(game_chat::builtIn(L"League of Legends.exe"));
        CHECK(!game_chat::builtIn(L"LeagueClient.exe") && !game_chat::builtIn(L"NotWow.exe"));
        auto anchor=game_chat::chatAnchor({-1920,-300,0,780});
        CHECK(anchor.left==-1536 && anchor.top==510);
        wchar_t path[1024]{};
        CHECK(GetModuleFileNameW(nullptr,path,ARRAYSIZE(path)));
        Programs programs;
        auto name=game_chat::basename(path);
        CHECK(!programs.append(path) && !programs.append(L"file.dll") && !programs.append(L"Wow.exe"));
        CHECK(programs.append(name) && !programs.append(name));
        CHECK(programs.append(L"其他游戏.exe") && !programs.append(L"其他游戏.EXE"));
        CHECK(programs.append(L"Client Win64.exe") && programs.append(L"client32.exe") && !programs.append(L"5.exe"));
        CHECK(programs.save() && game_chat::currentClient());
        Programs restored;
        restored.load();CHECK(restored.names==programs.names);
    }

    ComPtr<ITfThreadMgrEx> manager;
    HR(CoCreateInstance(CLSID_TF_ThreadMgr,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(manager.GetAddressOf())));
    const DWORD flags=uiOnly ? TF_TMAE_UIELEMENTENABLEDONLY : 0;
    TfClientId app{},client{};
    HR(manager->ActivateEx(&app,TF_TMAE_NOACTIVATETIP|flags));
    auto ids=query<ITfClientId>(manager.Get());
    HR(ids->GetClientId(service_id,&client));
    auto ui=query<ITfUIElementMgr>(manager.Get());
    auto events=query<ITfSource>(manager.Get());
    CHECK(ui && events);
    ChatUI display;
    display.ui=ui.Get();
    display.popup=mode==Client::added;
    DWORD cookie=TF_INVALID_COOKIE;
    HR(events->AdviseSink(__uuidof(ITfUIElementSink),&display,&cookie));
    TestHost host(manager.Get());
    ComPtr<ITfTextInputProcessorEx> tip;
    HR(factory->CreateInstance(nullptr,processor_ex,reinterpret_cast<void**>(tip.GetAddressOf())));
    CHECK(tip->ActivateEx(&host,client,flags|TF_TMF_SECUREMODE)==E_ACCESSDENIED && !host.sink);
    HR(tip->ActivateEx(&host,client,flags));
    ComPtr<ITfDocumentMgr> doc;
    ComPtr<ITfContext> ctx;
    TfEditCookie ec{};
    HR(manager->CreateDocumentMgr(doc.GetAddressOf()));
    HR(doc->CreateContext(app,0,nullptr,ctx.GetAddressOf(),&ec));
    HR(doc->Push(ctx.Get()));
    HR(manager->SetFocus(doc.Get()));
    auto focus=query<ITfThreadFocusSink>(tip.Get());
    HR(focus->OnSetThreadFocus());
    CHECK(!status_window() && host.sink);
    PrivateKeyboard keyboard;
    auto press=[&](UINT key,bool held=false) {
        BOOL eat=FALSE;
        auto keys=host.sink;
        HR(keys->OnTestKeyDown(ctx.Get(),key,1,&eat));
        if(!eat) return false;
        HR(keys->OnKeyDown(ctx.Get(),key,1,&eat));
        if(!eat) return false;
        if(held) {
            HR(keys->OnTestKeyDown(ctx.Get(),key,(1<<30)|1,&eat));CHECK(eat);
            HR(keys->OnKeyDown(ctx.Get(),key,(1<<30)|1,&eat));CHECK(eat);
        }
        HR(keys->OnTestKeyUp(ctx.Get(),key,1,&eat));CHECK(eat);
        HR(keys->OnKeyUp(ctx.Get(),key,1,&eat));
        return eat!=FALSE;
    };
    auto type=[&](std::string_view code) {for (auto ch:code) CHECK(press(ch));};
    auto document=[&] {return text(ctx.Get(),app);};
    CHECK(!press(VK_RETURN) && !press(VK_ESCAPE) && !press(VK_TAB));
    std::wstring expected;
    if (ordinary) {
        // A host can take over without the startup flag or a registered game name.
        type("H");
        CHECK(document()==L"h" && !visible_candidate() && display.word(0).size());
        type("AODI");CHECK(press(VK_RETURN,true));
        expected=L"好滴";
        CHECK(document()==expected && !press(VK_RETURN));
        display.popup=TRUE;
        type("HAODI");CHECK(visible_candidate() && document()==expected && press(VK_RETURN));
        expected+=L"haodi";CHECK(document()==expected);
    }
    if (uiOnly) {
        display.tryReentry=true;
        type("H");
        CHECK(display.starts==1 && display.updates==1 && display.flags==63 && !display.tryReentry);
        type("AODI");
        CHECK(!visible_candidate() && !status_window() && !visible_notice());
        CHECK(document()==L"haodi" && display.word(0)==L"好滴" && display.word(1)==L"好低");
        auto first=display.last;
        BSTR info{};
        HR(first->GetDescription(&info));
        CHECK(info && SysStringLen(info));SysFreeString(info);
        GUID guid{};
        HR(first->GetGUID(&guid));CHECK(guid!=GUID_NULL);
        ComPtr<ITfDocumentMgr> owner;
        HR(first->GetDocumentMgr(owner.GetAddressOf()));CHECK(owner.Get()==doc.Get());
        UINT count{};
        HR(first->GetCount(&count));CHECK(count>=5 && display.selected()==0);
        CHECK(first->GetCount(nullptr)==E_POINTER && first->GetString(count,&info)==E_INVALIDARG && !info);
        BOOL shown=TRUE;
        HR(first->IsShown(&shown));CHECK(!shown);
        CHECK(first->SetSelection(count)==E_INVALIDARG);
        HR(first->SetSelection(1));
        CHECK(display.selected()==1 && display.flags==4 && document()==L"haodi");
        HR(first->Finalize());expected=L"好低";
        CHECK(document()==expected && display.starts==display.ends && !visible_candidate());
        CHECK(first->Finalize()==TF_E_DISCONNECTED && first->GetCount(&count)==TF_E_DISCONNECTED && !count);
        {
            // The host retained the original COM element while another
            // editor or the settings panel changed this isolated profile.
            Personal memory;
            CHECK(memory.open({}));
            enum Change { pause, clear, remove };
            for(auto change:{pause,clear,remove}) {
                settings.set(Modes::Known,0);
                CHECK(memory.set(0,"nihao",L"蓝枫秘语",Personal::Pin));
                type("NIHAO");
                CHECK(display.word(0)==L"蓝枫秘语" && document()==expected+L"nihao");
                auto stale=display.last;
                const auto updates=display.updates;
                if(change==pause) settings.set(Modes::Known,Modes::NoLearning);
                else if(change==clear) memory.reset(true);
                else CHECK(memory.set(0,"nihao",L"蓝枫秘语",0));
                HR(stale->Finalize());
                CHECK(display.updates>updates && document()==expected+L"nihao");
                CHECK(display.word(0)==L"你好");
                if(change==remove) {
                    HR(display.last->Finalize());
                    expected+=L"你好";
                } else HR(display.last->Abort());
                CHECK(document()==expected && display.starts==display.ends);
            }
            settings.set(Modes::Known,Modes::NoLearning);
            std::puts("PASS stale TSF Finalize preserves spelling on pause, clear and rule deletion");
        }
        type("SHI");
        auto list=display.last;
        CHECK(list.Get()!=first.Get() && first->Abort()==TF_E_DISCONNECTED);
        HR(list->GetCount(&count));
        UINT pages{},page{};
        HR(list->GetPageIndex(nullptr,0,&pages));CHECK(pages==(count+4)/5 && pages>=3);
        UINT bounds[3]{0,0,99};
        CHECK(list->GetPageIndex(bounds,2,&pages)==S_FALSE && !bounds[0] && bounds[1]==5 && bounds[2]==99);
        UINT invalid[]{0,4,2},custom[]{0,3,7};
        CHECK(list->SetPageIndex(invalid,3)==E_INVALIDARG);
        CHECK(list->SetPageIndex(nullptr,3)==E_INVALIDARG);
        HR(list->SetPageIndex(custom,3));
        HR(list->GetPageIndex(bounds,3,&pages));CHECK(pages==3 && bounds[1]==3 && bounds[2]==7);
        CHECK(press(VK_NEXT) && display.selected()==3);
        HR(list->GetCurrentPage(&page));CHECK(page==1);
        CHECK(press(VK_PRIOR) && display.selected()==0 && press(VK_NEXT));
        auto word=display.word(4);
        CHECK(press('2'));expected+=word;CHECK(document()==expected);
        type("SHI");
        list=display.last;
        HR(list->GetCount(&count));
        HR(list->SetSelection(count-1));
        HR(list->GetCurrentPage(&page));CHECK(page==(count-1)/5);
        CHECK(display.selected()==count-1);
        HR(list->Abort());
        CHECK(document()==expected && display.starts==display.ends);
        type("VE");
        CHECK(display.word(5)==L"❤️");
        HR(display.last->GetPageIndex(bounds,3,&pages));CHECK(bounds[1]==25);
        HR(display.last->SetSelection(5));
        HR(display.last->Finalize());
        expected+=L"❤️";CHECK(document()==expected);
        type("SHOUDUAO");
        list=display.last;
        CHECK(document()==expected+L"shouduao" && display.word(0)==L"收到");
        HR(list->Show(TRUE));HR(list->IsShown(&shown));CHECK(shown && visible_candidate());
        HR(list->Show(FALSE));HR(list->IsShown(&shown));CHECK(!shown && !visible_candidate());
        HR(list->Abort());CHECK(document()==expected);
        type("NIHAOSHIJIE");
        CHECK(display.word(1)==L"你好");
        HR(display.last->SetSelection(1));HR(display.last->Finalize());
        expected+=L"你好";
        CHECK(document()==expected+L"shijie" && display.word(0)==L"世界");
        HR(display.last->Finalize());
        expected+=L"世界";CHECK(document()==expected);
        type("NI");
        auto prior=display.last;
        ComPtr<ITfDocumentMgr> other;
        HR(manager->CreateDocumentMgr(other.GetAddressOf()));
        HR(manager->SetFocus(other.Get()));
        CHECK(prior->Finalize()==TF_E_DISCONNECTED && !press('N') && document()==expected);
        HR(manager->SetFocus(doc.Get()));
        type("NI");
        auto compartments=query<ITfCompartmentMgr>(ctx.Get());
        ComPtr<ITfCompartment> disabled;
        HR(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_DISABLED,disabled.GetAddressOf()));
        VARIANT value{}; value.vt=VT_I4;value.lVal=1;
        HR(disabled->SetValue(app,&value));
        CHECK(display.last->Show(TRUE)==TF_E_DISCONNECTED && !press('W') && !visible_candidate());
        CHECK(display.last->Finalize()==TF_E_DISCONNECTED && document()==expected);
        value.lVal=0;
        HR(disabled->SetValue(app,&value));
        std::puts("PASS TSF game host renders candidates, custom pages, selection, abort, Emoji, visibility and stale UI");
        if(bench) {
            using Clock=std::chrono::steady_clock;
            std::array<double,600> samples{};
            size_t n=0;
            for(int round=0;round<100;++round) {
                constexpr UINT keys[]{'N','I','H','A','O',VK_ESCAPE};
                for(UINT key:keys) {
                    auto start=Clock::now();
                    CHECK(press(key));
                    if(key!=VK_ESCAPE) {
                        UINT size{};
                        HR(display.last->GetCount(&size));
                        for(UINT i=0;i<std::min<UINT>(size,5);++i) CHECK(!display.word(i).empty());
                    }
                    samples[n++]=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
                }
            }
            CHECK(document()==expected && display.starts==display.ends && !visible_candidate());
            std::sort(samples.begin(),samples.end());
            std::printf("Game TSF + 5 strings, NIHAO+Esc, %zu keys, p50=%.1f us p95=%.1f us\n",
                        n,samples[n/2],samples[n*95/100]);
        }
    }
    if (!ordinary) {
        display.popup=TRUE;
        type("HAODI");
        CHECK(visible_candidate() && !status_window() && document()==expected+L"haodi");
        CHECK(press(VK_RETURN,true));
        expected+=L"好滴";
        CHECK(!press(VK_RETURN) && document()==expected && !visible_candidate());
        type("NIHAO");
        CHECK(press(VK_ESCAPE,true) && !press(VK_ESCAPE) && document()==expected);
        type("NI");
        CHECK(!press(VK_TAB) && document()==expected);
        type("NIHAO");
        HR(focus->OnKillThreadFocus());
        CHECK(!press('W') && !visible_candidate() && document()==expected);
        HR(focus->OnSetThreadFocus());
        keyboard.set(true);
        CHECK(!press('A'));
        keyboard.set(false,true);
        CHECK(!press(VK_SPACE));
        keyboard.set();
        type("NIHAO");CHECK(press(VK_SPACE));
        expected+=L"你好";CHECK(document()==expected);
        if (!uiOnly) {
            settings.set(Modes::NoGameChat,Modes::NoGameChat);
            type("HAODI");CHECK(document()==expected && press(VK_RETURN));
            expected+=L"haodi";CHECK(document()==expected);
        }
    }
    HR(tip->Deactivate());
    CHECK(!host.sink && !visible_candidate() && display.starts==display.ends);
    HR(events->UnadviseSink(cookie));
    HR(doc->Pop(TF_POPF_ALL));
    HR(manager->Deactivate());
    if (mode==Client::added) {
        Programs clean;CHECK(clean.save() && !game_chat::currentClient());
    }
    settings.set(Modes::Known,0);
    if (ordinary) std::puts("PASS TSF app dynamically takes over candidates and returns to ordinary input");
    else std::printf("PASS %s game chat: no floating bar, Enter, repeat, Esc, shortcuts and focus\n",
                     uiOnly?"UI-less":"custom client");
}
