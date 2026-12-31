// MetroCoopLauncher.exe, for tests: starts metro.exe (unpacked, without Steam's DRM) with the single-instance check patched, so
// that two copies can run on one PC, and injects the co-op DLL unless it is installed as dinput8.dll. Lives in
// <game dir>\metro_coop\ next to metro_coop.dll.
// Command line: --host | --join <address>  [--second]  [+<game option> ...]: host at the first level start, or join from the
// menu, without anybody doing anything; --second = second copy on one PC, uses UDP port 1001 unless the ini names one; what
// starts with "+" goes to the game, with all that follows. Exit code 0 = started.
#include <windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "inject.h"

namespace fs = std::filesystem;

static fs::path g_dir;  // folder of this exe

// metro.exe next to us or one folder up (the normal place: <game dir>\metro_coop\MetroCoopLauncher.exe)
static fs::path find_game() {
    for (fs::path p : {g_dir / L"metro.exe", g_dir.parent_path() / L"metro.exe"})
        if (fs::exists(p)) return p;
    return {};
}

// The mod uses fixed addresses of one metro.exe build; with any other the game would just crash.
static bool supported_game(const fs::path& exe) {
    static const char kSha256[] = "097df1a2be592e652e5f082bb7ecbcf4043d159034f65d2ec6ed34b7efb96f31";
    static const char kEpic[] = "506e96bef28d0f8f64e682ae0a7d64d8c7164e367154fc5ad4c8cc02871b8cf7";  // Epic Games and GOG have the same one, without DRM
    std::ifstream f(exe, std::ios::binary);
    std::vector<char> data{std::istreambuf_iterator<char>(f), {}};
    UCHAR h[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), h, 32)) return false;
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", h[i]);
    return !strcmp(hex, kSha256) || !strcmp(hex, kEpic);
}

// Hostname / IPv4[:port] characters only: the address ends up in the DLL's ';'-separated command list.
static bool valid_address(const std::wstring& a) {
    if (a.empty() || a.size() > 253) return false;
    for (wchar_t c : a)
        if (!iswalnum(c) && !wcschr(L".-:", c)) return false;
    return true;
}

// Returns an error message, or empty on success. mode: "host", "join" or "" (the player uses the in-game menu).
static std::wstring start(const std::wstring& mode, const std::wstring& address, bool second, const std::wstring& options) {
    fs::path exe = find_game(), dll = g_dir / L"metro_coop.dll", ini = g_dir / L"metro_coop.ini";
    if (exe.empty()) return L"metro.exe not found. Put the metro_coop folder into the game folder.";
    if (!supported_game(exe))
        return L"This metro.exe is not the build the mod supports (Next-Gen update, without SteamStub).\n"
               L"See \"Which game version?\" in the README.";
    const bool installed = fs::exists(exe.parent_path() / L"dinput8.dll");  // then the game loads the mod by itself
    if (!installed && !fs::exists(dll)) return L"metro_coop.dll not found next to the launcher.";
    if (mode == L"join" && !valid_address(address)) return L"--join needs the host's IP address.";
    const wchar_t* s = L"coop";
    if (!WritePrivateProfileStringW(s, L"mode", mode.c_str(), ini.c_str()) ||
        (mode == L"join" && !WritePrivateProfileStringW(s, L"join_address", address.c_str(), ini.c_str())) ||
        (second && !GetPrivateProfileIntW(s, L"engine_bind_port", 0, ini.c_str()) &&
         !WritePrivateProfileStringW(s, L"engine_bind_port", L"1001", ini.c_str())))
        return L"Cannot write " + ini.wstring() + L" (is the game folder read-only?)";
    DWORD pid = launch_patched(exe.wstring(), options);
    if (!pid) return L"Could not start " + exe.wstring();
    if (installed) return L"";
    Sleep(3000);  // let the process initialise before LoadLibrary
    if (!inject_dll(pid, dll.wstring())) return L"Game started, but loading metro_coop.dll failed.";
    return L"";
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    g_dir = fs::path(self).parent_path();

    std::wstring mode, addr, options;
    bool second = false;
    for (int i = 1; i < __argc; ++i) {
        std::wstring a = __wargv[i];
        if (a[0] == L'+' || !options.empty()) options += a + L" ";
        else if (a == L"--second") second = true;
        else if (a == L"--host" || a == L"--join") mode = a.substr(2);
        else addr = a;
    }
    std::wstring err = start(mode, addr, second, options);
    if (!err.empty() && mode.empty()) MessageBoxW(nullptr, err.c_str(), L"Metro co-op", MB_ICONERROR);
    return err.empty() ? 0 : 1;
}
