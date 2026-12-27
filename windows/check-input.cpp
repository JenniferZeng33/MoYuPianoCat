#define MOYUCAT_INPUT_TEST
#include "main.cpp"

unsigned sent;
void inputTestSend(const wchar_t*, int, int, unsigned, int) { ++sent; }

RAWKEYBOARD raw(USHORT vk, USHORT scan, USHORT flags = RI_KEY_MAKE) {
    RAWKEYBOARD key{};
    key.VKey = vk; key.MakeCode = scan; key.Flags = flags;
    return key;
}

std::wstring played(TypingGate& gate) {
    std::wstring caps;
    for (const auto note : gate.notes) caps += static_cast<wchar_t>(note.cap);
    gate.notes.clear();
    return caps;
}

int main() {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"MoYuCat.InputRegression";
    if (!RegisterClassW(&wc)) return 2;
    pet = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                         WS_POPUP, 0, 0, 32, 32, nullptr, nullptr, wc.hInstance, nullptr);
    HWND child = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 4, 4, pet, nullptr, wc.hInstance, nullptr);
    HWND unrelated = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 4, 4, nullptr, nullptr, wc.hInstance, nullptr);
    if (!pet || !child || !unrelated) return 2;
    unsigned failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
        if (!ok) ++failures;
    };
    for (const auto label : {L"请输入短信验证码", L"動態密碼", L"one-time code", L"login_otp_1",
                             L"Verification code", L"cardSecurityCode", L"Enter PIN", L"CVV2", L"cvc",
                             L"signInTotp", L"new-password", L"pinCode", L"auth_code", L"OTPInput",
                             L"verificationcodefield", L"loginOTP", L"2FA code"})
        check(sensitiveMarker(label), "sensitive field label or identifier pauses playback");
    check(!sensitiveMarker(L"") && !sensitiveMarker(L"Shipping address") &&
          !sensitiveMarker(L"HOTPOT") && !sensitiveMarker(L"输入笔记") && !sensitiveMarker(L"typing"),
          "ordinary labels and unrelated substrings do not suppress editing");
    auto control = [&](DWORD style) {
        return CreateWindowW(L"EDIT", L"", WS_CHILD | style, 0, 0, 10, 8, pet, nullptr, wc.hInstance, nullptr);
    };
    const HWND plain = control(0), password = control(ES_PASSWORD), readOnly = control(ES_READONLY);
    check(plain && password && readOnly && !nativePassword(plain) && nativePassword(password) &&
          !nativePassword(readOnly) && !nativePassword(child) && !nativePassword(nullptr),
          "only the native password style is sensitive; read-only and other controls are ordinary");
    {
        HeldKeys keys;
        auto cap = [&](USHORT vk, USHORT scan, USHORT flags = RI_KEY_MAKE) {
            return keys.read(raw(vk, scan, flags), 1000).key;
        };
        const auto a = cap('A', 0x1e);
        check(a.anchor == 'A' && a.cap == 'A' && !cap('A', 0x1e).anchor &&
              !cap('A', 0x1e, RI_KEY_BREAK).anchor && cap('A', 0x1e).cap == 'A',
              "one note per press; auto-repeat and release are silent");
        keys.clear();
        check(cap(VK_SHIFT, 0x2a).cap == L'⇧' && cap('5', 6).cap == '5' && cap('6', 7).anchor == 'Y',
              "Shift shows its own cap and keeps physical number keys");
        keys.clear();
        const auto control = keys.read(raw(VK_CONTROL, 0x1d), 1000);
        const auto shortcut = keys.read(raw('V', 0x2f), 1000);
        check(control.key.cap == L'⌃' && !control.navigates && !shortcut.key.anchor && shortcut.navigates &&
              !cap('V', 0x2f, RI_KEY_BREAK).anchor && !cap(VK_CONTROL, 0x1d, RI_KEY_BREAK).anchor &&
              cap('V', 0x2f).cap == 'V', "Ctrl shows its cap, silences the shortcut and then lets go");
        keys.clear();
        for (const auto [vk, scan, flags] : {std::tuple{VK_MENU,0x38,0}, {VK_MENU,0x38,RI_KEY_E0},
                                             {VK_LWIN,0x5b,RI_KEY_E0}, {VK_RWIN,0x5c,RI_KEY_E0}}) {
            const bool shown = cap(vk, scan, flags).anchor;
            check(shown && !cap('K', 0x25).anchor, "Alt and Win combinations are silent on either side");
            keys.clear();
        }
        check(cap(VK_PROCESSKEY, 0x14).cap == 'T' && cap('G', 0).cap == 'G' &&
              cap(VK_LEFT, 0, RI_KEY_E0).cap == L'←',
              "input methods keep the physical key; a missing scan code is recovered");
        check(!cap(VK_PACKET, 0x1e).anchor && !cap(0xff, 0x2a, RI_KEY_E0).anchor &&
              !cap(VK_SHIFT, 0x2a, RI_KEY_E0).anchor && !cap(VK_PAUSE, 0x1d, RI_KEY_E1).anchor &&
              cap('B', 0x30).cap == 'B', "synthetic text and fake shifts neither play nor stay held");
        check(cap(VK_F7, 0x41).cap == -7 && cap(VK_ESCAPE, 1).cap == L'⎋' && cap(VK_CAPITAL, 0x3a).cap == L'⇪',
              "function, Escape and Caps Lock keys have their Mac caps");
        check(keys.read(raw(VK_TAB, 0x0f), 1000).navigates && keys.read(raw(VK_RETURN, 0x1c), 1000).navigates &&
              !keys.read(raw('N', 0x31), 1000).navigates, "Tab and Enter are expected to move focus");
        keys.clear();
        keys.read(raw(VK_F24, 0x76), 1000);
        keys.forgetReleased(2000);
        const bool early = keys.read(raw(VK_LCONTROL, 0x1d), 2000).key.anchor && !cap('C', 0x2e).anchor;
        keys.forgetReleased(3500);
        check(early && cap('C', 0x2e).cap == 'C', "a release missed on the secure desktop is recovered");
    }
    {
        const KeyPress x{{'X','X'},false}, y{{'Y','Y'},false}, tab{{'Q',L'⇥'},true};
        const auto yes = Field::Ordinary, no = Field::Sensitive, none = Field::Unanswered,
                   outer = Field::Unfocused;
        TypingGate gate;
        gate.press(x, 10, 10);
        check(played(gate).empty(), "no key plays before a window has been judged");
        gate.move(100, true);
        gate.press(x, 105, 105);
        gate.judge(gate.ticket(), yes, 5, 110);
        gate.press(y, 108, 112);
        gate.tick(400);
        check(played(gate).empty(), "keys pressed during a focus change are dropped, never replayed");
        gate.press(x, 420, 421);
        const bool waits = played(gate).empty();
        gate.judge(gate.ticket(), yes, 5, 430);
        check(waits && played(gate) == L"X" && played(gate).empty(), "a key waits for one fresh check and plays once");
        gate.press(x, 440, 440); const auto first = gate.ticket();
        gate.press(y, 442, 442);
        gate.judge(first, yes, 5, 450);
        const auto one = played(gate);
        gate.judge(gate.ticket(), yes, 5, 455);
        check(one == L"X" && played(gate) == L"Y", "each key needs a check that started after it");
        gate.press(x, 500, 500); const auto stale = gate.ticket();
        gate.hush = false;
        gate.judge(stale, no, 5, 505);
        const bool silenced = gate.hush && played(gate).empty();
        gate.press(y, 510, 510); gate.judge(stale, no, 5, 515); gate.tick(900);
        check(silenced && played(gate).empty(), "a field that became sensitive in place drops the key and hushes");
        gate.judge(gate.ticket(), none, 5, 1000); gate.press(x, 1001, 1001); gate.tick(1300);
        check(played(gate).empty(), "one failed check does not open a sensitive field");
        gate.judge(gate.ticket(), yes, 5, 1400); gate.press(x, 1410, 1410);
        gate.judge(gate.ticket(), yes, 5, 1415);
        check(played(gate) == L"X", "an ordinary field recovers by itself");
        gate.press(x, 1500, 1500); const auto before = gate.ticket();
        gate.move(1505, false);
        gate.judge(before, yes, 5, 1510); gate.tick(1512);
        const bool held = played(gate).empty();
        gate.judge(gate.ticket(), no, 5, 1515); gate.tick(1700);
        check(held && played(gate).empty(), "an answer about the previous field cannot release a key");
        gate.move(2000, false); gate.judge(gate.ticket(), yes, 5, 2010);
        gate.press(tab, 2100, 2100); gate.judge(gate.ticket(), yes, 5, 2105);
        gate.press(x, 2150, 2150); gate.judge(gate.ticket(), yes, 5, 2160);
        gate.press(y, 2210, 2210); gate.judge(gate.ticket(), yes, 5, 2215);
        check(played(gate) == std::wstring{L'⇥', L'Y'}, "keys right after Tab wait for focus to settle");
        gate.move(3000, true);
        gate.tick(4199); gate.press(x, 4199, 4199); gate.tick(4201);
        const bool quiet = played(gate).empty();
        gate.press(y, 4210, 4210); gate.tick(4330);
        check(quiet && played(gate) == L"Y", "an app that never answers is ordinary after the limit");
        gate.judge(gate.ticket(), yes, 280, 4400);
        gate.press(x, 4410, 4410);
        const bool prompt = played(gate) == L"X" && gate.pause() >= 840;
        gate.press(y, 4420, 4420); played(gate); const auto left = gate.ticket();
        gate.move(4430, false); gate.press(x, 4440, 4440);
        gate.judge(left, yes, 280, 4600); gate.press(x, 4610, 4610); gate.tick(5000); gate.press(x, 5010, 5010);
        check(prompt && played(gate).empty(), "a slow app plays at once, but not before a new focus is judged");
        gate.hush = false;
        gate.judge(gate.ticket(), no, 560, 5100); gate.press(x, 5110, 5110); gate.tick(5400);
        check(played(gate).empty() && gate.hush, "a late sensitive answer still silences a slow app");
        gate.judge(gate.ticket(), yes, 280, 5500);
        std::wstring busy;
        for (ULONGLONG at = 5600; at < 8600; at += 200) {
            gate.move(at, false); gate.press(x, at + 10, at + 10);
            if (at == 7400) busy = played(gate);
        }
        check(busy.empty() && played(gate) == L"XXXXX", "a slow app's constant focus events cannot keep it silent");
        gate.judge(gate.ticket(), no, 280, 8610); gate.press(x, 8620, 8620);
        const bool caught = played(gate).empty();
        gate.judge(gate.ticket(), yes, 280, 8700); gate.move(9500, false); gate.press(x, 9510, 9510);
        check(caught && played(gate).empty(), "after them, sensitive answers and new focus count again");
        gate.move(10000, true); gate.judge(gate.ticket(), outer, 150, 10150); gate.press(x, 10160, 10160);
        gate.tick(10700); gate.press(x, 10710, 10710); gate.judge(gate.ticket(), no, 200, 10800);
        check(played(gate).empty(), "a browser page that is still loading is not taken for an ordinary field");
        gate.move(11000, false); gate.judge(gate.ticket(), yes, 5, 11010);
        gate.press(x, 11100, 11100); gate.judge(gate.ticket(), outer, 5, 11105);
        gate.press(x, 11200, 11200); gate.tick(11400); gate.judge(gate.ticket(), no, 5, 11500);
        check(played(gate).empty(), "a page that starts loading under the keys stops them");
        gate.move(12000, true); gate.judge(gate.ticket(), outer, 5, 12010); gate.tick(13200);
        gate.press(x, 13210, 13210); gate.judge(gate.ticket(), outer, 5, 13215);
        gate.move(13300, false); gate.judge(gate.ticket(), outer, 5, 13305);
        gate.press(y, 13310, 13310); gate.judge(gate.ticket(), outer, 5, 13315);
        check(played(gate) == L"XY", "a window that never names its focus waits only once");
        gate.judge(gate.ticket(), no, 5, 13400);
        gate.judge(gate.ticket(), none, 300, 16700); gate.press(y, 16710, 16710);
        check(played(gate) == L"Y", "a sensitive field that stops answering is not silent forever");
        gate.move(17000, true); gate.judge(gate.ticket(), yes, 5, 17010);
        gate.press(x, 17020, 17020); gate.tick(17139);
        const bool pending = played(gate).empty();
        gate.tick(17140);
        check(pending && played(gate) == L"X", "one slow check delays a key by a bounded time");
        gate.judge(gate.ticket(), yes, 280, 17150);
        gate.blocked = 18300; gate.press(x, 17300, 17300); gate.press(y, 17500, 17500);
        const auto during = gate.ticket();
        gate.blocked = 17730; gate.judge(during, yes, 280, 17680); gate.tick(17729);
        const bool blocked = played(gate).empty();
        gate.tick(17730);
        check(blocked && played(gate) == L"Y", "a check that keeps a slow app busy holds its keys, then drops old ones");
        gate.blocked = 18800; gate.press(x, 17900, 17900); gate.press(y, 18000, 18000);
        gate.blocked = 18130; gate.judge(gate.ticket(), yes, 280, 18080);
        gate.move(18090, false); gate.tick(18200);
        gate.judge(gate.ticket(), no, 280, 18380); gate.tick(18500);
        check(played(gate).empty(), "focus reported only after that check drops the keys it held");
        gate.blocked = 0; gate.move(18600, false); gate.judge(gate.ticket(), yes, 5, 18610);
        gate.press(x, 18620, 18900);
        check(played(gate).empty(), "a key handled too late is dropped");
        gate.press(x, 19000, 19000); gate.leave(); gate.judge(gate.ticket(), yes, 5, 19010);
        gate.press(y, 19020, 19020); gate.move(19030, false); gate.tick(20400);
        check(played(gate).empty(), "our own windows and the secure desktop never play");
    }
    TypingMonitor inactive;
    unsigned notes = 0;
    inactive.tick(); inactive.input(nullptr); inactive.answer(1, 1);
    inactive.drain([&](int, int) { ++notes; }, [&] { ++notes; });
    check(!inactive.active() && !notes && inactive.finish() && !inactive.active(),
          "a switched-off monitor ignores queued keys and starts nothing");
    wchar_t temp[MAX_PATH]{}, ini[MAX_PATH]{};
    const auto length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) || !GetTempFileNameW(temp, L"MYC", 0, ini)) return 2;
    settingsPath = ini;
    check(shouldStartPiano() && WritePrivateProfileStringW(L"Pet", L"Size", L"125", ini) &&
          shouldStartPiano(), "new and older profiles enable cross-app piano without a menu action");
    check(WritePrivateProfileStringW(L"Pet", L"CrossAppPiano", L"0", ini) && !shouldStartPiano() &&
          WritePrivateProfileStringW(L"Pet", L"CrossAppPiano", L"1", ini) && shouldStartPiano(),
          "manual off and on are restored independently of other preferences");
    check(WritePrivateProfileStringW(L"Pet", L"CrossAppPiano", L"10", ini) && !shouldStartPiano(),
          "invalid saved preference cannot start the monitor");
    settingsPath.clear();
    if (!DeleteFileW(ini)) return 2;
    std::wstring token;
    check(testProfileArgument(L"--temporary-test-profile=0123456789abcdef0123456789abcdef", token) &&
          token == L"0123456789abcdef0123456789abcdef", "bounded temporary token accepted");
    check(!testProfileArgument(L"--temporary-test-profile=..\\settings.ini", token) &&
          !testProfileArgument(L"--temporary-test-profile=C:\\invalid\\profile", token) &&
          !testProfileArgument(L"--temporary-test-profile=0123456789abcdef0123456789abcde/", token) &&
          !testProfileArgument(L"--temporary-test-profile=0123456789ABCDEF0123456789ABCDEF", token),
          "temporary profile rejects paths and malformed tokens");
    const auto primary = reinterpret_cast<HMONITOR>(1), secondary = reinterpret_cast<HMONITOR>(2),
               replacement = reinterpret_cast<HMONITOR>(3);
    check(chooseDisplay({{secondary,L"left",false},{primary,L"main",true}},L"left") == secondary,
          "saved secondary monitor selected independently of enumeration order");
    check(chooseDisplay({{secondary,L"left",false},{primary,L"main",true}},L"removed") == primary,
          "missing saved monitor returns to primary");
    check(chooseDisplay({{secondary,L"left",false},{replacement,L"new",true}},L"main") == replacement,
          "removed primary and changed primary return to current primary");
    check(chooseDisplay({{secondary,L"left",false},{primary,L"main",true}},L"") == primary &&
          chooseDisplay({},L"main") == nullptr, "first run primary and unavailable display are explicit");
    check(chooseDisplay({{secondary,L"left",false},{primary,L"main",true}},L"left") == secondary,
          "reconnected saved secondary is restored");
    for (const POINT origin : {POINT{-1920,0}, POINT{0,-1440}, POINT{2560,80}}) {
        SetWindowPos(pet, nullptr, origin.x, origin.y, 1920, 1040, SWP_NOACTIVATE | SWP_NOZORDER);
        POINT point{origin.x + 120, origin.y + 90};
        check(ScreenToClient(pet,&point) && point.x == 120 && point.y == 90,
              "native signed monitor origin converts screen to client coordinates");
    }
    ready = true;
    hit = true;
    cursorKind = 2;
    sequence = 20;
    GetCursorPos(&lastPoint);
    ScreenToClient(pet, &lastPoint);
    const POINT stable = lastPoint;
    petProc(pet, WM_MOUSELEAVE, 0, 0);
    check(hit && cursorKind == 2 && sequence == 20 && !sent &&
          lastPoint.x == stable.x && lastPoint.y == stable.y,
          "leave does not revoke a stationary logical hit or resend input");
    sequence = 40;
    down = true;
    hit = true;
    cursorKind = 2;
    receive(L"hit 40 0");
    check(hit && cursorKind == 2, "zero hit does not clear the active press cursor");
    hit = true;
    cursorKind = 2;
    receive(L"hit 39 1");
    check(hit && cursorKind == 2 && sequence == 40, "stale hit does not replace active press state");
    down = false;
    receive(L"hit 40 0");
    check(!hit && cursorKind == 0 &&
          (GetWindowLongPtrW(pet, GWL_EXSTYLE) & WS_EX_TRANSPARENT),
          "latest zero hit after release restores pass-through");
    check(ownsPointerWindow(pet) && ownsPointerWindow(child) &&
          !ownsPointerWindow(unrelated) && !ownsPointerWindow(nullptr),
          "pointer ownership accepts descendants but not unrelated windows");
    DestroyWindow(unrelated);
    DestroyWindow(pet);
    return failures ? 1 : 0;
}
