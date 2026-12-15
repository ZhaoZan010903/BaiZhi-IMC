// Runs against the unregistered DLL and a private, in-process TSF document.
// No external window is focused and no synthesized input enters the OS queue.
#include "../edit.hpp"
#include "../language_bar.hpp"
#include "modes.hpp"
#include <cstdio>
#include <algorithm>
#include <array>
#include <chrono>
#include <psapi.h>
#include <string_view>
#include <stdexcept>
#include <cstdlib>
#include <filesystem>
#include <thread>

using namespace baizhi::tsf;
namespace fs = std::filesystem;
std::atomic<long> baizhi::tsf::locks{};

static void check(bool ok, int line, const char* operation, HRESULT hr = E_FAIL) {
    if (ok) return;
    std::fprintf(stderr, "Line %d: %s (0x%08lX)\n", line, operation, static_cast<unsigned long>(hr));
#ifdef BAIZHI_TSF_EMBEDDED
    // Let the isolated worker unwind its COM apartment and temporary profile.
    throw std::runtime_error(operation);
#else
    std::exit(1);
#endif
}
#define CHECK(expr) check((expr), __LINE__, #expr)
#define HR(expr) do { const HRESULT r = (expr); check(SUCCEEDED(r), __LINE__, #expr, r); } while (0)

static std::wstring read_range(ITfContext* context, TfEditCookie cookie) {
    ComPtr<ITfRange> begin, end;
    HR(context->GetStart(cookie, begin.GetAddressOf()));
    HR(context->GetEnd(cookie, end.GetAddressOf()));
    HR(begin->ShiftEndToRange(cookie, end.Get(), TF_ANCHOR_END));
    wchar_t buffer[100]{};
    ULONG n{};
    HR(begin->GetText(cookie, 0, buffer, ARRAYSIZE(buffer), &n));
    return {buffer, n};
}

static std::wstring text(ITfContext* context, TfClientId app) {
    std::wstring result;
    HR(request(context, app, TF_ES_SYNC | TF_ES_READ, [&](TfEditCookie cookie) {
        result = read_range(context, cookie);
        return S_OK;
    }));
    return result;
}

// The Windows keystroke manager only assigns foreground input to an installed
// TIP. Supply that one connection privately, forwarding TSF events and focus
// to the system manager. The document, locks, ranges and compositions are real.
class TestHost final : public ITfThreadMgr, public ITfKeystrokeMgr {
    ITfThreadMgr* manager_;
    ULONG refs_ = 1;
public:
    ComPtr<ITfKeyEventSink> sink;
    explicit TestHost(ITfThreadMgr* manager) : manager_(manager) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(ITfKeystrokeMgr)) *out = static_cast<ITfKeystrokeMgr*>(this);
        else if (iid == IID_IUnknown || iid == __uuidof(ITfThreadMgr)) *out = static_cast<ITfThreadMgr*>(this);
        else return manager_->QueryInterface(iid, out);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs_; }
    HRESULT STDMETHODCALLTYPE GetFocus(ITfDocumentMgr** doc) override { return manager_->GetFocus(doc); }
    HRESULT STDMETHODCALLTYPE AdviseKeyEventSink(TfClientId, ITfKeyEventSink* s, BOOL foreground) override {
        CHECK(s && foreground && !sink);
        sink = s;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnadviseKeyEventSink(TfClientId) override {
        CHECK(sink != nullptr);
        sink.Reset();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Activate(TfClientId*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Deactivate() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateDocumentMgr(ITfDocumentMgr**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumDocumentMgrs(IEnumTfDocumentMgrs**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetFocus(ITfDocumentMgr*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE AssociateFocus(HWND, ITfDocumentMgr*, ITfDocumentMgr**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE IsThreadFocus(BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetFunctionProvider(REFCLSID, ITfFunctionProvider**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFunctionProviders(IEnumTfFunctionProviders**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetGlobalCompartment(ITfCompartmentMgr**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetForeground(CLSID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE TestKeyDown(WPARAM, LPARAM, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE TestKeyUp(WPARAM, LPARAM, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE KeyDown(WPARAM, LPARAM, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE KeyUp(WPARAM, LPARAM, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPreservedKey(ITfContext*, const TF_PRESERVEDKEY*, GUID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE IsPreservedKey(REFGUID, const TF_PRESERVEDKEY*, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE PreserveKey(TfClientId, REFGUID, const TF_PRESERVEDKEY*, const WCHAR*, ULONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnpreserveKey(REFGUID, const TF_PRESERVEDKEY*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPreservedKeyDescription(REFGUID, const WCHAR*, ULONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPreservedKeyDescription(REFGUID, BSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SimulatePreservedKey(ITfContext*, REFGUID, BOOL*) override { return E_NOTIMPL; }
};

struct WindowMatch {
    std::wstring_view prefix;
    HWND visible{};
    static BOOL CALLBACK find(HWND wnd, LPARAM param) {
        auto& self = *reinterpret_cast<WindowMatch*>(param);
        wchar_t name[80]{};
        if (IsWindowVisible(wnd) && GetClassNameW(wnd, name, ARRAYSIZE(name)) &&
            std::wstring_view(name).starts_with(self.prefix)) {
            self.visible = wnd;
            return FALSE;
        }
        return TRUE;
    }
};
static HWND visible_window(std::wstring_view prefix) {
    WindowMatch match{prefix};
    EnumThreadWindows(GetCurrentThreadId(), WindowMatch::find, reinterpret_cast<LPARAM>(&match));
    return match.visible;
}
static bool visible_candidate() { return visible_window(L"BaiZhi-IMC.Candidate."); }
static bool visible_notice() { return visible_window(L"BaiZhi-IMC.Notice."); }
static HWND status_window() { return visible_window(L"BaiZhi-IMC.Status."); }

static ComPtr<ITfLangBarItemButton> input_mode(ITfThreadMgr* manager) {
    constexpr GUID mode{0x2c77a81e,0x41cc,0x4178,{0xa3,0xa7,0x5f,0x8a,0x98,0x75,0x68,0xe6}};
    auto bars = query<ITfLangBarItemMgr>(manager);
    CHECK(bars != nullptr);
    ComPtr<ITfLangBarItem> item;
    HR(bars->GetItem(mode,item.GetAddressOf()));
    auto button = query<ITfLangBarItemButton>(item.Get());
    CHECK(button != nullptr);
    TF_LANGBARITEMINFO info{};
    HR(button->GetInfo(&info));
    CHECK(info.clsidService == service_id && info.guidItem == mode);
    CHECK(!wcscmp(info.szDescription, display_name));
    return button;
}

static void check_indicator(ITfThreadMgr* manager, bool chinese) {
    auto button = input_mode(manager);
    BSTR label{};
    HR(button->GetText(&label));
    CHECK(label && std::wstring_view(label) == (chinese ? L"中" : L"A"));
    SysFreeString(label);
    HICON icon{};
    HR(button->GetIcon(&icon));
    CHECK(icon && DestroyIcon(icon));
}

// SetKeyboardState changes only the calling thread's input-state table.
// This test never sends operating-system keyboard events or changes focus.
struct PrivateKeyboard {
    BYTE saved[256]{};
    PrivateKeyboard() { CHECK(GetKeyboardState(saved)); set(); }
    ~PrivateKeyboard() { SetKeyboardState(saved); }
    void set(bool ctrl = false, bool shift = false, bool alt = false) {
        BYTE state[256]{};
        if (ctrl) state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
        if (shift) state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
        if (alt) state[VK_MENU] = state[VK_LMENU] = 0x80;
        CHECK(SetKeyboardState(state));
    }
};
static void memory(const char* step) {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    CHECK(K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                   sizeof(counters)));
    std::printf("%s private=%zu KiB working-set=%zu KiB\n",
                step, size_t(counters.PrivateUsage/1024), size_t(counters.WorkingSetSize/1024));
}

static void exercise(IClassFactory* factory, bool bench) {
    ComPtr<ITfTextInputProcessor> tip;
    HR(factory->CreateInstance(nullptr, IID_PPV_ARGS(tip.GetAddressOf())));
    ComPtr<ITfThreadMgrEx> manager;
    HR(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(manager.GetAddressOf())));
    TfClientId app{}, client{};
    HR(manager->ActivateEx(&app, TF_TMAE_NOACTIVATETIP));
    auto ids = query<ITfClientId>(manager.Get());
    CHECK(ids != nullptr);
    HR(ids->GetClientId(service_id, &client));
    TestHost host(manager.Get());
    HR(tip->Activate(&host, client));
    auto& keys = host.sink;
    CHECK(keys != nullptr);
    check_indicator(manager.Get(),true);

    ComPtr<ITfDocumentMgr> doc;
    HR(manager->CreateDocumentMgr(doc.GetAddressOf()));
    ComPtr<ITfContext> context;
    TfEditCookie cookie{};
    HR(doc->CreateContext(app, 0, nullptr, context.GetAddressOf(), &cookie));
    HR(doc->Push(context.Get()));
    HR(manager->SetFocus(doc.Get()));
    PrivateKeyboard keyboard;
    auto press = [&](WPARAM vk, bool repeat = false) {
        BOOL eat = FALSE;
        HR(keys->OnTestKeyDown(context.Get(), vk, 1, &eat));
        if (!eat) return false;
        HR(keys->OnKeyDown(context.Get(), vk, 1, &eat));
        if (!eat) return false;
        if (repeat) {
            const LPARAM held = (1L << 30) | 1;
            HR(keys->OnTestKeyDown(context.Get(), vk, held, &eat));
            CHECK(eat);
            HR(keys->OnKeyDown(context.Get(), vk, held, &eat));
            CHECK(eat);
        }
        HR(keys->OnTestKeyUp(context.Get(), vk, 1, &eat));
        CHECK(eat);
        HR(keys->OnKeyUp(context.Get(), vk, 1, &eat));
        return eat != FALSE;
    };
    auto shift = [&] {
        BOOL eat = FALSE;
        HR(keys->OnTestKeyDown(context.Get(), VK_SHIFT, 1, &eat));
        CHECK(!eat);
        HR(keys->OnTestKeyUp(context.Get(), VK_SHIFT, 1, &eat));
        CHECK(eat);
        HR(keys->OnKeyUp(context.Get(), VK_SHIFT, 1, &eat));
        CHECK(eat);
    };

    auto chord = [&](WPARAM key, bool ctrl, bool shifted, bool repeat = false) {
        BOOL eat = FALSE;
        keyboard.set(ctrl, shifted);
        if (ctrl) {
            HR(keys->OnTestKeyDown(context.Get(), VK_CONTROL, 1, &eat));
            CHECK(!eat);
        }
        if (shifted) {
            HR(keys->OnTestKeyDown(context.Get(), VK_SHIFT, 1, &eat));
            CHECK(!eat);
        }
        const bool handled = press(key, repeat);
        keyboard.set();
        if (shifted) {
            HR(keys->OnTestKeyUp(context.Get(), VK_SHIFT, 1, &eat));
            CHECK(!eat); // releasing a chord must never count as a Shift tap
        }
        return handled;
    };
    auto punctuation = [&](bool repeat = false) { return chord(VK_OEM_PERIOD, true, false, repeat); };
    auto width = [&](bool repeat = false) { return chord(VK_SPACE, false, true, repeat); };
    auto emoji = [&](bool repeat = false) { return chord('E', true, true, repeat); };
    auto spelling = [&](bool repeat = false) { return chord('P', true, true, repeat); };
    auto type = [&](std::string_view letters) {
        for (char ch : letters) CHECK(press(ch));
    };
    auto document = [&] { return text(context.Get(), app); };

    auto compartments = query<ITfCompartmentMgr>(context.Get());
    CHECK(compartments != nullptr);
    ComPtr<ITfCompartment> disabled;
    HR(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_DISABLED, disabled.GetAddressOf()));
    VARIANT value{};
    value.vt = VT_I4;
    value.lVal = 1;
    HR(disabled->SetValue(app, &value));
    HR(query<ITfThreadFocusSink>(tip.Get())->OnSetThreadFocus());
    CHECK(!status_window());
    CHECK(!press('N'));
    CHECK(!punctuation() && !width() && !emoji());
    CHECK(!visible_candidate() && !visible_notice());
    value.lVal = 0;
    HR(disabled->SetValue(app, &value));

    using Clock = std::chrono::steady_clock;
    auto timed = [&](WPARAM key) {
        const auto start = Clock::now();
        CHECK(press(key));
        return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    };
    const double first = timed('N');
    if (bench) {
        CHECK(visible_candidate());
        memory("First candidate");
        std::printf("First key %.1f us\n", first);
    }
    CHECK(document().empty() && visible_candidate());
    CHECK(press('I'));
    CHECK(press(VK_BACK));
    CHECK(document().empty() && visible_candidate());
    CHECK(press(VK_ESCAPE));
    CHECK(document().empty() && !visible_candidate());
    CHECK(!spelling()); // application command palette remains available
    CHECK(!press(VK_F2));
    type("NIHXO");
    CHECK(press(VK_F2,true) && press(VK_LEFT) && press(VK_LEFT) && press(VK_DELETE));
    CHECK(press('A') && press(VK_HOME) && press(VK_END) && press(VK_F2));
    CHECK(document().empty() && visible_candidate() && press(VK_ESCAPE));
    CHECK(!visible_candidate() && document().empty());
    std::puts("PASS local spelling caret, held F2, middle edit and cancellation");
    type("NIHAO");
    CHECK(document().empty());
    CHECK(!press(VK_TAB));
    CHECK(document().empty() && !visible_candidate());
    type("NIHO");
    CHECK(press(VK_F2) && press(VK_LEFT) && press('A'));
    CHECK(press(VK_SPACE));
    CHECK(text(context.Get(), app) == L"你好");
    CHECK(!visible_candidate());
    BOOL tab = TRUE;
    HR(keys->OnTestKeyDown(context.Get(), VK_TAB, 1, &tab));
    CHECK(!tab);
    CHECK(text(context.Get(), app) == L"你好");
    for (char ch : std::string("SHIJIE")) CHECK(press(ch));
    CHECK(press(VK_SPACE));
    CHECK(!visible_candidate());
    CHECK(text(context.Get(), app) == L"你好世界");
    CHECK(press(VK_OEM_PERIOD));
    CHECK(text(context.Get(), app) == L"你好世界。");
    CHECK(press('A'));
    shift();
    check_indicator(manager.Get(),false);
    CHECK(text(context.Get(), app) == L"你好世界。a");
    CHECK(!press('B'));
    shift();
    check_indicator(manager.Get(),true);
    CHECK(press('B'));
    CHECK(press(VK_RETURN));
    CHECK(text(context.Get(), app) == L"你好世界。ab");

    if (bench) {
        std::array<double, 6 * 20> samples{};
        size_t n = 0;
        for (int round = 0; round < 20; ++round) {
            for (char c : std::string_view("NIHAO")) samples[n++] = timed(c);
            samples[n++] = timed(VK_ESCAPE);
        }
        CHECK(text(context.Get(), app) == L"你好世界。ab");
        std::sort(samples.begin(), samples.end());
        std::printf("Private TSF document, NIHAO+Esc, %zu keys, p50=%.1f us p95=%.1f us\n",
            n, samples[n/2], samples[n*95/100]);
        memory("After 20 rounds");
    }

    // A private background document is never the desktop foreground thread.
    // Deliver the corresponding TSF thread-focus callbacks explicitly.
    auto focus = [&](bool enable) {
        auto sink = query<ITfThreadFocusSink>(tip.Get());
        CHECK(sink != nullptr);
        HR(manager->SetFocus(enable ? doc.Get() : nullptr));
        if (enable) HR(sink->OnSetThreadFocus());
        else HR(sink->OnKillThreadFocus());
    };

    // Non-empty selections can contain formatting or embedded objects. Neither
    // spelling nor cancellation may alter them, even without a TSF backup.
    auto select_first = [&](LONG count) {
        HR(request(context.Get(), app, TF_ES_SYNC | TF_ES_READWRITE, [&](TfEditCookie ec) {
            ComPtr<ITfRange> range;
            HR(context->GetStart(ec, range.GetAddressOf()));
            LONG moved{};
            HR(range->ShiftEnd(ec, count, &moved, nullptr));
            CHECK(moved == count);
            TF_SELECTION sel{range.Get(), {TF_AE_END, FALSE}};
            return context->SetSelection(ec, 1, &sel);
        }));
    };
    select_first(2);
    CHECK(press('W'));
    CHECK(text(context.Get(), app) == L"你好世界。ab");
    CHECK(press(VK_ESCAPE));
    CHECK(text(context.Get(), app) == L"你好世界。ab");
    CHECK(press('W'));
    CHECK(press(VK_BACK));
    CHECK(text(context.Get(), app) == L"你好世界。ab");
    CHECK(press('A'));
    CHECK(press(VK_RETURN));
    CHECK(text(context.Get(), app) == L"a世界。ab");
    select_first(1);
    for (char ch : std::string("NIHAO")) CHECK(press(ch));
    CHECK(press(VK_SPACE));
    CHECK(text(context.Get(), app) == L"你好世界。ab");
    select_first(2);
    CHECK(press('N'));
    focus(false);
    CHECK(text(context.Get(), app) == L"你好世界。ab");
    CHECK(!visible_candidate() && !visible_notice() && !status_window());
    focus(true);
    CHECK(status_window());
    // Dispatch directly to this test thread's bar. No system mouse or key events.
    auto click_status = [&](int x) {
        const HWND wnd = status_window();
        CHECK(wnd && GetWindowThreadProcessId(wnd,nullptr) == GetCurrentThreadId());
        const UINT dpi = GetDpiForWindow(wnd);
        const LPARAM p = MAKELPARAM(MulDiv(x,dpi,96),MulDiv(23,dpi,96));
        const HWND focusBefore = GetFocus();
        CHECK(GetWindowLongPtrW(wnd,GWL_EXSTYLE) & WS_EX_NOACTIVATE);
        SendMessageW(wnd,WM_LBUTTONDOWN,MK_LBUTTON,p);
        SendMessageW(wnd,WM_LBUTTONUP,0,p);
        CHECK(GetFocus() == focusBefore);
    };
    click_status(63);
    check_indicator(manager.Get(),false);
    CHECK(!press('X'));
    HR(input_mode(manager.Get())->OnClick(TF_LBI_CLK_LEFT,{},nullptr));
    check_indicator(manager.Get(),true);
    HR(input_mode(manager.Get())->OnClick(TF_LBI_CLK_RIGHT,{},nullptr));
    CHECK(!status_window());
    focus(false);
    focus(true);
    CHECK(!status_window());
    HR(input_mode(manager.Get())->OnClick(TF_LBI_CLK_RIGHT,{},nullptr));
    CHECK(status_window());
    click_status(95);
    CHECK(!press(VK_OEM_PERIOD));
    click_status(95);
    click_status(127);
    BOOL wideDigit{};
    HR(keys->OnTestKeyDown(context.Get(),'7',1,&wideDigit));
    CHECK(wideDigit);
    click_status(127);
    click_status(159);
    CHECK(visible_candidate());
    click_status(159);
    CHECK(!visible_candidate());
    CHECK(text(context.Get(),app) == L"你好世界。ab");
    HR(keys->OnSetFocus(FALSE));
    CHECK(!status_window());
    HR(keys->OnSetFocus(TRUE));
    CHECK(status_window());
    std::puts("PASS floating bar, focus, no activation, Shift, tray icons and bidirectional mode sync");
    select_first(0);

    // Decimal separators and time punctuation remain available to the app.
    CHECK(!press('3'));
    CHECK(!press(VK_OEM_PERIOD));
    CHECK(!press('2'));
    CHECK(!chord(VK_OEM_1, false, true));
    CHECK(!chord('E', true, false));
    keyboard.set(true, false, true);
    CHECK(!press(VK_OEM_PERIOD)); // AltGr must not toggle punctuation
    keyboard.set();

    // The three mode actions are independent, including in English mode.
    CHECK(punctuation(true));
    CHECK(visible_notice() && !visible_candidate());
    CHECK(!press(VK_OEM_PERIOD));
    shift();
    CHECK(!press('B'));
    CHECK(!press(VK_OEM_PERIOD));
    CHECK(punctuation());
    CHECK(visible_notice() && !visible_candidate());
    BOOL chineseMark = FALSE;
    HR(keys->OnTestKeyDown(context.Get(), VK_OEM_PERIOD, 1, &chineseMark));
    CHECK(chineseMark);
    CHECK(width(true));
    CHECK(visible_notice() && !visible_candidate());
    CHECK(press('7'));
    CHECK(text(context.Get(), app).starts_with(L"７"));
    HR(tip->Deactivate());
    CHECK(!keys);
    CHECK(!status_window());
    tip.Reset();
    HR(factory->CreateInstance(nullptr, IID_PPV_ARGS(tip.GetAddressOf())));
    HR(tip->Activate(&host, client));
    CHECK(keys != nullptr);
    CHECK(press('8')); // first key after activation uses persisted full-width mode
    CHECK(text(context.Get(), app).starts_with(L"７８"));
    CHECK(width());
    CHECK(!press('9'));
    if (!press('A')) {
        shift();
        CHECK(press('A'));
    }
    CHECK(press(VK_ESCAPE));
    CHECK(!press(VK_OEM_PERIOD)); // Chinese remembered its own punctuation preference
    CHECK(punctuation());
    CHECK(press(VK_OEM_PERIOD));
    CHECK(text(context.Get(), app).starts_with(L"７８。"));

    const auto prior = text(context.Get(), app);
    CHECK(emoji(true));
    CHECK(visible_candidate());
    CHECK(!press(VK_TAB));
    CHECK(!visible_candidate() && text(context.Get(), app) == prior);
    CHECK(emoji());
    focus(false);
    CHECK(!visible_candidate() && text(context.Get(), app) == prior);
    focus(true);
    CHECK(emoji());
    CHECK(press(VK_ESCAPE));
    CHECK(!visible_candidate() && text(context.Get(), app) == prior);
    CHECK(emoji());
    CHECK(press('1'));
    CHECK(!visible_candidate());
    const auto inserted = text(context.Get(), app);
    CHECK(inserted == prior.substr(0, 3) + L"😂" + prior.substr(3));
    // Searching with a spelling already in progress replaces that composition
    // rather than leaving Latin letters or committing the best Chinese word.
    for (char ch : std::string_view("XIAO")) CHECK(press(ch));
    CHECK(emoji());
    CHECK(visible_candidate());
    CHECK(press(VK_SPACE));
    auto expected = inserted;
    expected.insert(inserted.size() - (prior.size() - 3), L"😊");
    CHECK(text(context.Get(), app) == expected);
    CHECK(!visible_candidate());

    // Exercise both locations in the middle of existing text. The suffix
    // stays untouched as the inline composition is created and removed.
    auto prefix = expected.substr(0, expected.size() - (prior.size() - 3));
    const auto suffix = prior.substr(3);
    auto with = [&](std::wstring_view middle) { return prefix + std::wstring(middle) + suffix; };
    type("DUOLA");
    CHECK(chord('A',false,true));
    prefix+=L"哆啦A";
    CHECK(document()==with(L"") && !visible_candidate());
    check_indicator(manager.Get(),true);
    type("MENG");
    CHECK(press(VK_SPACE));
    prefix+=L"梦";
    CHECK(document()==with(L"") && !visible_candidate());
    type("NIHAO");
    shift();
    prefix+=L"你好";
    CHECK(document()==with(L"") && !press('Z'));
    check_indicator(manager.Get(),false);
    shift();
    check_indicator(manager.Get(),true);
    std::puts("PASS mixed Chinese and English, Shift letter and Shift tap stay in this service");
    type("HAODI");
    CHECK(press(VK_BACK) && press('I') && press(VK_SPACE));
    prefix+=L"好滴";
    CHECK(document()==with(L"") && !visible_candidate());
    type("VE");
    const auto panel=visible_window(L"BaiZhi-IMC.Candidate.");
    RECT grid{};
    CHECK(panel && GetClientRect(panel,&grid) && document()==with(L""));
    CHECK(SendMessageW(panel,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE);
    // Row two, column one in the scaled 416 x 302 popup. Recent picks
    // above only reorder two faces already in the first row.
    const auto heart=MAKELPARAM(MulDiv(58,grid.right,416),MulDiv(111,grid.bottom,302));
    SendMessageW(panel,WM_LBUTTONDOWN,MK_LBUTTON,heart);
    SendMessageW(panel,WM_LBUTTONUP,0,heart);
    prefix+=L"❤️";
    CHECK(document()==with(L"") && !visible_candidate());
    std::puts("PASS intact haodi and non-activating second-row Emoji click in mid-document");
    type("SHOUDUAO");
    CHECK(document() == with(L"") && visible_candidate());
    CHECK(spelling(true)); // held shortcut must switch once
    CHECK(document() == with(L"shoudao") && visible_candidate());
    CHECK(spelling());
    CHECK(document() == with(L"") && visible_candidate());
    CHECK(press(VK_RETURN));
    prefix += L"shouduao";
    CHECK(document() == with(L"") && !visible_candidate());

    type("SHOUDUAO");
    CHECK(spelling());
    CHECK(document() == with(L"shoudao"));
    shift();
    prefix += L"shouduao";
    CHECK(document() == with(L"") && !visible_candidate());
    check_indicator(manager.Get(), false);
    shift();
    check_indicator(manager.Get(), true);
    type("HAODI");
    CHECK(document()==with(L"haodi") && press(VK_ESCAPE) && document()==with(L""));
    type("NIHAO");
    CHECK(document() == with(L"nihao"));
    CHECK(press(VK_BACK) && document() == with(L"niha"));
    CHECK(press(VK_ESCAPE) && document() == with(L""));
    type("NIHAO");
    CHECK(!press(VK_TAB));
    CHECK(document() == with(L"") && !visible_candidate());
    type("SHOUDUAO");
    CHECK(document() == with(L"shoudao"));
    CHECK(press(VK_RETURN));
    prefix += L"shouduao";
    CHECK(document() == with(L"") && !visible_candidate());

    type("NIHAOSHIJIE");
    CHECK(press('2'));
    prefix += L"你好";
    CHECK(document() == with(L"shijie"));
    CHECK(spelling());
    CHECK(document() == with(L"") && visible_candidate());
    CHECK(press(VK_OEM_PERIOD));
    prefix += L"世界。";
    CHECK(document() == with(L"") && !visible_candidate());
    type("NIHAOSHIJIE");
    CHECK(press('2'));
    prefix += L"你好";
    CHECK(document() == with(L"") && visible_candidate());
    CHECK(press(VK_SPACE));
    prefix += L"世界";
    CHECK(document() == with(L"") && !visible_candidate());

    type("NI");
    CHECK(spelling() && document() == with(L"ni"));
    CHECK(emoji());
    CHECK(press(VK_ESCAPE));
    CHECK(document() == with(L"ni") && visible_candidate());
    focus(false);
    CHECK(document() == with(L"") && !visible_candidate());
    focus(true);
    select_first(2);
    type("NIHAO");
    CHECK(document() == with(L"") && visible_candidate());
    CHECK(spelling() && document() == with(L""));
    CHECK(spelling() && document() == with(L""));
    CHECK(press(VK_ESCAPE) && document() == with(L""));
    CHECK(press('N'));
    CHECK(spelling() && document() == with(L""));
    select_first(0); // host moved the caret during popup-only composition
    CHECK(!visible_candidate() && document() == with(L""));
    CHECK(!press(VK_SPACE) && !spelling());
    std::puts("PASS popup-only and inline spelling, correction, original literal, selection, partial commit and Tab");
    type("SHENGRI");
    CHECK(press(VK_SPACE) && !visible_candidate());
    type("K");
    CHECK(press(VK_SPACE) && document().starts_with(L"生日快乐"));
    type("SHENGRI");
    CHECK(press(VK_SPACE));
    select_first(0);
    type("K");
    CHECK(press(VK_SPACE) && document().starts_with(L"看生日快乐"));
    baizhi::Modes settings;
    settings.open({});
    settings.set(baizhi::Modes::Known,baizhi::Modes::NoShift);
    BOOL handled=TRUE;
    HR(keys->OnTestKeyDown(context.Get(),VK_SHIFT,1,&handled));
    CHECK(!handled);
    HR(keys->OnTestKeyUp(context.Get(),VK_SHIFT,1,&handled));
    CHECK(!handled);
    for (unsigned scheme=0;scheme<4;++scheme) {
        constexpr const char* spellings[]{"NIHAO","NIHC","NIHK","WQVB"};
        settings.set(baizhi::Modes::Known,scheme<<5);
        select_first(0);
        type(spellings[scheme]);
        CHECK(press(VK_SPACE) && document().starts_with(L"你好"));
    }
    settings.set(baizhi::Modes::Known,0);
    std::puts("PASS adjacent context, caret reset, shared settings, four schemes and disabled Shift");
    select_first(0);
    type("WAI");
    CHECK(press('2') && document().starts_with(L"歪"));
    select_first(0);
    type("YI");
    CHECK(press('4') && document().starts_with(L"意歪") && !visible_candidate());
    type("WAI");
    CHECK(press(VK_SPACE) && document().starts_with(L"意外歪") && !visible_candidate());
    select_first(0);
    type("YI");
    CHECK(press(VK_SPACE) && document().starts_with(L"意意外歪"));
    type("WSI");
    CHECK(press(VK_SPACE) && document().starts_with(L"意外意外歪"));
    std::puts("PASS personal homophones, cross-commit context and short typo via TSF");
    select_first(0);
    type("L");
    CHECK(press('2') && document().starts_with(L"了"));
    select_first(0);
    type("L");
    CHECK(press(VK_SPACE) && document().starts_with(L"了了"));
    select_first(0);
    type("LAI");
    CHECK(press(VK_SPACE) && document().starts_with(L"来了了"));
    select_first(0);
    type("KAIHUI");
    CHECK(press(VK_SPACE) && press(VK_OEM_PERIOD) && document().starts_with(L"开会。") && !visible_candidate());
    type("JD");
    CHECK(press('2') && document().starts_with(L"开会。记得准时参加"));
    select_first(0);
    type("GITH");
    CHECK(press('2') && document().starts_with(L"GitHub"));
    std::puts("PASS short-code learning, full spelling, cross-sentence prediction and GitHub through TSF");
    select_first(0);
    type("YI");
    CHECK(press('5') && document().starts_with(L"①") && !visible_candidate());
    select_first(0);
    type("JIAHAO");
    CHECK(press('2') && document().starts_with(L"+①"));
    select_first(0);
    type("DEERTA");
    CHECK(press('2') && document().starts_with(L"Δ+①"));
    select_first(0);
    type("V");
    CHECK(chord('X',false,true));
    type("HEART");
    CHECK(press(VK_SPACE) && document().starts_with(L"❤️Δ+①"));
    select_first(0);
    type("VYKU");
    CHECK(press(VK_SPACE) && document().starts_with(L"(T_T)❤️"));
    select_first(0);
    type("V12");
    CHECK(chord(VK_OEM_PLUS,false,true) && press('3') && chord('8',false,true) && press('2'));
    CHECK(press(VK_RIGHT) && press(VK_SPACE) && document().starts_with(L"12+3×2=18(T_T)"));
    CHECK(!visible_candidate() && !press(VK_TAB));
    std::puts("PASS circled numbers, Greek symbols, Emoji, kaomoji and inline calculation through TSF");
    select_first(0);
    type("HANGBAOLE");
    CHECK(visible_candidate() && press(VK_SPACE) && document().starts_with(L"夯爆了"));
    CHECK(!visible_candidate() && !press(VK_TAB));
    select_first(0);
    type("JTWSWMYQQCFB");
    CHECK(press(VK_SPACE) && document().starts_with(L"今天晚上我们一起去吃饭吧"));
    CHECK(!visible_candidate() && !press(VK_TAB));
    std::puts("PASS offline hot phrases and sentence conversion through TSF");
    focus(false);
    HR(tip->Deactivate());
    CHECK(!keys);
    HR(doc->Pop(TF_POPF_ALL));
    HR(manager->Deactivate());
}

#include "games.hpp"
#ifndef BAIZHI_TSF_EMBEDDED
static void run_smoke(int argc, wchar_t** argv) {
    const bool bench = argc == 3 && std::wstring_view(argv[2]) == L"--bench";
    const bool gameBench = argc == 3 && std::wstring_view(argv[2]) == L"--game-bench";
    const bool games = gameBench || (argc == 3 && std::wstring_view(argv[2]) == L"--games");
    CHECK(argc == 2 || bench || games);
    HR(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    if (bench) memory("Before loading DLL");
    HMODULE dll = LoadLibraryW(fs::absolute(argv[1]).c_str());
    CHECK(dll != nullptr);
    auto load = reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll, "DllGetClassObject"));
    auto unload = reinterpret_cast<decltype(&DllCanUnloadNow)>(GetProcAddress(dll, "DllCanUnloadNow"));
    CHECK(load && unload && unload() == S_OK);
    ComPtr<IClassFactory> factory;
    HR(load(service_id, IID_PPV_ARGS(factory.GetAddressOf())));
    CHECK(unload() == S_FALSE);
    if (!games) exercise(factory.Get(), bench);
    if (!bench) {
        game_chat_test(factory.Get(),Client::uiOnly,gameBench);
        game_chat_test(factory.Get(),Client::added);
        game_chat_test(factory.Get(),Client::ordinary);
    }
    factory.Reset();
    CoUninitialize();
    CHECK(unload() == S_OK);
    FreeLibrary(dll);
    std::printf("TSF (%zu-bit): private document, key routing, composition and unload passed.\n",sizeof(void*)*8);
}

int wmain(int argc, wchar_t** argv) {
    const auto name=L"BaiZhi-IMC-Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const auto profile=fs::temp_directory_path()/name;
    CHECK(fs::create_directory(profile));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", profile.c_str()));
    // A real UIElement manager can change thread focus during a run on the
    // input desktop. Keep every popup and keyboard state on a private worker.
    constexpr DWORD rights=DESKTOP_READOBJECTS|DESKTOP_CREATEWINDOW|DESKTOP_WRITEOBJECTS;
    HDESK desktop{};
    std::thread worker([&] {
        desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,rights,nullptr);
        CHECK(desktop && SetThreadDesktop(desktop));
        run_smoke(argc,argv);
    });
    worker.join();
    // TSF can retain a desktop handle until the process exits.
    CloseDesktop(desktop);
    fs::remove(profile / "BaiZhi-IMC" / "ranking-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "habits-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "links-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "adaptive-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "intelligence-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "modes-v1.bin");
    fs::remove(profile / "BaiZhi-IMC" / "game-chat-v1.txt");
    fs::remove(profile / "BaiZhi-IMC");
    fs::remove(profile);
    return 0;
}
#endif
