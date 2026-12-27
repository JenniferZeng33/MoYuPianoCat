#pragma once
#include <uiautomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string_view>
#include <vector>
#include "keys.h"

// Shows the key being pressed in any ordinary app, like the macOS listen-only tap.
// Keys live in memory for one note. Nothing here writes, logs or sends them, and
// Raw Input is a copy: it cannot block, change or delay what the user types.

inline bool ordinaryDesktop() {
    HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) return false;
    wchar_t name[64]{};
    DWORD needed = 0;
    const bool normal = GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof(name), &needed) &&
                        !wcscmp(name, L"Default");
    CloseDesktop(desktop);
    return normal;
}

inline DWORD integrityLevel(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return MAXDWORD;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    DWORD level = MAXDWORD, count = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &count)) {
        const PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buffer)->Label.Sid;
        level = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
    }
    CloseHandle(token);
    return level;
}

// An elevated window cannot be checked for password fields, so stay out of it.
inline bool higherPrivilege(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return true;
    const DWORD level = integrityLevel(process);
    CloseHandle(process);
    return level > integrityLevel(GetCurrentProcess());
}

inline bool sensitiveMarker(std::wstring_view label) {
    for (const auto word : {L"验证码", L"驗證碼", L"校验码", L"校驗碼", L"动态码", L"動態碼",
                            L"短信码", L"簡訊碼", L"安全码", L"安全碼", L"密码", L"密碼", L"口令"})
        if (label.find(word) != std::wstring_view::npos) return true;

    constexpr std::wstring_view markers[] = {
        L"password", L"passcode", L"onetimecode", L"onetimepin", L"verificationcode",
        L"securitycode", L"authcode", L"authenticatorcode", L"smscode", L"pincode", L"otpcode",
        L"totp", L"otp", L"pin", L"cvv", L"cvc", L"2fa", L"mfa"
    };
    auto lower = [](wchar_t c) { return c >= L'a' && c <= L'z'; };
    auto upper = [](wchar_t c) { return c >= L'A' && c <= L'Z'; };
    auto letter = [&](wchar_t c) { return lower(c) || upper(c); };
    // Short tokens need boundaries (loginOTP, OTPInput, but not shipping or hotpot).
    for (size_t start = 0; start < label.size(); ++start) {
        if (!letter(label[start]) && label[start] != L'2') continue;
        const bool boundary = !start || !letter(label[start-1]) ||
                              (lower(label[start-1]) && upper(label[start]));
        for (const auto word : markers) {
            const bool token = word.size() == 3;
            if (token && !boundary) continue;
            size_t pos = start, matched = 0;
            while (matched < word.size() && pos < label.size()) {
                wchar_t ch = label[pos++];
                if (ch == L' ' || ch == L'-' || ch == L'_') continue;
                if (upper(ch)) ch += L'a' - L'A';
                if (ch != word[matched]) break;
                ++matched;
            }
            if (matched != word.size()) continue;
            if (!token || pos == label.size() || !letter(label[pos]) ||
                (upper(label[pos]) && pos+1 < label.size() && lower(label[pos+1]))) return true;
        }
    }
    return false;
}

inline bool nativePassword(HWND window) {
    wchar_t name[64]{};
    return window && RealGetWindowClassW(window, name, ARRAYSIZE(name)) &&
           (!_wcsicmp(name, L"Edit") || !_wcsnicmp(name, L"RichEdit", 8)) &&
           (GetWindowLongPtrW(window, GWL_STYLE) & ES_PASSWORD);
}

// Unanswered covers missing, unsupported, failing and timed-out providers. Unfocused is
// an app that only names an outer pane, as browsers do until a new page is ready.
enum class Field { Unanswered, Ordinary, Sensitive, Unfocused };

// Reads flags and labels only. Never asks for a value, text, selection or a
// document name, which can be the user's own words.
class FieldProbe {
    Microsoft::WRL::ComPtr<IUIAutomation> api;
    Microsoft::WRL::ComPtr<IUIAutomationCacheRequest> identity, labels;

    static bool sensitive(BSTR text) {
        return text && sensitiveMarker({text, std::min<size_t>(SysStringLen(text), 512)});
    }
    static bool container(int type) {
        return type == UIA_PaneControlTypeId || type == UIA_WindowControlTypeId ||
               type == UIA_DocumentControlTypeId;
    }
    static bool labelled(int type) {
        return type == UIA_EditControlTypeId || type == UIA_ComboBoxControlTypeId ||
               type == UIA_SpinnerControlTypeId;
    }
    static constexpr DWORD connectLimit = 300, answerLimit = 600;
public:
    bool open() {
        Microsoft::WRL::ComPtr<IUIAutomation2> bounded;
        if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&bounded)))) {
            // One stuck app must not keep the check away from the next window.
            bounded->put_ConnectionTimeout(connectLimit);
            bounded->put_TransactionTimeout(answerLimit);
            api = bounded;
        } else if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&api)))) return false;
        if (FAILED(api->CreateCacheRequest(&identity)) || FAILED(api->CreateCacheRequest(&labels)))
            return false;
        for (const auto property : {UIA_ProcessIdPropertyId, UIA_ControlTypePropertyId,
                                    UIA_IsPasswordPropertyId, UIA_AutomationIdPropertyId,
                                    UIA_NativeWindowHandlePropertyId, UIA_HasKeyboardFocusPropertyId})
            if (FAILED(identity->AddProperty(property))) return false;
        return SUCCEEDED(labels->AddProperty(UIA_NamePropertyId)) &&
               SUCCEEDED(labels->AddProperty(UIA_HelpTextPropertyId));
    }

    Field read() {
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        const HWND root = GetForegroundWindow();
        GetGUIThreadInfo(0, &info);
        if (nativePassword(info.hwndFocus)) return Field::Sensitive;
        Microsoft::WRL::ComPtr<IUIAutomationElement> element, described;
        int process = 0, type = 0;
        BOOL password = FALSE, focused = TRUE;
        BSTR id = nullptr;
        const auto start = GetTickCount64();
        const HRESULT found = api->GetFocusedElementBuildCache(identity.Get(), &element);
        const bool late = GetTickCount64() - start >= connectLimit;
        if (FAILED(found) || !element ||
            FAILED(element->get_CachedIsPassword(&password)) ||
            FAILED(element->get_CachedControlType(&type)) ||
            FAILED(element->get_CachedProcessId(&process))) return Field::Unanswered;
        if (password) return Field::Sensitive;
        bool marked = SUCCEEDED(element->get_CachedAutomationId(&id)) && sensitive(id);
        SysFreeString(id);
        if (!marked && labelled(type)) {
            if (FAILED(element->BuildUpdatedCache(labels.Get(), &described)) || !described)
                return Field::Unanswered;
            BSTR name = nullptr, help = nullptr;
            described->get_CachedName(&name);
            described->get_CachedHelpText(&help);
            marked = sensitive(name) || sensitive(help);
            SysFreeString(name);
            SysFreeString(help);
        }
        if (marked) return Field::Sensitive;
        // While windows switch, UIA can still describe the one that was left.
        DWORD rootPid = 0, focusPid = 0;
        GetWindowThreadProcessId(root, &rootPid);
        if (info.hwndFocus) GetWindowThreadProcessId(info.hwndFocus, &focusPid);
        UIA_HWND window = nullptr;
        element->get_CachedNativeWindowHandle(&window);
        // After a timeout UIA describes the bare window instead of the field in it.
        if (window && late) return Field::Unanswered;
        const DWORD pid = static_cast<DWORD>(process);
        if (pid != rootPid && pid != focusPid) {
            // A console window belongs to the shell but its text to conhost, and only the
            // text's parent names the window.
            Microsoft::WRL::ComPtr<IUIAutomationTreeWalker> walker;
            Microsoft::WRL::ComPtr<IUIAutomationElement> parent;
            if (!window && SUCCEEDED(api->get_RawViewWalker(&walker)) &&
                SUCCEEDED(walker->GetParentElementBuildCache(element.Get(), identity.Get(), &parent)) && parent)
                parent->get_CachedNativeWindowHandle(&window);
            if (!window || GetAncestor(static_cast<HWND>(window), GA_ROOT) != root) return Field::Unanswered;
        }
        if (GetForegroundWindow() != root) return Field::Unanswered;
        element->get_CachedHasKeyboardFocus(&focused);
        return focused || !container(type) ? Field::Ordinary : Field::Unfocused;
    }
};

struct KeyPress {
    PianoKey key;
    bool navigates;   // Tab, Enter and shortcuts often move focus.
};

// Which keys are down, only to skip auto-repeat and shortcuts.
class HeldKeys {
    struct Held { BYTE vk; ULONGLONG at; } keys[512]{};
public:
    void clear() { for (auto& key : keys) key = {}; }

    KeyPress read(const RAWKEYBOARD& raw, ULONGLONG now) {
        if ((raw.Flags & RI_KEY_E1) || !raw.VKey || raw.VKey >= 0xff || raw.VKey == VK_PACKET ||
            raw.VKey == VK_PAUSE || raw.VKey == VK_SNAPSHOT) return {};
        bool extended = raw.Flags & RI_KEY_E0;
        UINT scan = raw.MakeCode;
        if (!scan) { // Injected by virtual key only.
            scan = MapVirtualKeyW(raw.VKey, MAPVK_VK_TO_VSC_EX);
            extended |= (scan >> 8) == 0xe0;
        }
        scan &= 0xff;
        // Keyboards add these fake Shifts around navigation keys.
        if (extended && (scan == 0x2a || scan == 0x36)) return {};
        auto& held = keys[scan | (extended ? 0x100 : 0)];
        if (raw.Flags & RI_KEY_BREAK) { held = {}; return {}; }
        const bool repeated = held.vk;
        held = {static_cast<BYTE>(raw.VKey), now};
        if (repeated) return {};
        const bool modified = keys[0x1d].vk || keys[0x11d].vk || keys[0x38].vk || keys[0x138].vk ||
                              keys[0x15b].vk || keys[0x15c].vk;
        const unsigned functionNumber = raw.VKey >= VK_F1 && raw.VKey <= VK_F20 ?
                                        raw.VKey - VK_F1 + 1 : 0;
        const auto key = pianoKey(scan, extended, false, modified, true, functionNumber);
        return {key, (modified && !key.anchor) || scan == 0x0f || scan == 0x1c};
    }

    // A release is lost when it happens on the lock screen or in an elevated window.
    void forgetReleased(ULONGLONG now) {
        for (auto& key : keys)
            if (key.vk && now - key.at > 1100 && !(GetAsyncKeyState(key.vk) & 0x8000)) key = {};
    }
};

// A note plays only if the field was known to be ordinary before the press and is
// still ordinary after it. Every wait is bounded, and late keys are dropped.
class TypingGate {
    struct Waiting { PianoKey key; unsigned ticket; ULONGLONG at; };
    std::vector<Waiting> waiting;
    Field field = Field::Unanswered;
    // assumed: ordinary only because the wait ran out. unclear: this window never says
    // what has the focus. restless: it moves the focus faster than it can answer.
    bool away = true, assumed = false, unclear = false, restless = false;
    unsigned asked = 0, moved = 0, spent = 0;
    ULONGLONG since = 0, changed = 0, judged = 0, settled = 0, confirmed = 0;

    bool slow() const { return spent > keyLimit; }
    void open(ULONGLONG now) {
        if (field != Field::Ordinary) judged = now;
        field = Field::Ordinary;
    }
    void release(unsigned ticket, ULONGLONG now) {
        size_t count = 0;
        for (; count < waiting.size() && waiting[count].ticket <= ticket; ++count)
            if (now - waiting[count].at <= (slow() ? lateLimit : staleAfter))
                notes.push_back(waiting[count].key);
        waiting.erase(waiting.begin(), waiting.begin() + count);
    }
public:
    static constexpr ULONGLONG focusLimit = 1200, totalLimit = 2000, restlessGap = 1000,
                               keyLimit = 120, settleTime = 100, staleAfter = 250,
                               lateLimit = 400, rememberSensitive = 3000;
    std::vector<PianoKey> notes;
    bool hush = false;
    // Until then a slow app may be busy answering us and unable to report new focus.
    ULONGLONG blocked = 0;

    unsigned ticket() const { return asked; }
    bool absent() const { return away; }
    // Each key asks again, so a known ordinary field needs few checks in between. A slow
    // app may answer on the thread that handles its typing: leave it most of the time.
    unsigned pause() const {
        if (field == Field::Unanswered) return 100;
        if (slow()) return std::min(spent * 3, 1500u);
        return field == Field::Ordinary ? 1000 : 100;
    }

    // Our own window, the lock screen or an elevated window has the keyboard.
    void leave() {
        away = true;
        field = Field::Unanswered;
        spent = 0;
        waiting.clear();
    }

    void move(ULONGLONG now, bool window) {
        if (away && !window) return;
        if (window) {
            spent = 0;
            unclear = restless = false;
        } else if (restless) {
            // Constant focus events cannot keep a slow app silent.
            const bool more = now - changed < restlessGap;
            changed = now;
            if (more) return;
            restless = false;
        }
        if (window || field != Field::Unanswered) since = now;
        changed = now;
        away = false;
        field = Field::Unanswered;
        moved = ++asked;
        for (auto& key : waiting) key.ticket = asked;
    }

    void press(KeyPress press, ULONGLONG at, ULONGLONG now) {
        tick(now);
        const bool allowed = !away && field == Field::Ordinary && at >= judged && at >= settled &&
                             now - at <= staleAfter;
        if (press.navigates) settled = at + settleTime;
        if (!allowed || !press.key.anchor) return;
        if (!slow()) waiting.push_back({press.key, ++asked, at});
        else if (now < blocked) waiting.push_back({press.key, asked, at});
        else notes.push_back(press.key);
    }

    void judge(unsigned ticket, Field answer, unsigned elapsed, ULONGLONG now) {
        // Ignore an answer about the field that was left.
        if (away || static_cast<int>(ticket - moved) < 0) return;
        spent = elapsed;
        if (!slow()) restless = false;
        if (answer == Field::Sensitive) {
            hush |= field != Field::Sensitive;
            field = answer;
            confirmed = now;
            assumed = unclear = false;
            waiting.clear();
            notes.clear();
            return;
        }
        if (answer == Field::Ordinary) {
            assumed = unclear = false;
        } else {
            if (field == Field::Sensitive && now - confirmed < rememberSensitive) return;
            if (answer == Field::Unfocused) {
                unclear |= field == Field::Ordinary && assumed;
                // A new page is loading: its password field may already take the keys.
                if (field == Field::Ordinary && !assumed) {
                    move(now, false);
                    waiting.clear();
                }
            }
            if (field == Field::Unanswered && !unclear) { tick(now); return; }
            assumed = true;
        }
        open(now);
        if (slow()) tick(now);
        else release(ticket, now);
    }

    void tick(ULONGLONG now) {
        if (away) return;
        if (field == Field::Unanswered &&
            (now - changed >= focusLimit || now - since >= totalLimit)) {
            restless = now - changed < focusLimit;
            assumed = true;
            open(now);
            waiting.clear();
        }
        if (field != Field::Ordinary || waiting.empty()) return;
        if (!slow() && now - waiting.front().at >= keyLimit) spent = keyLimit + 1;
        if (slow() && now >= blocked) release(asked, now);
    }
};

class TypingMonitor {
    HWND owner = nullptr, root = nullptr, focus = nullptr;
    UINT answerMessage = 0, errorMessage = 0;
    HWINEVENTHOOK focusHook = nullptr;
    HANDLE thread = nullptr;
    bool listening = false, elevated = false;
    HeldKeys held;
    TypingGate gate;
    std::mutex state;
    std::condition_variable wake;
    unsigned wanted = 0, pause = 100;
    ULONGLONG blocked = 0;
    bool probing = false, quitting = false;
    static inline TypingMonitor* current = nullptr;

    static DWORD WINAPI entry(void* value) {
        static_cast<TypingMonitor*>(value)->probe();
        return 0;
    }
    void probe() {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            FieldProbe fields;
            if (SUCCEEDED(initialized) && fields.open()) check(fields);
            else PostMessageW(owner, errorMessage, 0, 0);
        }
        if (SUCCEEDED(initialized)) CoUninitialize();
    }
    void check(FieldProbe& fields) {
        unsigned done = 0;
        std::chrono::steady_clock::time_point last;
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(state);
                wake.wait(lock, [&] { return probing || quitting; });
                // Also look between keys: a field can change its type or label in place.
                const unsigned used = pause;
                const auto due = [&] { return quitting || !probing || wanted != done; };
                wake.wait_until(lock, last + std::chrono::milliseconds(used),
                                [&] { return due() || pause != used; });
                if (quitting) return;
                if (!probing || (!due() && pause != used)) continue;
                done = wanted;
                blocked = GetTickCount64() + 1000;
            }
            const auto start = GetTickCount64();
            const auto answer = fields.read();
            const auto elapsed = std::min<ULONGLONG>(GetTickCount64() - start, 0xffff);
            last = std::chrono::steady_clock::now();
            PostMessageW(owner, answerMessage, done,
                         MAKELPARAM(static_cast<WORD>(answer), static_cast<WORD>(elapsed)));
            std::unique_lock<std::mutex> lock(state);
            const bool slow = elapsed > TypingGate::keyLimit;
            blocked = slow ? GetTickCount64() + 50 : 0;
            // Let a slow app catch up with its own input before asking again.
            if (slow) wake.wait_for(lock, std::chrono::milliseconds(100), [&] { return quitting || !probing; });
        }
    }
    static void CALLBACK focused(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD) {
        if (!current || !current->listening) return;
        DWORD pid = 0, rootPid = 0;
        GetWindowThreadProcessId(window, &pid);
        GetWindowThreadProcessId(current->root, &rootPid);
        if (window && pid != rootPid && GetAncestor(window, GA_ROOT) != current->root) return;
        current->gate.move(GetTickCount64(), false);
        current->ask();
    }
    void ask() {
        {
            std::lock_guard<std::mutex> lock(state);
            if (wanted == gate.ticket() && pause == gate.pause()) return;
            pause = gate.pause();
            wanted = gate.ticket();
        }
        wake.notify_one();
    }
    void look(ULONGLONG now) {
        const HWND next = GetForegroundWindow();
        DWORD pid = 0;
        if (next) GetWindowThreadProcessId(next, &pid);
        const bool normal = ordinaryDesktop();
        if (!normal) held.clear();
        if (next != root) elevated = pid && pid != GetCurrentProcessId() && higherPrivilege(pid);
        if (!normal || !pid || pid == GetCurrentProcessId() || elevated) {
            root = next;
            focus = nullptr;
            gate.leave();
            return;
        }
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        GetGUIThreadInfo(0, &info);
        if (gate.absent() || next != root || info.hwndFocus != focus) {
            root = next;
            focus = info.hwndFocus;
            gate.move(now, true);
        }
        {
            std::lock_guard<std::mutex> lock(state);
            gate.blocked = blocked;
        }
        if (nativePassword(focus)) gate.judge(gate.ticket(), Field::Sensitive, 0, now);
    }

    static bool listen(HWND window) {
        RAWINPUTDEVICE keyboard{1, 6, DWORD(window ? RIDEV_INPUTSINK : RIDEV_REMOVE), window};
        return RegisterRawInputDevices(&keyboard, 1, sizeof(keyboard)) != FALSE;
    }
public:
    bool active() const { return listening; }

    bool start(HWND window, UINT answer, UINT error) {
        if (listening) return true;
        owner = window; answerMessage = answer; errorMessage = error;
        current = this;
        if (!thread && !(thread = CreateThread(nullptr, 0, entry, this, 0, nullptr))) return false;
        focusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr, focused, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!focusHook || !listen(window)) { stop(); return false; }
        listening = true;
        {
            std::lock_guard<std::mutex> lock(state);
            probing = true;
        }
        wake.notify_one();
        tick();
        return true;
    }

    // Keys stop arriving before this returns; queued ones are ignored.
    void stop() {
        listen(nullptr);
        listening = false;
        if (focusHook) UnhookWinEvent(focusHook);
        focusHook = nullptr;
        {
            std::lock_guard<std::mutex> lock(state);
            probing = false;
        }
        wake.notify_one();
        held.clear();
        gate.leave();
        gate.notes.clear();
        gate.hush = false;
        root = focus = nullptr;
    }

    bool finish() {
        stop();
        if (!thread) return true;
        {
            std::lock_guard<std::mutex> lock(state);
            quitting = true;
        }
        wake.notify_one();
        if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0) return false;
        CloseHandle(thread);
        thread = nullptr;
        quitting = false;
        return true;
    }

    void input(HRAWINPUT handle) {
        RAWINPUT data{};
        UINT size = sizeof(data);
        if (!listening || GetRawInputData(handle, RID_INPUT, &data, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
            data.header.dwType != RIM_TYPEKEYBOARD) return;
        const auto now = GetTickCount64();
        const auto press = held.read(data.data.keyboard, now);
        if (!press.key.anchor && !press.navigates) return;
        look(now);
        // Judge by when the key went down, not by when a busy window got to it.
        const LONG age = static_cast<LONG>(GetTickCount() - static_cast<DWORD>(GetMessageTime()));
        gate.press(press, now - std::max(age, 0L), now);
        ask();
    }

    void answer(WPARAM ticket, LPARAM result) {
        if (!listening) return;
        const auto now = GetTickCount64();
        look(now);
        gate.judge(static_cast<unsigned>(ticket), static_cast<Field>(LOWORD(result)), HIWORD(result), now);
        ask();
    }

    void tick() {
        if (!listening) return;
        const auto now = GetTickCount64();
        held.forgetReleased(now);
        look(now);
        gate.tick(now);
        ask();
    }

    // Play(anchor, cap) in order; hush() first when a sensitive field took over.
    template<class Play, class Hush> void drain(Play play, Hush hush) {
        if (gate.hush) hush();
        gate.hush = false;
        for (const auto key : gate.notes) play(key.anchor, key.cap);
        gate.notes.clear();
    }
};
