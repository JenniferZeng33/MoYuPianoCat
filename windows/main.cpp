#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <WebView2.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "keys.h"
#include "settings.h"
#include "test-profile.h"
#include "displays.h"
#include "typing.h"

using Microsoft::WRL::ComPtr;
using std::wstring;
using std::to_wstring;
constexpr wchar_t title[] = L"摸鱼弹琴猫";
constexpr wchar_t page[] = L"https://moyucat.invalid/Desktop.html";
constexpr UINT trayMsg = WM_APP + 1, menuMsg = WM_APP + 2, errorMsg = WM_APP + 3,
               resizeMsg = WM_APP + 4, warnMsg = WM_APP + 5,
               fieldMsg = WM_APP + 6, typingErrorMsg = WM_APP + 7;
enum Command { Practice = 1, Home, Quit, AutoStart, CrossApp };
enum Warning : WPARAM { SaveFailed, InvalidPetState, InvalidPianoSetting, PianoStartFailed };
constexpr UINT pollTimer = 1, loadTimer = 2;
HWND pet, practice;
HINSTANCE instance;
HICON catIcon;
UINT taskbarCreated;
wstring settingsPath, artPath, errorText, displayName, executable;
wstring temporaryToken;
PetSettings petSettings;
bool ready, down, hit, menuOpen, waitingForMenu, exiting;
int sizePercent = 80, cursorKind;
HCURSOR cursors[3]{};
unsigned sequence;
POINT lastPoint{LONG_MIN, LONG_MIN}, menuPoint;
ComPtr<IDCompositionDesktopDevice> device;
ComPtr<IDCompositionTarget> target;
ComPtr<IDCompositionVisual2> root, surface;
ComPtr<ICoreWebView2CompositionController> composition;
ComPtr<ICoreWebView2Controller3> controller;
ComPtr<ICoreWebView2_3> web;
HRGN silhouette;
std::vector<RECT> spans;
TypingMonitor typing;

void fail(wstring message, HRESULT code = S_OK) {
    if (exiting || !errorText.empty()) return;
    if (FAILED(code)) {
        wchar_t detail[32];
        swprintf(detail, 32, L" (0x%08lX)", static_cast<unsigned long>(code));
        message += detail;
    }
    errorText = message;
    PostMessageW(pet, errorMsg, 0, 0);
}

void send(const wchar_t* action, int a = 0, int b = 0, unsigned id = 0, int kind = 0) {
    if (!ready || exiting) return;
#ifdef MOYUCAT_INPUT_TEST
    extern void inputTestSend(const wchar_t*, int, int, unsigned, int);
    inputTestSend(action, a, b, id, kind);
    return;
#endif
    wchar_t json[128];
    swprintf(json, 128, L"[\"%ls\",%d,%d,%u,%d]", action, a, b, id, kind);
    HRESULT hr = web->PostWebMessageAsJson(json);
    if (FAILED(hr)) fail(L"无法连接本地画面。", hr);
}

// Window regions handle cross-process pass-through, including while WebView2
// is busy. The pointer result further excludes guide text and control gaps.
void restoreCursor() {
    CURSORINFO info{};
    info.cbSize = sizeof(info);
    if (GetCursorInfo(&info) && info.hCursor &&
        (info.hCursor == cursors[1] || info.hCursor == cursors[2]))
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
}

bool ownsPointerWindow(HWND window) {
    return window && (window == pet || IsChild(pet, window));
}

void showCursor() {
    if (!cursorKind || menuOpen || !hit) { restoreCursor(); return; }
    POINT p;
    if (!GetCursorPos(&p) || (!ownsPointerWindow(WindowFromPoint(p)) && GetCapture() != pet)) {
        restoreCursor();
        return;
    }
    SetCursor(cursors[cursorKind]);
}

bool loadCursor(int kind, int w, int h, int x, int y, const wchar_t* encoded) {
    if (kind < 1 || kind > 2 || w < 1 || h < 1 || w > 256 || h > 256 ||
        x < 0 || x >= w || y < 0 || y >= h) return false;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    ICONINFO icon{};
    icon.xHotspot = x;
    icon.yHotspot = y;
    icon.hbmColor = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!icon.hbmColor) return false;
    DWORD bytes = DWORD(w*h*4);
    HCURSOR next = nullptr;
    if (CryptStringToBinaryW(encoded, 0, CRYPT_STRING_BASE64, static_cast<BYTE*>(bits),
                             &bytes, nullptr, nullptr) && bytes == DWORD(w*h*4)) {
        std::vector<BYTE> mask(((w+15)/16)*2*h, 0);
        icon.hbmMask = CreateBitmap(w, h, 1, 1, mask.data());
        if (icon.hbmMask) {
            next = CreateIconIndirect(&icon);
            DeleteObject(icon.hbmMask);
        }
    }
    DeleteObject(icon.hbmColor);
    if (!next) return false;
    if (cursors[kind]) {
        if (kind == cursorKind) restoreCursor();
        DestroyCursor(cursors[kind]);
    }
    cursors[kind] = next;
    if (kind == cursorKind) showCursor();
    return true;
}

void interactive(bool enable, int kind = 0) {
    cursorKind = enable ? kind : 0;
    if (!cursorKind) restoreCursor();
    if (hit == enable) return;
    hit = enable;
    LONG_PTR style = GetWindowLongPtrW(pet, GWL_EXSTYLE);
    SetWindowLongPtrW(pet, GWL_EXSTYLE, hit ? style & ~WS_EX_TRANSPARENT : style | WS_EX_TRANSPARENT);
    SetWindowPos(pet, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
}

void invalidatePointer() {
    ++sequence;
    lastPoint = {LONG_MIN, LONG_MIN};
    interactive(false);
}

void pointer(int kind, POINT p) {
    if (!ready || menuOpen || waitingForMenu) return;
    if (!kind && p.x == lastPoint.x && p.y == lastPoint.y) return;
    if (!down && (std::abs(double(p.x) - lastPoint.x) > 24 ||
                  std::abs(double(p.y) - lastPoint.y) > 24)) interactive(false);
    lastPoint = p;
    send(L"pointer", p.x, p.y, ++sequence, kind);
}

void cancelDrag() {
    if (!down) return;
    down = false;
    if (GetCapture() == pet) ReleaseCapture();
    send(L"cancel");
    invalidatePointer();
}

void releaseAt(POINT p) {
    if (!down) return;
    down = false;
    if (GetCapture() == pet) ReleaseCapture();
    pointer(2, p);
}

void poll() {
    if (!ready || menuOpen || waitingForMenu) return;
    POINT p;
    if (!GetCursorPos(&p) || !ScreenToClient(pet, &p)) {
        cancelDrag();
        if (hit) invalidatePointer();
        return;
    }
    // Background windows can lose mouse-up outside their region. Only check
    // the physical primary mouse button, and only during our own drag.
    if (down && !(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) {
        releaseAt(p);
        return;
    }
    if (cursorKind && p.x == lastPoint.x && p.y == lastPoint.y) showCursor();
    pointer(0, p);
}

bool addRect(HRGN region, RECT r) {
    HRGN part = CreateRectRgnIndirect(&r);
    if (!part) return false;
    bool ok = CombineRgn(region, region, part, RGN_OR) != ERROR;
    DeleteObject(part);
    return ok;
}

bool placeWindow(const int* p) {
    const int scale = p[0];
    if (scale < 500 || scale > 8000) return false;
    if (!spans.empty()) {
        if (silhouette) DeleteObject(silhouette);
        silhouette = CreateRectRgn(0, 0, 0, 0);
        if (!silhouette) return false;
        for (auto r : spans) {
            // Leave room for subpixel edges and the moving waterline.
            if (!addRect(silhouette, {r.left * scale / 1000 - 2, r.top * scale / 1000 - 2,
                (r.right * scale + 999) / 1000 + 2, (r.bottom * scale + 999) / 1000 + 2})) return false;
        }
        spans.clear();
    }
    if (!silhouette) return false;
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (!region) return false;
    bool ok = CombineRgn(region, silhouette, nullptr, RGN_COPY) != ERROR &&
              OffsetRgn(region, p[1], p[2]) != ERROR;
    for (int i = 3; ok && i < 11; i += 4) {
        if (p[i] < p[i+2] && p[i+1] < p[i+3])
            ok = addRect(region, {p[i]-2, p[i+1]-2, p[i+2]+2, p[i+3]+2});
    }
    if (ok && SetWindowRgn(pet, region, TRUE)) return true; // Windows takes ownership.
    DeleteObject(region);
    return false;
}

bool readNumber(const wchar_t*& s, int& n) {
    wchar_t* end;
    long v = wcstol(s, &end, 10);
    if (s == end || v < -100000 || v > 100000) return false;
    s = end;
    n = int(v);
    return true;
}

bool shouldStartPiano() {
    wchar_t saved[4]{};
    SetLastError(ERROR_SUCCESS);
    GetPrivateProfileStringW(L"Pet", L"CrossAppPiano", L"1", saved, ARRAYSIZE(saved), settingsPath.c_str());
    const DWORD error = GetLastError();
    if (!wcscmp(saved, L"0")) return false;
    if (!wcscmp(saved, L"1") && (error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND)) return true;
    PostMessageW(pet, warnMsg, InvalidPianoSetting, 0);
    return false;
}

bool setCrossAppPiano(bool on) {
    if (!on) typing.stop();
    else if (!typing.start(pet, fieldMsg, typingErrorMsg)) {
        PostMessageW(pet, warnMsg, PianoStartFailed, 0);
        return false;
    }
    send(L"typing", on);
    return true;
}

void playTyping() {
    typing.drain([](int anchor, int cap) { send(L"typed", anchor, cap); }, [] { send(L"typedStop"); });
}

bool receive(const wchar_t* s) {
    if (!wcsncmp(s, L"cursor ", 7)) {
        s += 7;
        int n[5];
        for (int& v : n) if (!readNumber(s, v)) return false;
        return *s == L' ' && loadCursor(n[0], n[1], n[2], n[3], n[4], s+1);
    }
    if (!wcsncmp(s, L"save ", 5)) {
        s += 5;
        if (wcslen(s) >= 240 || !petSettings.read(s)) return false;
        if (!WritePrivateProfileStringW(L"Pet", L"State", s, settingsPath.c_str()) ||
            !WritePrivateProfileStringW(L"Pet", L"Display", displayName.c_str(), settingsPath.c_str()))
            PostMessageW(pet, warnMsg, SaveFailed, 0);
        return true;
    }
    if (!wcsncmp(s, L"mask ", 5)) {
        s += 5;
        spans.clear();
        while (*s) {
            int y, start, end;
            if (!readNumber(s, y) || !readNumber(s, start) || !readNumber(s, end) ||
                y < 0 || y > 550 || start < 0 || start >= end || end > 720 ||
                spans.size() >= 10000) return false;
            spans.push_back({start, y, end, y + 2});
        }
        return !spans.empty();
    }
    if (!wcsncmp(s, L"place ", 6)) {
        s += 6;
        int p[11];
        for (int& v : p) if (!readNumber(s, v)) return false;
        return !*s && placeWindow(p);
    }
    if (!wcscmp(s, L"ready") && silhouette && cursors[1] && cursors[2]) {
        if (ready) return true;
        ready = true;
        KillTimer(pet, loadTimer);
        if (!SetTimer(pet, pollTimer, 16, nullptr)) return false;
        if (shouldStartPiano()) setCrossAppPiano(true);
        return true;
    }
    unsigned id;
    int a;
    if (swscanf(s, L"hit %u %d", &id, &a) == 2 && a >= 0 && a <= 2) {
        if (id == sequence && !menuOpen && !waitingForMenu) {
            if (!down || a) interactive(down || a, a);
            showCursor();
        }
        return true;
    }
    if (swscanf(s, L"menu %d", &a) == 1 && waitingForMenu) {
        waitingForMenu = false;
        if (a) PostMessageW(pet, menuMsg, 0, 0);
        else invalidatePointer();
        return true;
    }
    if (swscanf(s, L"size %d", &a) == 1 && validSize(a)) {
        sizePercent = a;
        if (!WritePrivateProfileStringW(L"Pet", L"Size", to_wstring(a).c_str(), settingsPath.c_str()))
            PostMessageW(pet, warnMsg, SaveFailed, 0);
        invalidatePointer();
        return true;
    }
    return false;
}

void fitWeb() {
    if (!controller) return;
    RECT r;
    if (!GetClientRect(pet, &r) || FAILED(controller->put_RasterizationScale(GetDpiForWindow(pet) / 96.0)) ||
        FAILED(controller->put_Bounds(r)) || FAILED(controller->NotifyParentWindowPositionChanged()) ||
        FAILED(device->Commit())) fail(L"无法匹配显示器的缩放设置。");
    invalidatePointer();
}

struct DisplayList {
    std::vector<DisplayChoice> values;
    bool failed = false;
};
BOOL CALLBACK collectDisplay(HMONITOR monitor, HDC, LPRECT, LPARAM result) {
    auto& list = *reinterpret_cast<DisplayList*>(result);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) { list.failed = true; return FALSE; }
    list.values.push_back({monitor, info.szDevice, (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}

HMONITOR selectedDisplay() {
    DisplayList list;
    if (!EnumDisplayMonitors(nullptr, nullptr, collectDisplay, reinterpret_cast<LPARAM>(&list)) ||
        list.failed || list.values.empty()) {
        fail(L"无法读取当前显示器列表。");
        return nullptr;
    }
    return chooseDisplay(list.values, displayName);
}

void fitDisplay(HMONITOR monitor, bool resetPosition = false) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) { fail(L"无法读取当前显示器。"); return; }
    displayName = info.szDevice;
    const RECT& r = info.rcWork;
    cancelDrag();
    if (!SetWindowPos(pet, HWND_TOPMOST, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_NOACTIVATE)) {
        fail(L"无法定位桌宠窗口。"); return;
    }
    fitWeb();
    send(resetPosition ? L"home" : L"resize");
}

wstring bridge() {
    HRSRC file = FindResourceW(instance, MAKEINTRESOURCEW(201), RT_RCDATA);
    if (!file) return {};
    auto bytes = static_cast<const char*>(LockResource(LoadResource(instance, file)));
    int length = int(SizeofResource(instance, file));
    if (!bytes || !length) return {};
    wstring script(length, 0);
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, length, script.data(), length);
    if (!count) return {};
    script.resize(count);
    return wstring(L"if(window===top && location.href==='") + page + L"'){\n" +
           petSettings.initial(sizePercent) + script + L"\n}";
}

// A single STA and one callback object for the lifetime of the desktop window.
struct Events final : ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler,
        ICoreWebView2NavigationStartingEventHandler, ICoreWebView2NavigationCompletedEventHandler,
        ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2ProcessFailedEventHandler,
        ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler {
    ULONG refs = 1;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
#define INTERFACE_FOR(type) if (iid == IID_##type) *object = static_cast<type*>(this)
        if (iid == IID_IUnknown)
            *object = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
        INTERFACE_FOR(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler);
        INTERFACE_FOR(ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler);
        INTERFACE_FOR(ICoreWebView2NavigationStartingEventHandler);
        INTERFACE_FOR(ICoreWebView2NavigationCompletedEventHandler);
        INTERFACE_FOR(ICoreWebView2WebMessageReceivedEventHandler);
        INTERFACE_FOR(ICoreWebView2ProcessFailedEventHandler);
        INTERFACE_FOR(ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler);
#undef INTERFACE_FOR
        if (!*object) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        if (exiting) return S_OK;
        ComPtr<ICoreWebView2Environment3> env3;
        if (FAILED(hr) || !env || FAILED(hr = env->QueryInterface(IID_ICoreWebView2Environment3,
                reinterpret_cast<void**>(env3.GetAddressOf()))) ||
            FAILED(hr = env3->CreateCoreWebView2CompositionController(pet, this)))
            fail(L"无法创建 WebView2 环境。请确认已具备新版 Microsoft Edge WebView2 Runtime。", hr);
        return S_OK;
    }

    HRESULT configure(ICoreWebView2CompositionController* view) {
#define CHECK(call) do { HRESULT result = (call); if (FAILED(result)) return result; } while (0)
        composition = view;
        CHECK(view->QueryInterface(IID_ICoreWebView2Controller3,
                                   reinterpret_cast<void**>(controller.GetAddressOf())));
        CHECK(controller->put_DefaultBackgroundColor({0, 0, 0, 0}));
        CHECK(controller->put_ShouldDetectMonitorScaleChanges(FALSE));
        CHECK(controller->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS));
        CHECK(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&device)));
        CHECK(device->CreateTargetForHwnd(pet, TRUE, &target));
        CHECK(device->CreateVisual(&root));
        CHECK(device->CreateVisual(&surface));
        CHECK(target->SetRoot(root.Get()));
        CHECK(root->AddVisual(surface.Get(), TRUE, nullptr));
        CHECK(composition->put_RootVisualTarget(surface.Get()));
        fitWeb();
        CHECK(controller->put_IsVisible(TRUE));
        CHECK(device->Commit());

        ComPtr<ICoreWebView2> base;
        CHECK(controller->get_CoreWebView2(&base));
        CHECK(base->QueryInterface(IID_ICoreWebView2_3, reinterpret_cast<void**>(web.GetAddressOf())));
        ComPtr<ICoreWebView2Settings> prefs;
        CHECK(web->get_Settings(&prefs));
        CHECK(prefs->put_AreDevToolsEnabled(FALSE));
        CHECK(prefs->put_AreHostObjectsAllowed(FALSE));
        CHECK(prefs->put_AreDefaultContextMenusEnabled(FALSE));
        CHECK(prefs->put_AreDefaultScriptDialogsEnabled(FALSE));
        CHECK(prefs->put_IsZoomControlEnabled(FALSE));
        CHECK(prefs->put_IsStatusBarEnabled(FALSE));
        CHECK(prefs->put_IsWebMessageEnabled(TRUE));
        CHECK(web->SetVirtualHostNameToFolderMapping(L"moyucat.invalid", artPath.c_str(),
                                                     COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY));
        EventRegistrationToken token{};
        CHECK(web->add_NavigationStarting(this, &token));
        CHECK(web->add_NavigationCompleted(this, &token));
        CHECK(web->add_ProcessFailed(this, &token));
        CHECK(web->add_WebMessageReceived(this, &token));
        const wstring script = bridge();
        if (script.empty()) return E_FAIL;
        return web->AddScriptToExecuteOnDocumentCreated(script.c_str(), this);
#undef CHECK
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2CompositionController* view) override {
        if (exiting) return S_OK;
        if (FAILED(hr) || !view || FAILED(hr = configure(view)))
            fail(L"无法建立透明画面，请检查 WebView2 运行时与图形环境。", hr);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) override {
        LPWSTR uri = nullptr;
        if (FAILED(args->get_Uri(&uri)) || !uri || wcscmp(uri, page)) args->put_Cancel(TRUE);
        CoTaskMemFree(uri);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) override {
        if (exiting) return S_OK;
        BOOL ok = FALSE;
        if (FAILED(args->get_IsSuccess(&ok)) || !ok) fail(L"无法读取本地画面或 Windows 接口。");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR scriptId) override {
        if (exiting) return S_OK;
        if (FAILED(hr) || !scriptId || FAILED(hr = web->Navigate(page)))
            fail(L"Windows 画面接口初始化失败。", hr);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) override {
        fail(L"绘图进程已中断，请重新打开桌宠。");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (exiting) return S_OK;
        LPWSTR origin = nullptr, data = nullptr;
        if (FAILED(args->get_Source(&origin)) || !origin || wcscmp(origin, page) ||
            FAILED(args->TryGetWebMessageAsString(&data)) || !data || !receive(data))
            fail(L"本地插画、交互或透明区域加载失败。请确认已完整解压预览包。");
        CoTaskMemFree(origin);
        CoTaskMemFree(data);
        return S_OK;
    }
} events;

void paintPractice(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HBRUSH paper = CreateSolidBrush(RGB(250, 253, 254));
    FillRect(dc, &client, paper);
    DeleteObject(paper);
    const int dpi = GetDpiForWindow(hwnd);
    auto scale = [dpi](int n) { return MulDiv(n, dpi, 96); };
    SetBkMode(dc, TRANSPARENT);
    auto text = [&](int y, int height, COLORREF color, const wchar_t* value) {
        HFONT font = CreateFontW(-scale(height), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH, L"Microsoft YaHei UI");
        HGDIOBJ old = SelectObject(dc, font);
        SetTextColor(dc, color);
        RECT r{0, scale(y), client.right, scale(y + 28)};
        DrawTextW(dc, value, -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
    };
    const COLORREF blue = RGB(38, 95, 121);
    text(7, 16, blue, GetFocus() == hwnd ? L"按键弹琴  ·  键帽会短暂显示在猫爪上"
                                          : L"已暂停  ·  点此窗口继续练琴");
    const wchar_t* rows[] = {L"1234567890", L"QWERTYUIOP", L"ASDFGHJKL", L"ZXCVBNM"};
    HFONT font = CreateFontW(-scale(15), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ old = SelectObject(dc, font);
    HBRUSH leftKey = CreateSolidBrush(RGB(218, 239, 248)), rightKey = CreateSolidBrush(RGB(255, 234, 203));
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; rows[y][x]; ++x) {
            const int left = client.right/2 + scale((x-5)*36 + (y-1)*10);
            const int top = scale(43 + y*34);
            RECT key{left, top, left + scale(31), top + scale(28)};
            FillRect(dc, &key, x < 5 ? leftKey : rightKey);
            SetTextColor(dc, x < 5 ? blue : RGB(152, 76, 32));
            DrawTextW(dc, rows[y]+x, 1, &key, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        }
    }
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteObject(leftKey);
    DeleteObject(rightKey);
    text(179, 13, blue, L"蓝色左爪 · 橙色右爪 · 也可试空格、方向键和数字小键盘");
    text(206, 13, blue, L"键位对照 · 平时在其他应用里打字也会弹琴，Esc 关闭");
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK practiceProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: paintPractice(hwnd); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        send(L"practice", msg == WM_SETFOCUS ? 1 : 2);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
        if (GetForegroundWindow() != hwnd || GetFocus() != hwnd) break;
        if (wp == VK_ESCAPE && msg == WM_KEYDOWN) { DestroyWindow(hwnd); return 0; }
        if (wp == VK_PAUSE || wp == VK_SNAPSHOT) break;
        bool modified = (GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU) |
                         GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000;
        const unsigned functionNumber = wp >= VK_F1 && wp <= VK_F20 ? unsigned(wp-VK_F1+1) : 0;
        const auto key = pianoKey((lp >> 16) & 255, lp & (1 << 24), lp & (1 << 30),
                                  modified, true, functionNumber);
        if (key.anchor) send(L"key", key.anchor, key.cap);
        if (msg == WM_SYSKEYDOWN) break; // Keep Alt+F4 and system menus working.
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    case WM_DESTROY: practice = nullptr; send(L"practice", 0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void togglePractice() {
    if (practice) { DestroyWindow(practice); return; }
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const UINT dpi = GetDpiForWindow(pet);
    RECT box{0, 0, MulDiv(408, dpi, 96), MulDiv(246, dpi, 96)}, bounds;
    AdjustWindowRectExForDpi(&box, style, FALSE, 0, dpi);
    GetWindowRect(pet, &bounds);
    const int w = box.right-box.left, h = box.bottom-box.top;
    practice = CreateWindowExW(0, L"MoYuPractice", L"摸鱼弹琴猫 · 练琴窗", style,
        (bounds.left+bounds.right-w)/2, (bounds.top+bounds.bottom-h)/2, w, h,
        nullptr, nullptr, instance, nullptr);
    if (!practice) { fail(L"练琴窗创建失败。"); return; }
    ShowWindow(practice, SW_SHOWNORMAL);
    SetForegroundWindow(practice);
}

void tray(DWORD action) {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = pet;
    icon.uID = 1;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    icon.uCallbackMessage = trayMsg;
    icon.hIcon = catIcon;
    lstrcpynW(icon.szTip, L"摸鱼弹琴猫 · 点击打开菜单", ARRAYSIZE(icon.szTip));
    if (!Shell_NotifyIconW(action, &icon) && action == NIM_ADD) fail(L"无法创建托盘图标。请确认资源管理器正在运行。");
}

// Registration is the presence of our own per-user shortcut. OS policies can
// still suppress it. No registration is attempted on launch or from web content.
constexpr wchar_t linkDescription[] = L"摸鱼弹琴猫 · 用户登录时启动";
struct LoginLink {
    wstring path;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;

    Startup inspect() {
        PWSTR folder = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &folder))) return Startup::Unavailable;
        path = wstring(folder) + L"\\MoYuCat.lnk";
        CoTaskMemFree(folder);
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
            FAILED(link.As(&file))) return Startup::Unavailable;
        DWORD attr = GetFileAttributesW(path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES)
            return GetLastError() == ERROR_FILE_NOT_FOUND ? Startup::Off : Startup::Unavailable;
        wchar_t description[MAX_PATH]{}, destination[MAX_PATH]{}, args[MAX_PATH]{};
        if ((attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            FAILED(file->Load(path.c_str(), STGM_READ)) ||
            FAILED(link->GetDescription(description, MAX_PATH)) || wcscmp(description, linkDescription) ||
            FAILED(link->GetArguments(args, MAX_PATH)) || *args ||
            FAILED(link->GetPath(destination, MAX_PATH, nullptr, SLGP_RAWPATH)) || !*destination)
            return Startup::Unavailable;
        if (!_wcsicmp(destination, executable.c_str())) return Startup::Registered;
        const wchar_t* name = wcsrchr(destination, L'\\');
        return name && !_wcsicmp(name+1, L"MoYuCat.exe") ? Startup::PreviousCopy : Startup::Unavailable;
    }

    bool create() {
        if (executable.size() >= MAX_PATH || FAILED(link->SetPath(executable.c_str())) ||
            FAILED(link->SetDescription(linkDescription)) ||
            FAILED(link->SetWorkingDirectory(executable.substr(0, executable.rfind(L'\\')).c_str()))) return false;
        GUID id;
        wchar_t unique[40];
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, unique, ARRAYSIZE(unique))) return false;
        const auto local = settingsPath.substr(0, settingsPath.rfind(L'\\'));
        const wstring stage = local + L"\\" + unique + L".lnk";
        // Don't overwrite an unrelated shortcut if the folder changed while the menu was open.
        if (SUCCEEDED(file->Save(stage.c_str(), FALSE)) &&
            MoveFileExW(stage.c_str(), path.c_str(), MOVEFILE_COPY_ALLOWED))
            return true;
        DeleteFileW(stage.c_str());
        return false;
    }
};

void changeStartup(Startup shown) {
    if (!temporaryToken.empty()) {
        MessageBoxW(nullptr, L"临时测试实例不允许修改开机启动项。", title, MB_ICONINFORMATION);
        return;
    }
    const bool create = shown == Startup::Off;
    const wstring message = create
        ? L"在当前用户的 Windows 启动文件夹中添加快捷方式？\n下次登录时只打开桌宠，不会打开练琴窗。可随时从同一菜单取消。\n\n" + executable
        : shown == Startup::PreviousCopy
        ? L"移除旧版摸鱼弹琴猫的登录启动快捷方式？\n再次选择开机自动启动可改用当前版本。"
        : L"移除摸鱼弹琴猫的登录启动快捷方式？\n不影响当前运行。";
    const bool confirmed = MessageBoxW(nullptr, message.c_str(), title, MB_YESNO | MB_ICONQUESTION |
                                      MB_DEFBUTTON2 | MB_TOPMOST) == IDYES;
    LoginLink registration;
    const auto action = startupAction(shown, confirmed ? registration.inspect() : shown, confirmed);
    if (!confirmed) return;
    bool ok = false;
    if (action == StartupAction::Create) ok = registration.create();
    if (action == StartupAction::Remove) ok = DeleteFileW(registration.path.c_str());
    if (!ok || LoginLink{}.inspect() != (create ? Startup::Registered : Startup::Off))
        MessageBoxW(nullptr, L"无法确认启动项更改。请检查用户启动文件夹中的 MoYuCat.lnk 和 Windows 启动应用设置。",
                    title, MB_ICONWARNING | MB_TOPMOST);
}

void popup(POINT p) {
    if (menuOpen || down || exiting) return;
    menuOpen = true;
    invalidatePointer();
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    HMENU menu = CreatePopupMenu(), sizes = CreatePopupMenu();
    if (!menu || !sizes) {
        if (menu) DestroyMenu(menu);
        if (sizes) DestroyMenu(sizes);
        fail(L"无法创建菜单。");
        return;
    }
    const UINT state = MF_STRING | (ready ? MF_ENABLED : MF_GRAYED);
    if (!temporaryToken.empty() || !ready) {
        AppendMenuW(menu, MF_GRAYED, 0, !temporaryToken.empty() ? L"摸鱼弹琴猫 · 独立临时测试" :
                    L"摸鱼弹琴猫 · 加载中…");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(sizes, MF_STRING, 80, L"小　80%（默认）");
    AppendMenuW(sizes, MF_STRING, 100, L"中　100%");
    AppendMenuW(sizes, MF_STRING, 125, L"大　125%");
    CheckMenuRadioItem(sizes, 80, 125, sizePercent, MF_BYCOMMAND);
    AppendMenuW(menu, state | MF_POPUP, reinterpret_cast<UINT_PTR>(sizes), L"桌宠大小");
    AppendMenuW(menu, state, Practice, practice ? L"关闭练琴窗" : L"打开练琴窗");
    AppendMenuW(menu, state | (typing.active() ? MF_CHECKED : 0), CrossApp, L"跨应用打字弹琴");
    const Startup startup = temporaryToken.empty() ? LoginLink{}.inspect() : Startup::Unavailable;
    AppendMenuW(menu, state | (startup == Startup::Registered ? MF_CHECKED : 0) |
                (startup == Startup::Unavailable || !temporaryToken.empty() ? MF_GRAYED : 0), AutoStart,
                !temporaryToken.empty() ? L"开机自动启动（临时测试禁用）" :
                startup == Startup::Unavailable ? L"开机自动启动（不可用或快捷方式冲突）" :
                startup == Startup::PreviousCopy ? L"开机自动启动（移除旧版快捷方式）…" :
                startup == Startup::Registered ? L"开机自动启动（已添加快捷方式）…" : L"开机自动启动…");
    AppendMenuW(menu, state, Home, L"移到当前屏幕");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, Quit, L"退出摸鱼弹琴猫");
    // A tray popup needs a foreground owner to dismiss on outside clicks.
    // Don't activate the pet or leave focus on an invisible window.
    const HWND previous = GetForegroundWindow();
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", nullptr, WS_POPUP,
                                  p.x, p.y, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!owner) {
        DestroyMenu(menu);
        fail(L"无法显示设置菜单。");
        return;
    }
    SetForegroundWindow(owner);
    int choice = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                  p.x, p.y, owner, nullptr);
    if (GetForegroundWindow() == owner && previous && IsWindow(previous) && choice != Practice)
        SetForegroundWindow(previous);
    DestroyWindow(owner);
    DestroyMenu(menu);
    if (choice == Quit) PostMessageW(pet, WM_CLOSE, 0, 0);
    else if (choice == Practice) togglePractice();
    else if (choice == CrossApp) {
        const bool on = !typing.active();
        if (setCrossAppPiano(on) &&
            !WritePrivateProfileStringW(L"Pet", L"CrossAppPiano", on ? L"1" : L"0", settingsPath.c_str()))
            PostMessageW(pet, warnMsg, SaveFailed, 0);
    }
    else if (choice == AutoStart) changeStartup(startup);
    else if (choice == Home) fitDisplay(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), true);
    else if (validSize(choice)) send(L"size", choice);
    menuOpen = false;
    invalidatePointer();
}

LRESULT CALLBACK petProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated && taskbarCreated && !exiting) { tray(NIM_ADD); return 0; }
    const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: return down || (hit && !menuOpen) ? HTCLIENT : HTTRANSPARENT;
    case WM_SETCURSOR:
        showCursor();
        return TRUE;
    case WM_MOUSELEAVE:
        if (!down) poll();
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        if (wp == pollTimer) { typing.tick(); playTyping(); poll(); }
        if (wp == loadTimer && !ready) fail(L"桌宠加载超时。请检查 Microsoft Edge WebView2 Runtime 和 art 文件夹。");
        return 0;
    case WM_LBUTTONDOWN:
        if (ready && hit && !down && !menuOpen && !waitingForMenu) {
            down = true;
            SetCapture(hwnd);
            if (GetCapture() != hwnd) {
                down = false;
                fail(L"无法捕获本次鼠标操作。");
                return 0;
            }
            pointer(1, pt);
        }
        return 0;
    case WM_MOUSEMOVE: if (down || hit) pointer(0, pt); return 0;
    case WM_LBUTTONUP: releaseAt(pt); return 0;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED: cancelDrag(); break;
    case WM_RBUTTONUP:
        if (ready && hit && !down && !menuOpen && !waitingForMenu) {
            menuPoint = pt;
            ClientToScreen(hwnd, &menuPoint);
            waitingForMenu = true;
            invalidatePointer();
            send(L"context", pt.x, pt.y);
        }
        return 0;
    case trayMsg:
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP) {
            POINT p;
            if (GetCursorPos(&p)) popup(p);
        }
        return 0;
    case menuMsg: popup(menuPoint); return 0;
    case WM_INPUT:
        typing.input(reinterpret_cast<HRAWINPUT>(lp));
        playTyping();
        break; // DefWindowProc releases the input block.
    case fieldMsg:
        typing.answer(wp, lp);
        playTyping();
        return 0;
    case typingErrorMsg:
        typing.finish(); // Turning it on again must start a new check, never run without one.
        send(L"typing", 0);
        if (!exiting) MessageBoxW(nullptr, L"无法识别密码和验证码框，已关闭跨应用打字弹琴。练琴窗不受影响。",
                                 title, MB_ICONWARNING);
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
    case WM_SETTINGCHANGE:
        if (pet && (msg != WM_SETTINGCHANGE || wp == SPI_SETWORKAREA))
            PostMessageW(hwnd, resizeMsg, 0, 0);
        return 0;
    case resizeMsg: fitDisplay(selectedDisplay()); return 0;
    case warnMsg:
        MessageBoxW(hwnd, wp == PianoStartFailed ? L"无法开启跨应用打字弹琴，请稍后再试。" :
                    wp == InvalidPianoSetting ? L"无法读取跨应用打字弹琴设置，本次已关闭。可从菜单重新开启。" :
                    wp == InvalidPetState ? L"本地偏好数据无效，本次使用默认值。" :
                    L"本次调整已生效，但无法完整保存到本地用户文件夹。", title, MB_ICONWARNING);
        return 0;
    case errorMsg:
        typing.stop();
        exiting = true;
        ShowWindow(hwnd, SW_HIDE);
        MessageBoxW(nullptr, errorText.c_str(), title, MB_ICONERROR | MB_TOPMOST);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_CLOSE:
        typing.stop();
        exiting = true;
        invalidatePointer();
        for (auto& cursor : cursors) {
            if (cursor) DestroyCursor(cursor);
            cursor = nullptr;
        }
        KillTimer(hwnd, pollTimer);
        KillTimer(hwnd, loadTimer);
        if (practice) DestroyWindow(practice);
        tray(NIM_DELETE);
        if (composition) composition->put_RootVisualTarget(nullptr);
        if (controller) controller->Close();
        web.Reset(); controller.Reset(); composition.Reset();
        surface.Reset(); root.Reset(); target.Reset(); device.Reset();
        if (silhouette) DeleteObject(silhouette);
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: PostQuitMessage(errorText.empty() ? 0 : 1); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void start() {
    wchar_t filename[32768];
    const DWORD count = GetModuleFileNameW(nullptr, filename, ARRAYSIZE(filename));
    if (!count || count >= ARRAYSIZE(filename)) { fail(L"无法获取应用路径。"); return; }
    executable = filename;
    const wstring folder = executable.substr(0, executable.rfind(L'\\') + 1);
    artPath = folder + L"art";
    if (GetFileAttributesW((artPath + L"\\Desktop.html").c_str()) == INVALID_FILE_ATTRIBUTES) {
        fail(L"未找到 art\\Desktop.html。请先完整解压 Windows 预览包。"); return;
    }
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        fail(L"无法获取本地用户目录。"); return;
    }
    const wstring base = local;
    CoTaskMemFree(local);
    const wstring app = base + (temporaryToken.empty() ? L"\\MoYuCat" :
                                L"\\Temp\\MoYuCat-Test-" + temporaryToken);
    if (!temporaryToken.empty()) {
        const wstring parent = base + L"\\Temp";
        const DWORD parentAttributes = GetFileAttributesW(parent.c_str());
        if (parentAttributes == INVALID_FILE_ATTRIBUTES ||
            !(parentAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (parentAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            fail(L"临时测试目录不可用或含重解析路径。"); return;
        }
    }
    if (!CreateDirectoryW(app.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        fail(L"无法创建桌宠偏好目录。"); return;
    }
    settingsPath = app + L"\\settings.ini";
    if (!temporaryToken.empty()) {
        const DWORD attributes = GetFileAttributesW(app.c_str());
        const DWORD settings = GetFileAttributesW(settingsPath.c_str());
        const DWORD settingsError = settings == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
        const DWORD browser = GetFileAttributesW((app + L"\\WebView2").c_str());
        const DWORD browserError = browser == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            (settings == INVALID_FILE_ATTRIBUTES && settingsError != ERROR_FILE_NOT_FOUND) ||
            (browser == INVALID_FILE_ATTRIBUTES && browserError != ERROR_FILE_NOT_FOUND) ||
            (settings != INVALID_FILE_ATTRIBUTES &&
             (settings & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) ||
            (browser != INVALID_FILE_ATTRIBUTES &&
             (!(browser & FILE_ATTRIBUTE_DIRECTORY) || (browser & FILE_ATTRIBUTE_REPARSE_POINT)))) {
            fail(L"拒绝读取含重解析路径或无效文件的临时配置。"); return;
        }
    }
    sizePercent = restoredSize(GetPrivateProfileIntW(L"Pet", L"Size", 80, settingsPath.c_str()));
    wchar_t saved[256]{};
    if (GetPrivateProfileStringW(L"Pet", L"State", L"", saved, ARRAYSIZE(saved), settingsPath.c_str()) &&
        (wcslen(saved) >= 240 || !petSettings.read(saved))) PostMessageW(pet, warnMsg, InvalidPetState, 0);
    GetPrivateProfileStringW(L"Pet", L"Display", L"", saved, ARRAYSIZE(saved), settingsPath.c_str());
    displayName = saved;
    fitDisplay(selectedDisplay());

    auto loader = LoadLibraryExW((folder + L"WebView2Loader.dll").c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create = loader ? reinterpret_cast<decltype(&CreateCoreWebView2EnvironmentWithOptions)>(
        GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions")) : nullptr;
    if (!create) { fail(L"无法载入同目录的 x64 WebView2Loader.dll。请先完整解压。"); return; }
    // Process-local only. Mouse gestures are forwarded by our native window,
    // so Chromium cannot infer user activation from the app's menu click.
    if (!SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", L"--autoplay-policy=no-user-gesture-required") ||
        !SetEnvironmentVariableW(L"WEBVIEW2_DEFAULT_BACKGROUND_COLOR", L"00000000")) {
        fail(L"无法配置本次绘图和音频环境。"); return;
    }
    if (!SetTimer(pet, loadTimer, 25000, nullptr)) { fail(L"无法启动加载计时器。"); return; }
    HRESULT hr = create(nullptr, (app + L"\\WebView2").c_str(), nullptr, &events);
    if (FAILED(hr)) fail(L"需要 Microsoft Edge WebView2 Runtime。请确认电脑已具备该运行时。", hr);
}

int WINAPI wWinMain(HINSTANCE h, HINSTANCE, PWSTR, int) {
    instance = h;
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || (argc != 1 && (argc != 2 || !testProfileArgument(argv[1], temporaryToken)))) {
        if (argv) LocalFree(argv);
        MessageBoxW(nullptr, L"启动参数无效。临时测试仅接受32位小写十六进制标识，不接受目录路径。", title, MB_ICONERROR);
        return 1;
    }
    LocalFree(argv);
    const wstring mutexName = temporaryToken.empty() ? L"Local\\MoYuCat.Preview.1" :
                                                      L"Local\\MoYuCat.Test." + temporaryToken;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, mutex ? L"桌宠已在运行，请查看任务栏通知区域。" : L"无法创建运行实例。",
                    title, MB_ICONINFORMATION);
        if (mutex) CloseHandle(mutex);
        return mutex ? 0 : 1;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        MessageBoxW(nullptr, L"无法初始化 Windows COM。", title, MB_ICONERROR);
        CloseHandle(mutex);
        return 1;
    }
    catIcon = LoadIconW(h, MAKEINTRESOURCEW(101));
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{};
    wc.hInstance = h;
    wc.hIcon = catIcon;
    wc.lpszClassName = L"MoYuPractice";
    wc.lpfnWndProc = practiceProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    bool registered = RegisterClassW(&wc) != 0;
    wc.lpszClassName = L"MoYuOverlay";
    wc.lpfnWndProc = petProc;
    wc.hCursor = nullptr;
    if (registered && RegisterClassW(&wc)) {
        pet = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                              WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT,
                              wc.lpszClassName, title, WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, h, nullptr);
    }
    if (!pet) {
        MessageBoxW(nullptr, L"无法创建桌宠窗口。", title, MB_ICONERROR);
        CoUninitialize();
        CloseHandle(mutex);
        return 1;
    }
    HRGN initial = CreateRectRgn(0, 0, 1, 1);
    if (!initial || !SetWindowRgn(pet, initial, FALSE)) {
        if (initial) DeleteObject(initial);
        fail(L"无法设置鼠标穿透区域。");
    } else {
        SetWindowPos(pet, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        tray(NIM_ADD);
        start();
    }
    MSG msg{};
    int status;
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        // No WM_CHAR translation or text input is needed for the practice keys.
        if (msg.hwnd != practice) TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // A stuck provider in another app ends with this process; no keys arrive by now.
    typing.finish();
    CoUninitialize();
    CloseHandle(mutex);
    return status < 0 ? 1 : int(msg.wParam);
}
