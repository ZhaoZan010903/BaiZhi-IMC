#include "edit.hpp"
#include "candidate_element.hpp"
#include "candidate_window.hpp"
#include "dictionary_launcher.hpp"
#include "format.hpp"
#include "language_bar.hpp"
#include "status_bar.hpp"
#include <baizhi/session.hpp>

#include <array>
#include <string_view>

// MinGW's msctf.h omits the layout sink on some releases.
#ifndef __ITfTextLayoutSink_INTERFACE_DEFINED__
enum TfLayoutCode { TF_LC_CREATE, TF_LC_CHANGE, TF_LC_DESTROY };
struct ITfTextLayoutSink : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE OnLayoutChange(ITfContext*, TfLayoutCode, ITfContextView*) = 0;
};
#endif

namespace baizhi::tsf {
namespace {
constexpr IID layout_sink{0x2af2d06a, 0xdd5b, 0x4927, {0xa0, 0xb4, 0x54, 0xf1, 0x9c, 0x91, 0xfa, 0xde}};

bool shift_key(WPARAM vk) { return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT; }
bool down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }
bool system_modifier() { return down(VK_MENU) || down(VK_LWIN) || down(VK_RWIN); }
bool shortcut() { return down(VK_CONTROL) || system_modifier(); }
bool modifier(WPARAM key) {
    return key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ||
           key == VK_MENU || key == VK_LMENU || key == VK_RMENU ||
           key == VK_LWIN || key == VK_RWIN;
}

// CandidateWindow sends the same commands from its context menu. Keep
// keyboard and menu operations on one path through Session::click.
enum Command { language_mode = -3, punctuation_mode = -4, width_mode = -5, emoji_mode = -6,
               spelling_mode = CandidateWindow::preeditCommand };
enum class Held : unsigned char { none, ordinary, command };

void unadvise(ITfSource* source, DWORD& cookie) {
    if (source && cookie != TF_INVALID_COOKIE)
        source->UnadviseSink(std::exchange(cookie, TF_INVALID_COOKIE));
}

struct Action {
    enum Kind { key, click, repeat, highlight, accept, cancel, confirm } kind = key;
    int code = 0;
    bool shift = false;
};

class Service final : public ITfTextInputProcessorEx, public ITfKeyEventSink,
    public ITfThreadMgrEventSink, public ITfThreadFocusSink, public ITfCompositionSink,
    public ITfTextEditSink, public ITfTextLayoutSink, private Object {
    ComPtr<ITfThreadMgr> manager_;
    ComPtr<ITfKeystrokeMgr> keys_;
    ComPtr<ITfSource> events_;
    ComPtr<ITfUIElementMgr> ui_;
    ComPtr<CandidateElement> candidates_;
    static constexpr DWORD noElement=DWORD(-1);
    DWORD elementId_=noElement;
    bool uiOnly_{},gameClient_{},checkedClient_{},suspended_{},notifying_{};
    TfClientId client_{};
    DWORD documents_ = TF_INVALID_COOKIE, focus_ = TF_INVALID_COOKIE;
    bool keys_advised_ = false;

    ComPtr<ITfContext> context_;
    ComPtr<ITfSource> changes_;
    ComPtr<ITfComposition> composition_;
    ComPtr<ITfRange> expected_;
    ComPtr<ITfRange> lastCommit_;
    struct Caret {HWND edit{};DWORD offset{};};
    struct Suspended {
        Caret caret;
        ComPtr<ITfContext> context;
        ComPtr<ITfRange> anchor;
        ULONGLONG saved{};
    };
    Caret lastCaret_{};
    std::array<Suspended,Session::fieldSlots> suspendedFields_{};
    DWORD edits_ = TF_INVALID_COOKIE, layout_ = TF_INVALID_COOKIE;
    bool editing_ = false, opened_ = false;
    ULONGLONG shift_pressed_{};
    std::array<Held, 256> swallowed_{};
    Session session_;
    CandidateWindow popup_;
    LanguageBar languageBar_;
    StatusBar statusBar_;
    bool threadFocus_ = false, keyFocus_ = true, modesReady_ = false;
    bool canShowStatus_ = false;
    int shownModes_ = -1;
    RECT anchor_{};
    bool anchorValid_ = false;
    std::wstring displayed_;

    // A window alone is not an editor identifier. Some browsers and chat
    // clients reuse one window for every conversation. Restrict resumption
    // to native edit controls with a stable TSF context AND caret range.
    // Read the selection offset only, never the application's text.
    static Caret nativeCaret(ITfContext* ctx) {
        HWND edit=GetFocus();
        wchar_t name[32]{};
        if(!edit || GetWindowThreadProcessId(edit,nullptr)!=GetCurrentThreadId() ||
           !GetClassNameW(edit,name,ARRAYSIZE(name)) ||
           (_wcsicmp(name,L"Edit") && _wcsnicmp(name,L"RichEdit",8)) ||
           (GetWindowLongPtrW(edit,GWL_STYLE)&ES_PASSWORD) ||
           SendMessageW(edit,EM_GETPASSWORDCHAR,0,0)) return {};
        ComPtr<ITfContextView> view;
        HWND host{};
        if(FAILED(ctx->GetActiveView(view.GetAddressOf())) || !view ||
           FAILED(view->GetWnd(&host)) || host!=edit) return {};
        DWORD start=DWORD(-1),end=DWORD(-1);
        SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&start),reinterpret_cast<LPARAM>(&end));
        if(start==DWORD(-1) || start!=end || !start) return {};
        return {edit,start};
    }
    void forget(unsigned i) {
        session_.forgetField(i);
        suspendedFields_[i]={};
    }
    void discardFields() {
        for(unsigned i=0;i<Session::fieldSlots;++i) forget(i);
        lastCaret_={};
    }
    void collectFields() {
        auto now=GetTickCount64();
        for(unsigned i=0;i<Session::fieldSlots;++i) {
            const auto& entry=suspendedFields_[i];
            if(entry.anchor && (now-entry.saved>90000 || !IsWindow(entry.caret.edit))) forget(i);
        }
    }
    void suspendEditor() {
        if(!opened_ || !lastCommit_ || !lastCaret_.edit || editing_ ||
           (context_ && !session_.view().continuation)) return;
        auto caret=std::exchange(lastCaret_,Caret{});
        ComPtr<ITfContext> ctx;
        if(FAILED(lastCommit_->GetContext(ctx.GetAddressOf())) || !ctx) return;
        collectFields();
        unsigned chosen=0;
        for(unsigned i=0;i<Session::fieldSlots;++i) {
            const auto& entry=suspendedFields_[i];
            if(entry.caret.edit==caret.edit) {chosen=i;break;}
            if(entry.saved<suspendedFields_[chosen].saved) chosen=i;
        }
        forget(chosen);
        if(session_.pauseField(chosen))
            suspendedFields_[chosen]={caret,std::move(ctx),std::move(lastCommit_),GetTickCount64()};
    }
    void resumeEditor(ITfContext* ctx,TfEditCookie cookie,ITfRange* sel) {
        collectFields();
        const auto edit=GetFocus();
        for(unsigned i=0;i<Session::fieldSlots;++i) {
            auto& entry=suspendedFields_[i];
            if(!entry.anchor || entry.caret.edit!=edit) continue;
            const auto caret=nativeCaret(ctx);
            if(caret.edit==edit && caret.offset==entry.caret.offset && entry.context.Get()==ctx &&
               same_selection(cookie,sel,entry.anchor.Get())) session_.resumeField(i);
            forget(i);
        }
    }

    void check_client() {
        if (!checkedClient_) {
            gameClient_=game_chat::currentClient();
            checkedClient_=true;
        }
    }
    bool host_draws() const {return candidates_ && !candidates_->showPopup();}
    bool chat() const {
        return session_.gameChatEnabled() && (uiOnly_ || gameClient_ || host_draws());
    }
    bool quiet() const {return uiOnly_ || host_draws() || chat();}
    const std::wstring& preedit() const {
        const auto& view=session_.view();
        // Games can consume the composition through their text store even
        // when an external popup cannot be composited over the viewport.
        if ((chat() || host_draws()) && !view.emoji && !view.continuation) return view.preedit;
        return view.inlinePreedit;
    }

    ComPtr<ITfContext> focused_context() const {
        ComPtr<ITfDocumentMgr> doc;
        ComPtr<ITfContext> top;
        if (manager_ && SUCCEEDED(manager_->GetFocus(doc.GetAddressOf())) && doc)
            doc->GetTop(top.GetAddressOf());
        return top;
    }

    void hide_status() {
        if (std::exchange(shownModes_, -1) >= 0) statusBar_.hide();
    }

    void sync_modes() {
        languageBar_.update(session_.chinese());
        if (quiet() || !canShowStatus_ || !threadFocus_ || !keyFocus_ || !session_.statusBarVisible())
            return hide_status();
        const int state = int(session_.chinese()) | (int(session_.chinesePunctuation()) << 1) |
                          (int(session_.fullWidth()) << 2) | (int(session_.emoji()) << 3) |
                          (int(session_.shiftEnabled()) << 4) | (int(session_.inlineMode()) << 5) |
                          (int(session_.view().preferredScheme)<<6);
        if (state == shownModes_) return;
        shownModes_ = state;
        statusBar_.show(session_.chinese(), session_.chinesePunctuation(), session_.fullWidth(),
                        session_.emoji(), &Service::status_click, this, session_.shiftEnabled(),session_.inlineMode(),
                        session_.view().preferredScheme);
    }

    // A TIP may be active in many background processes. Only the focused TSF
    // thread with an editable, non-sensitive context owns the visible bar.
    void refresh_focus() {
        if (!manager_ || !threadFocus_ || !keyFocus_ || editing_) return;
        auto ctx = focused_context();
        canShowStatus_ = false;
        if (!ctx) return hide_status();
        if (disabled(ctx.Get())) {
            discardFields();
            if(opened_) abandon();
            return hide_status();
        }
        editing_ = true;
        const HRESULT hr = request(ctx.Get(), client_, TF_ES_SYNC | TF_ES_READ,
            [&](TfEditCookie cookie) -> HRESULT {
                auto sel = selection(ctx.Get(), cookie);
                if (!sel || sensitive(ctx.Get(), cookie, sel.Get())) {
                    discardFields();
                    if(opened_) session_.reset();
                    return S_FALSE;
                }
                if (!modesReady_) { session_.prepareModes(); modesReady_ = true; }
                else session_.refreshModes();
                check_client();
                return S_OK;
            });
        editing_ = false;
        canShowStatus_ = hr == S_OK && focused_context().Get() == ctx.Get();
        sync_modes();
    }

    bool open() {
        if (!opened_) {
            auto path = module_path();
            const auto end = path.find_last_of(L"\\/");
            if (end == std::wstring::npos) return false;
            path.replace(end + 1, std::wstring::npos, L"baizhi.lex");
            opened_ = session_.open(path);
            modesReady_ = opened_;
            if (opened_) check_client();
        }
        return opened_;
    }

    // The very first key may be a full-width digit. Check scope metadata in
    // a read session before consulting user settings or touching the mapping.
    bool prepare(ITfContext* ctx) {
        if (!available(ctx)) return false;
        editing_ = true;
        const HRESULT hr = request(ctx, client_, TF_ES_SYNC | TF_ES_READ, [=, this](TfEditCookie cookie) {
            auto sel = selection(ctx, cookie);
            if (!sel || sensitive(ctx, cookie, sel.Get())) {discardFields();return S_FALSE;}
            return open() ? S_OK : E_FAIL;
        });
        editing_ = false;
        canShowStatus_ = hr == S_OK;
        sync_modes();
        return hr == S_OK;
    }

    void observe(ITfContext* ctx) {
        if (context_.Get() == ctx) return;
        context_ = ctx;
        changes_ = query<ITfSource>(ctx);
        if (!changes_) return;
        changes_->AdviseSink(__uuidof(ITfTextEditSink), static_cast<ITfTextEditSink*>(this), &edits_);
        changes_->AdviseSink(layout_sink, static_cast<ITfTextLayoutSink*>(this), &layout_);
    }

    void detach() {
        auto element=std::move(candidates_);
        const auto id=std::exchange(elementId_,noElement);
        if (element) element->disconnect();
        auto ui=ui_;
        anchorValid_ = false;
        popup_.hide();
        expected_.Reset();
        context_.Reset();
        unadvise(changes_.Get(), edits_);
        unadvise(changes_.Get(), layout_);
        changes_.Reset();
        if (ui && id!=noElement) ui->EndUIElement(id);
    }

    // Focus or selection may change under a read lock. A delayed cancellation
    // must never delete replacement text or move the user's new selection.
    void abandon() {
        lastCaret_={};
        lastCommit_.Reset();
        auto ctx = context_;
        auto old = std::move(composition_);
        auto spelling = std::move(displayed_);
        detach();
        displayed_.clear();
        session_.reset();
        sync_modes();
        if (old && ctx) {
            request(ctx.Get(), client_, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE,
                [old, spelling = std::move(spelling)](TfEditCookie cookie) {
                    ComPtr<ITfRange> range;
                    wchar_t text[format::maxComposition * 2 + 1];
                    ULONG n{};
                    if (!spelling.empty() && SUCCEEDED(old->GetRange(range.GetAddressOf())) && range &&
                        SUCCEEDED(range->GetText(cookie, 0, text, ARRAYSIZE(text), &n)) &&
                        std::wstring_view(text, n) == spelling)
                        range->SetText(cookie, 0, L"", 0);
                    return old->EndComposition(cookie);
                });
        }
    }

    void lose_focus() {
        suspendEditor();
        canShowStatus_ = false;
        hide_status();
        shift_pressed_ = 0;
        swallowed_.fill(Held::none);
        abandon();
    }

    static void candidate_click(void* param, int index) {
        auto* self = static_cast<Service*>(param);
        ComPtr<ITfTextInputProcessor> keep_alive(self);
        auto ctx = self->context_;
        if (!ctx || self->focused_context().Get() != ctx.Get()) {
            self->lose_focus();
            return;
        }
        self->command(ctx.Get(), index);
    }

    static void status_click(void* param, int index) {
        auto* self = static_cast<Service*>(param);
        ComPtr<ITfTextInputProcessor> keep_alive(self);
        if (!self->manager_ || self->editing_) return;
        auto ctx = self->focused_context();
        // Explorer can invoke the language button between two edit controls.
        // Never send text to an old context in response to a toolbar click.
        if (index == language_mode && !self->context_ && !self->session_.composing()) {
            self->session_.toggle();
            self->shift_pressed_ = 0;
            self->sync_modes();
            return;
        }
        if (!ctx || (self->context_ && ctx.Get() != self->context_.Get())) return;
        self->command(ctx.Get(), index);
    }

    void command(ITfContext* ctx, int index) {
        if (editing_ || !available(ctx)) return;
        if ((index==Session::editCommand || index<=Session::caretCommand) && quiet()) return;
        if (index == CandidateWindow::statusCommand) {
            if (!modesReady_ && !prepare(ctx)) return;
            session_.toggleStatusBar();
            sync_modes();
            if (context_) show_candidates();
            return;
        }
        if (index == CandidateWindow::dictionaryCommand || index == CandidateWindow::settingsCommand) {
            // Process creation can change focus synchronously. In that case leave the
            // newly focused document alone. No dictionary command edits host text.
            const bool settings = index == CandidateWindow::settingsCommand;
            const bool launched = module && (settings ? launchSettings(module) : launchDictionary(module));
            if (focused_context().Get() != ctx) return;
            if (launched) lose_focus();
            else if (!quiet()) popup_.notify(anchor_, settings ? L"无法打开输入设置" : L"无法打开个人词库");
            return;
        }
        dispatch(ctx, {Action::click, index});
    }

    // TSF can call Show, read the page map or even move focus inside a
    // notification. Hold local COM references and recheck ownership after it.
    static HRESULT element_request(void* owner,CandidateElement::Request request,UINT index) try {
        auto* self=static_cast<Service*>(owner);
        ComPtr<ITfTextInputProcessor> keep(self);
        auto ctx=self->context_;
        if (!ctx || !self->manager_) return TF_E_DISCONNECTED;
        if (!self->editing_ && !self->notifying_ && (self->suspended_ || !self->keyFocus_ ||
            self->focused_context().Get()!=ctx.Get() || !self->available(ctx.Get()))) {
            self->lose_focus();
            return TF_E_DISCONNECTED;
        }
        if (request==CandidateElement::visibility) {
            if (!self->editing_ && !self->notifying_) {
                if (!self->host_draws()) {
                    // The app may have moved its chat box while painting the list itself.
                    auto hr=baizhi::tsf::request(ctx.Get(),self->client_,TF_ES_SYNC|TF_ES_READ,
                        [=](TfEditCookie cookie)->HRESULT {
                            auto sel=selection(ctx.Get(),cookie);
                            if (ctx.Get()!=self->context_.Get() || !sel || sensitive(ctx.Get(),cookie,sel.Get()) ||
                                !same_selection(cookie,sel.Get(),self->expected_.Get())) return S_FALSE;
                            self->present(ctx.Get(),cookie,sel.Get(),true);
                            return S_OK;
                        });
                    if (hr!=S_OK) {self->abandon();return TF_E_DISCONNECTED;}
                } else self->show_candidates();
                self->sync_modes();
                if (self->host_draws()) self->notify_host(true);
            }
            return S_OK;
        }
        if (self->editing_ || self->notifying_) return TF_E_LOCKED;
        auto kind=request==CandidateElement::select ? Action::highlight :
                  request==CandidateElement::finalize ? Action::accept : Action::cancel;
        return self->dispatch(ctx.Get(),{kind,int(index)}) ? S_OK : E_FAIL;
    } catch (...) {return E_FAIL;}

    bool begin_element(ITfContext* ctx) {
        if (candidates_ || !ui_) return true;
        ComPtr<CandidateElement> element;
        element.Attach(new (std::nothrow) CandidateElement(session_,ctx,this,element_request));
        if (!element) return !uiOnly_;
        auto ui=ui_;
        candidates_=element;
        BOOL show=TRUE;
        DWORD id=noElement;
        const auto hr=ui->BeginUIElement(element.Get(),&show,&id);
        if (context_.Get()!=ctx || candidates_.Get()!=element.Get()) {
            if (SUCCEEDED(hr) && id!=noElement) ui->EndUIElement(id);
            return false;
        }
        if (FAILED(hr) || id==noElement) {
            element->disconnect();
            candidates_.Reset();
            return !uiOnly_;
        }
        elementId_=id;
        element->allowPopup(show);
        return true;
    }

    void notify_host(bool first) {
        auto element=candidates_;
        if (!element || notifying_ || !element->changed(first) || element->showPopup()) return;
        auto ui=ui_;
        notifying_=true;
        ui->UpdateUIElement(elementId_);
        notifying_=false;
        if (element.Get()==candidates_.Get() && element->showPopup()) show_candidates();
    }

    void show_candidates() {
        if (host_draws() || (uiOnly_ && !candidates_)) {
            if(session_.view().editCaret>=0) session_.click(Session::editCommand);
            popup_.hide();
            if (candidates_) candidates_->displayed(false);
            return;
        }
        const auto& view = session_.view();
        // Selections and hosts that reject inline composition still need a
        // visible spelling. Keep all display annotations in the candidate UI.
        using Spelling=CandidateWindow::Spelling;
        const auto location=composition_ && chat() && !view.items.empty() ? Spelling::inlineDraft :
            !composition_ && !view.inlinePreedit.empty() ? Spelling::popup : Spelling::preference;
        popup_.show(anchor_,view,candidate_click,this,location);
        if (candidates_) candidates_->displayed(popup_.visible());
    }

    void present(ITfContext* ctx, TfEditCookie cookie, ITfRange* sel, bool refresh) {
        // Only a popup needs a fresh screen position. Keep the first anchor
        // for the case where Show(TRUE) arrives inside an update callback.
        if (host_draws() && anchorValid_) return;
        const RECT caret = caret_rect(ctx,cookie,sel,anchorValid_ ? &anchor_ : nullptr,chat());
        if (refresh || !EqualRect(&anchor_, &caret)) {
            anchor_ = caret;
            anchorValid_ = true;
            show_candidates();
        }
    }

    static void place_caret(ITfContext* ctx, TfEditCookie cookie, ITfRange* range) {
        if (SUCCEEDED(range->Collapse(cookie, TF_ANCHOR_END))) {
            TF_SELECTION sel{range, {TF_AE_NONE, FALSE}};
            ctx->SetSelection(cookie, 1, &sel);
        }
    }

    // Update the same TSF composition throughout spelling. Candidate paging
    // changes no text. A committed prefix can be followed by a new composition.
    HRESULT write(ITfContext* ctx, TfEditCookie cookie, ITfRange* selection, const std::wstring& commit) {
        const auto& preedit = this->preedit();
        if (!commit.empty() || (composition_ && preedit.empty())) {
            ComPtr<ITfRange> range;
            if (composition_) {
                HRESULT hr = composition_->GetRange(range.GetAddressOf());
                if (FAILED(hr) || !range) return E_FAIL;
                hr = range->SetText(cookie, 0, commit.c_str(), static_cast<LONG>(commit.size()));
                if (FAILED(hr)) return hr;
                auto finished = std::move(composition_);
                if (finished) finished->EndComposition(cookie);
                displayed_.clear();
            } else {
                auto insert = query<ITfInsertAtSelection>(ctx);
                const LONG length = static_cast<LONG>(commit.size());
                HRESULT hr = insert ? insert->InsertTextAtSelection(cookie, 0, commit.c_str(),
                    length, range.GetAddressOf()) : E_NOINTERFACE;
                if (hr == E_NOINTERFACE || hr == E_NOTIMPL) {
                    // Some text stores expose editable ranges but no insertion
                    // helper. Replace a selection only on an explicit commit.
                    range = selection;
                    hr = range->SetText(cookie, 0, commit.c_str(), length);
                }
                if (FAILED(hr)) return hr;
            }
            if (range) place_caret(ctx, cookie, range.Get());
        }
        if (preedit.empty() || (composition_ && preedit == displayed_)) return S_OK;
        ComPtr<ITfRange> range;
        const bool starting = !composition_;
        if (starting) {
            // Keep selected content intact until a confirmed replacement. A
            // host may not implement CreateRangeBackup, and restoring plain
            // text would lose formatting. Show only the popup in this case.
            BOOL empty = FALSE;
            if (commit.empty() && (FAILED(selection->IsEmpty(cookie, &empty)) || !empty)) return S_OK;
            auto insert = query<ITfInsertAtSelection>(ctx);
            auto owner = query<ITfContextComposition>(ctx);
            if (!insert || !owner) return S_OK;
            HRESULT hr = insert->InsertTextAtSelection(cookie, TF_IAS_QUERYONLY, nullptr, 0, range.GetAddressOf());
            if (FAILED(hr) || !range) return S_OK;
            if (FAILED(range->IsEmpty(cookie, &empty)) || !empty) return S_OK;
            hr = owner->StartComposition(cookie, range.Get(), this, composition_.GetAddressOf());
            if (FAILED(hr) || !composition_) return S_OK;
        }
        range.Reset();
        HRESULT hr = composition_->GetRange(range.GetAddressOf());
        if (SUCCEEDED(hr) && range)
            hr = range->SetText(cookie, 0, preedit.c_str(), static_cast<LONG>(preedit.size()));
        if (FAILED(hr) || !range || !composition_) {
            // A host may accept an empty composition but reject its first
            // update. Keep the remaining spelling in the popup in that case.
            if (!starting) return E_FAIL;
            auto rejected = std::move(composition_);
            if (rejected) rejected->EndComposition(cookie);
            return S_OK;
        }
        displayed_ = preedit;
        place_caret(ctx, cookie, range.Get());
        return S_OK;
    }

    // Editing the candidate buffer requires no host writes. At the input limit
    // the decoder commits the previous buffer before accepting another letter.
    bool read_only(Action action) const {
        if (composition_ || session_.inlineMode() || chat() || host_draws()) return false;
        // An ordinary application can opt into UI-less presentation on the
        // first letter, before we know whether it needs inline composition.
        if (ui_ && !candidates_ && action.kind==Action::key && action.code>='A' && action.code<='Z')
            return false;
        if (action.kind==Action::highlight || action.kind==Action::cancel) return true;
        if (action.kind==Action::accept || action.kind==Action::confirm) return false;
        if (action.kind == Action::click)
            return action.code < 0 && action.code != spelling_mode && action.code != language_mode;
        if (action.code >= 'A' && action.code <= 'Z')
            return session_.emoji() || (session_.chinese() && !action.shift &&
                session_.view().preedit.size() < format::maxInput);
        switch (action.code) {
        case VK_HOME: case VK_END: case VK_DELETE:
        case VK_BACK: case VK_ESCAPE: case VK_LEFT: case VK_RIGHT:
        case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT: return true;
        case VK_OEM_7: return !action.shift && session_.composing();
        default: return false;
        }
    }

    HRESULT edit(ITfContext* ctx, TfEditCookie cookie, Action action, bool writable) {
        auto sel = selection(ctx, cookie);
        if (!sel || sensitive(ctx, cookie, sel.Get())) {discardFields();return S_FALSE;}
        if (expected_ && !same_selection(cookie, sel.Get(), expected_.Get())) return S_FALSE;
        if (!open()) return E_FAIL;
        if(!lastCommit_ && !context_ && action.kind==Action::key && !session_.composing())
            resumeEditor(ctx,cookie,sel.Get());
        // Only carry ranking across adjacent commits. A range comparison
        // checks the caret without reading text on either side of it.
        if (lastCommit_ && !same_selection(cookie,sel.Get(),lastCommit_.Get())) session_.reset();
        lastCaret_={};
        lastCommit_.Reset();

        std::wstring commit;
        switch (action.kind) {
        case Action::key: commit=session_.key(action.code,action.shift); break;
        case Action::click: commit=session_.click(action.code); break;
        case Action::highlight: case Action::accept:
            if (unsigned(action.code)>=session_.candidateCount()) return E_INVALIDARG;
            // A settings change may replace a valid host slot while it is
            // selected. Repaint the new list without abandoning the spelling
            // or accepting the replacement on behalf of the old click.
            if (!session_.highlight(unsigned(action.code))) break;
            if (action.kind==Action::accept) commit=session_.click(session_.view().selected);
            break;
        case Action::cancel: session_.reset();break;
        case Action::confirm: commit=session_.key(session_.candidateCount()?VK_SPACE:VK_RETURN,false);break;
        default: return E_UNEXPECTED;
        }
        const auto& view = session_.view();
        const bool active = view.emoji || !view.preedit.empty() || !view.items.empty();
        const bool first=!candidates_;
        if (active) {
            observe(ctx);
            if (context_.Get()!=ctx || !begin_element(ctx)) return S_FALSE;
        }
        const bool changed = !commit.empty() || (writable && preedit() != displayed_);
        if (changed) {
            if (!writable) return TF_E_NOLOCK;
            const HRESULT hr = write(ctx, cookie, sel.Get(), commit);
            if (FAILED(hr)) return hr;
        }
        // A continuation popup has no pending input. Keep the same checked
        // caret as for an ordinary commit, so Tab can park this editor too.
        if ((!active || view.continuation) && !commit.empty() && session_.chinese()) {
            lastCommit_=selection(ctx,cookie);
            if (!lastCommit_) session_.reset();
            else if(!quiet()) lastCaret_=nativeCaret(ctx);
        }
        if (!active || context_.Get() != ctx) {
            detach();
        } else {
            expected_ = changed ? selection(ctx, cookie) : std::move(sel);
            if (!expected_) {
                // An edit already accepted by the host must not be replayed.
                abandon();
                return S_OK;
            }
            present(ctx, cookie, expected_.Get(), true);
            notify_host(first);
        }

        if (action.kind == Action::click) {
            std::wstring_view message;
            switch (action.code) {
            case Session::schemeCommand: case Session::schemeCommand-1:
            case Session::schemeCommand-2: case Session::schemeCommand-3:
                message=view.preferredScheme==view.scheme ? L"已切换输入方案" : L"下次输入时切换方案";
                break;
            case language_mode: message = session_.chinese() ? L"中文输入" : L"英文输入"; break;
            case punctuation_mode: message = session_.chinesePunctuation() ? L"中文标点" : L"英文标点"; break;
            case width_mode: message = session_.fullWidth() ? L"全角" : L"半角"; break;
            case spelling_mode:
                if (view.inlineMode && !view.inlinePreedit.empty() && !composition_)
                    message = L"此处暂用候选栏显示拼音";
                else
                    message = view.inlineMode ? L"拼音显示在编辑框" : L"拼音显示在候选栏";
                break;
            case emoji_mode:
                // Opening already displays the picker at the caret.
                if (!session_.emoji()) message = L"已关闭表情";
                break;
            }
            if (!message.empty() && !quiet()) {
                const auto cursor = expected_ ? expected_ : selection(ctx, cookie);
                popup_.notify(caret_rect(ctx, cookie, cursor.Get()), message);
            }
        }
        return S_OK;
    }

    bool available(ITfContext* ctx) {
        if (!disabled(ctx)) return true;
        discardFields();
        canShowStatus_ = false;
        hide_status();
        if (context_) abandon();
        else {lastCommit_.Reset();session_.reset();}
        return false;
    }

    bool dispatch(ITfContext* ctx, Action action) {
        if (!manager_ || editing_ || !available(ctx)) return false;
        if (context_ && context_.Get() != ctx) abandon();
        // Never queue key input. If a host denies the lock, pass the original
        // key through, rather than inserting it asynchronously in another field.
        editing_ = true;
        const bool writable = !read_only(action);
        const HRESULT hr = request(ctx, client_, TF_ES_SYNC | (writable ? TF_ES_READWRITE : TF_ES_READ),
            [=, this](TfEditCookie cookie) { return edit(ctx, cookie, action, writable); });
        editing_ = false;
        canShowStatus_ = hr == S_OK;
        if (hr != S_OK) abandon();
        else sync_modes();
        return hr == S_OK;
    }

    bool route(ITfContext* ctx, WPARAM key, LPARAM flags, Action& action) {
        if (!manager_ || !ctx || editing_ || notifying_ || !keyFocus_ || suspended_ ||
            key>=swallowed_.size()) return false;
        if (context_ && context_.Get() != ctx) lose_focus();
        if ((uiOnly_ || gameClient_ || host_draws()) && focused_context().Get()!=ctx) {
            if (context_) lose_focus();
            return false;
        }
        const bool repeated = (flags & (1L << 30)) != 0;
        if (shift_key(key)) {
            if (!repeated) shift_pressed_ = shortcut() ? 0 : GetTickCount64();
            return false;
        }
        shift_pressed_ = 0;
        if (modifier(key)) return false;

        const bool ctrl = down(VK_CONTROL);
        const bool shift = down(VK_SHIFT);
        const bool system = system_modifier();
        int command = 0;
        if (!system) {
            if (!ctrl && !shift && key==VK_F2 && !quiet() && session_.view().editable())
                command=Session::editCommand;
            if (ctrl && !shift && key == VK_OEM_PERIOD) command = punctuation_mode;
            if (!ctrl && shift && key == VK_SPACE && !chat()) command = width_mode;
            if (ctrl && shift && key == 'E') command = emoji_mode;
            if (ctrl && shift && key=='N' && session_.composing() && !session_.view().scheme && !session_.emoji())
                command=Session::nameCommand;
            if (ctrl && shift && key == 'P' && session_.composing() && !session_.emoji())
                command = spelling_mode;
        }
        // A held shortcut must neither flip repeatedly nor start typing letters
        // if the user releases its modifiers before the main key.
        if (repeated && swallowed_[key] == Held::command) {
            action = {Action::repeat};
            return true;
        }
        if (command) {
            action = {Action::click, command};
            return true;
        }
        const bool ordinary = !system && !ctrl && key != VK_TAB && !(shift && key==VK_SPACE && chat());
        const bool first = ordinary && !opened_;
        if (first && !prepare(ctx)) return false;
        if (ordinary && opened_ && !session_.composing() && !session_.emoji()) {
            session_.refreshModes();
            sync_modes();
        }
        if (ordinary && !shift && (session_.composing() || session_.emoji())) {
            if (chat() && key==VK_RETURN) {
                // Confirm exactly once. A subsequent physical Enter belongs
                // to the chat box, but an auto-repeat must not send the line.
                action={Action::confirm};
                return true;
            }
            UINT index{};
            bool confirm{};
            if (candidates_ && session_.view().editCaret<0 && candidates_->mapKey(UINT(key),index,confirm)) {
                action={confirm ? Action::accept : Action::highlight,int(index)};
                return true;
            }
        }
        if (ordinary &&
            (session_.emoji() || !(GetKeyState(VK_CAPITAL) & 1)) &&
            session_.wants(static_cast<unsigned>(key), shift)) {
            action = {Action::key, static_cast<int>(key), shift};
            return true;
        }

        // No candidate window may outlive Tab, a shortcut, or an application
        // edit that moves the caret. Never replace a selection on this path.
        if(key==VK_TAB && !ctrl && !system) suspendEditor();
        if (context_) abandon();
        else {
            // A multi-character replacement can take several Backspaces.
            // Session bounds the time, erased length, scheme and spelling.
            const bool possibleCorrection=ordinary && key==VK_BACK;
            lastCaret_={};
            lastCommit_.Reset();
            if(!possibleCorrection) session_.reset();
        }
        // Only a digit needs to survive the reset. Check its field again:
        // another edit control in this thread can have a different input scope.
        const bool digit = (key >= '0' && key <= '9') || (key >= VK_NUMPAD0 && key <= VK_NUMPAD9);
        if (ordinary && (first || !digit || prepare(ctx)))
            session_.passed(static_cast<unsigned>(key));
        return false;
    }

    bool shift_tap(WPARAM key) const {
        return shift_key(key) && shift_pressed_ && session_.shiftEnabled() && !shortcut() &&
            GetTickCount64() - shift_pressed_ < 600;
    }

public:
    ~Service() {if (candidates_) candidates_->disconnect();}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(ITfTextInputProcessor) || iid == processor_ex)
            *out = static_cast<ITfTextInputProcessorEx*>(this);
        else if (iid == __uuidof(ITfKeyEventSink)) *out = static_cast<ITfKeyEventSink*>(this);
        else if (iid == __uuidof(ITfThreadMgrEventSink)) *out = static_cast<ITfThreadMgrEventSink*>(this);
        else if (iid == __uuidof(ITfThreadFocusSink)) *out = static_cast<ITfThreadFocusSink*>(this);
        else if (iid == __uuidof(ITfCompositionSink)) *out = static_cast<ITfCompositionSink*>(this);
        else if (iid == __uuidof(ITfTextEditSink)) *out = static_cast<ITfTextEditSink*>(this);
        else if (iid == layout_sink) *out = static_cast<ITfTextLayoutSink*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }

    HRESULT STDMETHODCALLTYPE Activate(ITfThreadMgr* manager, TfClientId client) override {
        DWORD flags{};
        auto ex = query<ITfThreadMgrEx>(manager);
        if (ex) ex->GetActiveFlags(&flags);
        return ActivateEx(manager, client, flags);
    }

    HRESULT STDMETHODCALLTYPE ActivateEx(ITfThreadMgr* manager, TfClientId client, DWORD flags) override {
        if (!manager) return E_INVALIDARG;
        if (manager_) return E_UNEXPECTED;
        if (flags & TF_TMF_SECUREMODE) return E_ACCESSDENIED;
        uiOnly_=(flags&TF_TMF_UIELEMENTENABLEDONLY)!=0;
        ui_=query<ITfUIElementMgr>(manager);
        if (uiOnly_ && !ui_) return E_NOINTERFACE;
        suspended_=gameClient_=checkedClient_=false;
        manager_ = manager;
        client_ = client;
        events_ = query<ITfSource>(manager);
        keys_ = query<ITfKeystrokeMgr>(manager);
        HRESULT hr = E_NOINTERFACE;
        if (events_ && keys_) {
            hr = events_->AdviseSink(__uuidof(ITfThreadMgrEventSink),
                static_cast<ITfThreadMgrEventSink*>(this), &documents_);
            if (SUCCEEDED(hr)) {
                events_->AdviseSink(__uuidof(ITfThreadFocusSink), static_cast<ITfThreadFocusSink*>(this), &focus_);
                hr = keys_->AdviseKeyEventSink(client, this, TRUE);
                keys_advised_ = SUCCEEDED(hr);
            }
        }
        if (FAILED(hr)) Deactivate();
        else {
            keyFocus_ = true;
            BOOL focus{};
            threadFocus_ = SUCCEEDED(manager_->IsThreadFocus(&focus)) && focus;
            languageBar_.update(session_.chinese());
            if (!uiOnly_) languageBar_.attach(manager, status_click, this);
            refresh_focus();
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE Deactivate() override {
        threadFocus_ = keyFocus_ = false;
        languageBar_.detach();
        lose_focus();
        discardFields();
        if (keys_advised_) keys_->UnadviseKeyEventSink(client_);
        keys_advised_ = false;
        unadvise(events_.Get(), focus_);
        unadvise(events_.Get(), documents_);
        keys_.Reset();
        events_.Reset();
        ui_.Reset();
        manager_.Reset();
        client_ = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSetFocus(BOOL foreground) override {
        keyFocus_ = foreground != FALSE;
        if (!foreground) lose_focus();
        else refresh_focus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnTestKeyDown(ITfContext* ctx, WPARAM key, LPARAM flags, BOOL* eat) override {
        if (!eat) return E_POINTER;
        Action action;
        *eat = route(ctx, key, flags, action) && available(ctx);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnKeyDown(ITfContext* ctx, WPARAM key, LPARAM flags, BOOL* eat) override {
        if (!eat) return E_POINTER;
        Action action;
        const bool handled=route(ctx, key, flags, action);
        const bool oneShot=action.kind!=Action::key || (key==VK_ESCAPE && chat());
        *eat = handled &&
               (action.kind == Action::repeat ? available(ctx) : dispatch(ctx, action));
        if (*eat) swallowed_[key] = oneShot ? Held::command : Held::ordinary;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnTestKeyUp(ITfContext* ctx, WPARAM key, LPARAM, BOOL* eat) override {
        if (!eat) return E_POINTER;
        *eat = (shift_tap(key) && available(ctx)) ||
               (key < swallowed_.size() && swallowed_[key] != Held::none);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnKeyUp(ITfContext* ctx, WPARAM key, LPARAM, BOOL* eat) override {
        if (!eat) return E_POINTER;
        *eat = key < swallowed_.size() && std::exchange(swallowed_[key], Held::none) != Held::none;
        if (shift_tap(key)) *eat = dispatch(ctx, {Action::click, language_mode});
        if (shift_key(key)) shift_pressed_ = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPreservedKey(ITfContext*, REFGUID, BOOL* eat) override {
        if (!eat) return E_POINTER;
        *eat = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnCompositionTerminated(TfEditCookie, ITfComposition* old) override {
        if (composition_.Get() == old) {
            composition_.Reset();
            abandon();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSetThreadFocus() override {
        suspended_=false;
        threadFocus_ = true;
        refresh_focus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnKillThreadFocus() override {
        suspended_=true;
        threadFocus_ = false;
        lose_focus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnUninitDocumentMgr(ITfDocumentMgr* doc) override {
        for(unsigned i=0;i<Session::fieldSlots;++i) {
            const auto& entry=suspendedFields_[i];
            ComPtr<ITfDocumentMgr> owner;
            if(entry.context && (FAILED(entry.context->GetDocumentMgr(owner.GetAddressOf())) ||
                                 !owner || owner.Get()==doc)) forget(i);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr* before) override {
        if (now != before) lose_focus();
        if (now) refresh_focus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPushContext(ITfContext* ctx) override {
        if (ctx && context_ && context_.Get() != ctx) {
            ComPtr<ITfDocumentMgr> active, changed;
            if (SUCCEEDED(context_->GetDocumentMgr(active.GetAddressOf())) &&
                SUCCEEDED(ctx->GetDocumentMgr(changed.GetAddressOf())) && active.Get() == changed.Get())
                lose_focus();
        }
        refresh_focus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPopContext(ITfContext* ctx) override {
        if (ctx && ctx == context_.Get()) lose_focus();
        for(unsigned i=0;i<Session::fieldSlots;++i)
            if(ctx && suspendedFields_[i].context.Get()==ctx) forget(i);
        refresh_focus();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnEndEdit(ITfContext* ctx, TfEditCookie cookie, ITfEditRecord* record) override {
        BOOL moved = FALSE;
        if (!editing_ && ctx == context_.Get() && record && SUCCEEDED(record->GetSelectionStatus(&moved)) &&
            moved && !same_selection(cookie, selection(ctx, cookie).Get(), expected_.Get())) abandon();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnLayoutChange(ITfContext* ctx, TfLayoutCode code, ITfContextView*) override {
        if (editing_ || host_draws() || !ctx || ctx != context_.Get()) return S_OK;
        // Hosts can replace a layout midway through a composition. The TSF
        // context and its selection still own the popup until detach().
        if (code == TF_LC_DESTROY) return S_OK;
        request(ctx, client_, TF_ES_SYNC | TF_ES_READ, [=, this](TfEditCookie cookie) {
            if (ctx == context_.Get()) present(ctx, cookie, expected_.Get(), code == TF_LC_CREATE);
            return S_OK;
        });
        return S_OK;
    }
};
} // namespace

HRESULT make_service(REFIID iid, void** out) noexcept try {
    auto* service = new Service;
    const HRESULT hr = service->QueryInterface(iid, out);
    service->Release();
    return hr;
} catch (...) {
    return E_OUTOFMEMORY;
}
} // namespace baizhi::tsf
