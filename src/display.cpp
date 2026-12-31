// Window: the game knows full screen and a window with a frame, reads "r_fullscreen" only when it starts, and shrinks a window as big as the screen until frame
// and taskbar fit beside it (2560 x 1440 became 2544 x 1353). Here such a window has no frame and covers the screen, and Alt+Enter and the menu switch while the
// game runs.
// Mouse: the game takes the movement from DirectInput, which is raw (no pointer speed, no acceleration from Windows). But its buffer holds 256 changes, 16 ms of
// a mouse that reports 8000 times a second, and what does not fit is lost. Then it holds back a tenth of every movement for the next frame, and above the
// middle of the sensitivity slider it blends in an acceleration curve.
#include "display.h"

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <d3d11.h>
#include <dinput.h>
#include <algorithm>
#include <atomic>
#include <cmath>

#include "MinHook.h"
#include "engine.h"
#include "logger.h"

namespace metro_coop {

// RVAs in metro.exe (FINDINGS 8.5)
constexpr uintptr_t kWindow = 0xFBDF30;       // the window: size +0 and +8, HWND +0x58, see size_hook
constexpr uintptr_t kWindowed = 0xFBDF55;     // byte
constexpr uintptr_t kChain = 0xF4C760;        // IDXGISwapChain*
constexpr uintptr_t kWanted = 0xFD6D40;       // int[2]: "r_res_hor" and "r_res_vert"
constexpr uintptr_t kFov = 0xF3E4EC;          // float, "r_base_fov": up and down, in degrees, at most 90
constexpr uintptr_t kTakeSettings = 0xEF710;  // uint32 (renderer): a reset takes over the settings; not 0 = the swap chain is made anew
constexpr uintptr_t kPickMode = 0x827B10;     // uint64 (device, DXGI_MODE_DESC*): size and refresh rate for a new swap chain
constexpr uintptr_t kSizeWindow = 0x6BFCD4;   // uint64 (window, width, height): makes it fit the new swap chain
constexpr uintptr_t kWndProc = 0x753890;
constexpr uintptr_t kReadMouse = 0x9496D0;    // uint64 (input): gives what the mouse did since the last call to the receiver on top
constexpr uintptr_t kLook = 0x275010;         // uint8 (receiver, x, y, wheel): turns the view
constexpr uintptr_t kInertia = 0xF2EB90;      // float, "mouse_inertion": so much of a movement is done at once, .9
constexpr uintptr_t kCurve = 0xF2EF20;        // int, "mouse_curve_num": 0 to 3 = an acceleration curve, 4 = none

constexpr double kDegree = 3.14159265358979 / 180;

static uint8_t* const g_exe = (uint8_t*)GetModuleHandleA(nullptr);
template <class T> static T& at(void* base, uintptr_t offset) { return *(T*)((uint8_t*)base + offset); }
static HWND window() { return at<HWND>(g_exe, kWindow + 0x58); }
static LONG wide(const RECT& r) { return r.right - r.left; }
static LONG high(const RECT& r) { return r.bottom - r.top; }

static MONITORINFOEXA screen() {  // the one that the window is on, or was on before it was minimized: until it is back it stands at -32000, -32000
    static HMONITOR last = nullptr;
    RECT r = {};
    GetWindowRect(window(), &r);
    if (r.left != -32000) last = MonitorFromWindow(window(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXA m = {};
    m.cbSize = sizeof(m);
    if (!GetMonitorInfoA(last, &m)) GetMonitorInfoA(MonitorFromPoint({}, MONITOR_DEFAULTTOPRIMARY), &m);
    return m;
}
// No frame, the whole screen. In full screen as well: DXGI picks the screen by the place of the window, and gives it that place back when it leaves full screen
static void cover(const RECT& r) {
    const bool full = !at<uint8_t>(g_exe, kWindowed);
    if (IsIconic(window())) return;
    SetWindowLongA(window(), GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(window(), HWND_NOTOPMOST, r.left, r.top, wide(r), high(r), SWP_FRAMECHANGED | SWP_NOCOPYBITS | SWP_SHOWWINDOW | (full ? SWP_NOZORDER | SWP_NOACTIVATE : 0));
}
static bool fills(const MONITORINFOEXA& m, int w, int h) { return w >= wide(m.rcMonitor) && h >= high(m.rcMonitor); }

// Not what "r_fullscreen" says: where the system refuses full screen (another window is in front while the game starts), the engine goes on in a window.
Display display_mode() {
    if (!at<uint8_t>(g_exe, kWindowed)) return Display::Fullscreen;
    const int* size = &at<int>(g_exe, kWanted);
    return fills(screen(), size[0], size[1]) ? Display::Borderless : Display::Window;
}

static std::atomic<Display> g_covers{Display::Borderless};  // what Alt+Enter goes back to from a window
static std::atomic<int> g_windowed_next{-1};                // for the next reset: 1 a window, 0 full screen, -1 as it is
void display_set(Display want) {
    static SIZE window_size = {}, full_size = {};  // what each had last
    const Display now = display_mode();
    if (now == want) return;
    const int* size = &at<int>(g_exe, kWanted);
    if (now == Display::Window) window_size = {size[0], size[1]};
    else g_covers = now;
    if (now == Display::Fullscreen) full_size = {size[0], size[1]};
    DEVMODEA desktop = {};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsA(screen().szDevice, ENUM_REGISTRY_SETTINGS, &desktop);  // full screen may have another size right now
    SIZE s = {(LONG)desktop.dmPelsWidth, (LONG)desktop.dmPelsHeight};
    if (want == Display::Window) s = window_size.cx ? window_size : s.cx > 1600 ? SIZE{1600, 900} : SIZE{1280, 720};
    else if (want == Display::Fullscreen && full_size.cx) s = full_size;
    g_windowed_next = want != Display::Fullscreen;
    LOG_INFO("display: from " + std::to_string((int)now) + " to " + std::to_string((int)want) + ", " + std::to_string(s.cx) + " x " + std::to_string(s.cy));
    for (const std::string& c : {std::string("r_enable_res_change 1"), std::string("r_fullscreen ") + (want == Display::Fullscreen ? "on" : "off"),
                                 "r_res_hor " + std::to_string(s.cx), "r_res_vert " + std::to_string(s.cy), std::string("r_reset"), std::string("config_save")})
        engine_exec(c);
}

static uint32_t(__fastcall* g_take_settings_orig)(uint8_t*) = nullptr;
static uint32_t __fastcall take_settings_hook(uint8_t* renderer) {  // render thread
    const int want = g_windowed_next.exchange(-1);
    uint8_t& windowed = at<uint8_t>(g_exe, kWindowed);
    const bool turns = want >= 0 && windowed != want;
    if (turns) windowed = (uint8_t)want;
    // A chain that is released in full screen crashes the engine, and it looks only at its own flag
    BOOL full = FALSE;
    if (auto* chain = at<IDXGISwapChain*>(g_exe, kChain); chain && windowed && SUCCEEDED(chain->GetFullscreenState(&full, nullptr)) && full) chain->SetFullscreenState(FALSE, nullptr);
    const uint32_t result = g_take_settings_orig(renderer);
    return turns ? 1 : result;
}

static uint64_t(__fastcall* g_pick_mode_orig)(uint8_t*, DXGI_MODE_DESC*) = nullptr;
static uint64_t __fastcall pick_mode_hook(uint8_t* device, DXGI_MODE_DESC* mode) {
    const uint64_t result = g_pick_mode_orig(device, mode);
    const int* size = &at<int>(g_exe, kWanted);
    if (!at<uint8_t>(g_exe, kWindowed)) {
        cover(screen().rcMonitor);
        // with v-sync the engine asks for 60 Hz, whatever the screen can do. None = that of the desktop
        DXGI_MODE_DESC any = *mode;
        any.RefreshRate = {};
        if (auto* out = at<IDXGIOutput*>(device, 0x360)) out->FindClosestMatchingMode(&any, mode, nullptr);
    } else if (const auto m = screen(); fills(m, size[0], size[1])) mode->Width = wide(m.rcMonitor), mode->Height = high(m.rcMonitor);
    return result;
}

static void own_alt_enter() {  // DXGI's Alt+Enter only turns the swap chain over, before the key comes to the window. DXGI_MWA_NO_ALT_ENTER alone does not stop it (verified)
    IDXGIFactory* f = nullptr;
    auto* chain = at<IDXGISwapChain*>(g_exe, kChain);
    if (!chain || FAILED(chain->GetParent(__uuidof(IDXGIFactory), (void**)&f))) return;
    if (FAILED(f->MakeWindowAssociation(window(), DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER))) LOG_WARN("display: Alt+Enter stays with DXGI");
    f->Release();
}

static uint64_t(__fastcall* g_size_orig)(uint8_t*, uint32_t, uint32_t) = nullptr;
static uint64_t __fastcall size_hook(uint8_t* w, uint32_t width, uint32_t height) {
    const HWND h = window();
    if (at<uint8_t>(g_exe, kWindowed) && IsIconic(h)) ShowWindow(h, SW_SHOWNOACTIVATE);  // the inside of a minimized window is 0 x 0, and a picture of that size crashes the engine
    const MONITORINFOEXA m = screen();
    static bool placed = false;
    const bool framed = (GetWindowLongA(h, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    RECT was = {};
    GetWindowRect(h, &was);
    own_alt_enter();
    if (at<uint8_t>(g_exe, kWindowed) && fills(m, width, height)) {
        cover(m.rcMonitor);
        at<uint32_t>(w, 0) = at<uint32_t>(w, 8) = width;
        at<uint32_t>(w, 4) = at<uint32_t>(w, 0xC) = height;
        at<uint8_t>(w, 0x27) = width >= height * 3;
        at<float>(w, 0x1C) = (float)width / height;  // the shape of the picture and, below, of a pixel
        at<float>(w, 0x20) = 1;
        at<LONG>(w, 0x28) = GetWindowLongA(h, GWL_STYLE);
        GetWindowRect(h, &at<RECT>(w, 0x34));
        GetClientRect(h, &at<RECT>(w, 0x44));
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
        LOG_INFO("display: borderless, " + std::to_string(width) + " x " + std::to_string(height));
        return width;
    }
    const uint64_t result = g_size_orig(w, width, height);
    if (at<uint8_t>(g_exe, kWindowed)) {  // the engine puts it into the corner of the first screen, every time
        RECT& r = at<RECT>(w, 0x34);
        const RECT& room = m.rcWork;
        const LONG x = placed && framed ? was.left : (room.left + room.right - wide(r)) / 2, y = placed && framed ? was.top : (room.top + room.bottom - high(r)) / 2;
        SetWindowPos(h, HWND_NOTOPMOST, (std::max)(room.left, (std::min)(x, room.right - wide(r))), (std::max)(room.top, (std::min)(y, room.bottom - high(r))), 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        GetWindowRect(h, &r);
        placed = true;
    }
    LOG_INFO(std::string("display: ") + (at<uint8_t>(g_exe, kWindowed) ? "window, " : "full screen, ") + std::to_string(width) + " x " + std::to_string(height));
    return result;
}

static WNDPROC g_wndproc_orig = nullptr;
static std::atomic<bool> g_caps{false};
bool caps_lock() { return g_caps; }
static LRESULT CALLBACK wndproc_hook(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SETFOCUS) g_caps = GetKeyState(VK_CAPITAL) & 1;
    // The engine goes back into full screen as soon as it hears of it, and with the window still at -32000, -32000 that was the leftmost screen (verified)
    if ((msg == WM_ACTIVATEAPP || msg == WM_ACTIVATE) && LOWORD(w) && !at<uint8_t>(g_exe, kWindowed)) cover(screen().rcMonitor);
    // Alt pressed alone (half an Alt-Tab, push-to-talk) opens the window's own menu, and the game stood still until it was closed (verified).
    if (msg == WM_SYSCOMMAND && (w & 0xFFF0) == SC_KEYMENU) return 0;
    if ((msg == WM_SYSKEYDOWN || msg == WM_SYSCHAR) && w == VK_RETURN) {  // Alt+Enter; the character would only beep
        if (msg == WM_SYSKEYDOWN && !(l & 1 << 30)) display_set(display_mode() == Display::Window ? g_covers.load() : Display::Window);
        return 0;
    }
    return g_wndproc_orig(h, msg, w, l);
}

// The game's options leave it out, only user.cfg has it.
int fov() { return (int)std::lround(std::atan(std::tan(at<float>(g_exe, kFov) * kDegree / 2) * 16 / 9) * 2 / kDegree); }
void fov_set(int degrees) {
    engine_exec("r_base_fov " + std::to_string(std::atan(std::tan(degrees * kDegree / 2) * 9 / 16) * 2 / kDegree));
    engine_exec("config_save");
}

static std::atomic<bool> g_raw{true};
static std::string g_ini;
bool raw_mouse() { return g_raw; }
static void raw_mouse_apply(bool on) {
    g_raw = on;
    at<float>(g_exe, kInertia) = on ? 1.f : .9f;  // a new player starts with it, look_hook gives it to the present one
}
void raw_mouse_set(bool on) {
    raw_mouse_apply(on);
    WritePrivateProfileStringA("coop", "raw_mouse", on ? "true" : "false", g_ini.c_str());
}

static uint64_t(__fastcall* g_read_mouse_orig)(uint8_t*) = nullptr;
static uint64_t __fastcall read_mouse_hook(uint8_t* input) {
    static IDirectInputDevice8A* grown = nullptr;
    auto* mouse = at<IDirectInputDevice8A*>(input, 0x638);
    if (mouse && mouse != grown) {
        DIPROPDWORD room = {{sizeof(DIPROPDWORD), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, 8192};
        mouse->Unacquire();  // the engine takes it again when it reads
        if (FAILED(mouse->SetProperty(DIPROP_BUFFERSIZE, &room.diph))) LOG_WARN("display: the mouse keeps its small buffer");
        grown = mouse;
        // The engine opens the keyboard with DISCL_NOWINKEY, and with it no hotkey of any other program works while the game is in front (verified)
        if (auto* keys = at<IDirectInputDevice8A*>(input, 0x630)) {
            keys->Unacquire();
            if (FAILED(keys->SetCooperativeLevel(at<HWND>(input, 8), DISCL_FOREGROUND | DISCL_NONEXCLUSIVE))) LOG_WARN("display: the keyboard keeps other programs' hotkeys");
        }
    }
    uint64_t result = g_read_mouse_orig(input);
    for (int i = 0; mouse && i < 32; ++i) {  // 256 changes at a time
        DWORD left = INFINITE;
        if (FAILED(mouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &left, DIGDD_PEEK)) || !left) break;
        result = g_read_mouse_orig(input);
    }
    return result;
}

static uint8_t(__fastcall* g_look_orig)(uint8_t*, float, float, int) = nullptr;
static uint8_t __fastcall look_hook(uint8_t* receiver, float x, float y, int wheel) {
    float &now = at<float>(receiver, 0x1714 - 0xE20), &next = at<float>(receiver, 0x1718 - 0xE20);  // the player's own "mouse_inertion"; drunk or hurt it is another one
    if (const float want = at<float>(g_exe, kInertia); next != want && (next == 1 || next == .9f)) now = next = want;
    if (!g_raw) return g_look_orig(receiver, x, y, wheel);
    int& curve = at<int>(g_exe, kCurve);
    const int kept = curve;  // user.cfg keeps the player's
    curve = 4;
    const uint8_t result = g_look_orig(receiver, x, y, wheel);
    curve = kept;
    return result;
}

void display_init(const std::string& ini) {
    static std::atomic<bool> done{false};
    if (done.exchange(true)) return;
    g_ini = ini;
    char raw[8] = {};
    GetPrivateProfileStringA("coop", "raw_mouse", "true", raw, sizeof(raw), ini.c_str());
    raw_mouse_apply(_stricmp(raw, "false") != 0);
    MH_Initialize();
    struct { uintptr_t rva; void* hook; void** orig; } hooks[] = {
        {kTakeSettings, (void*)&take_settings_hook, (void**)&g_take_settings_orig},
        {kPickMode, (void*)&pick_mode_hook, (void**)&g_pick_mode_orig},
        {kSizeWindow, (void*)&size_hook, (void**)&g_size_orig},
        {kWndProc, (void*)&wndproc_hook, (void**)&g_wndproc_orig},
        {kReadMouse, (void*)&read_mouse_hook, (void**)&g_read_mouse_orig},
        {kLook, (void*)&look_hook, (void**)&g_look_orig},
    };
    for (auto& h : hooks)
        if (MH_CreateHook(g_exe + h.rva, h.hook, h.orig) != MH_OK || MH_EnableHook(g_exe + h.rva) != MH_OK) {
            LOG_ERROR("display: hook failed at " + std::to_string(h.rva));
            return;
        }
    own_alt_enter();  // it has a picture already
    if (at<void*>(g_exe, kChain) && display_mode() == Display::Borderless) engine_exec("r_reset");
}

}  // namespace metro_coop
