// inject_arcade：启动或附加记事本并注入文字游戏机 payload
// 独立 Win32 示例 不依赖 cosine src

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "protocol.hpp"

#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace
{
struct Options
{
    bool help = false;
    bool inspect = false;
    bool eject_only = false;
    bool allow_any = false;
    DWORD pid = 0;
    LONG mode = inject_arcade::kModeSnake;
    std::wstring dll_path;
    double exit_after = 0.0;
};

struct WindowEntry
{
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring class_name;
    std::wstring title;
    RECT rect{};
    bool visible = false;
    long long area = 0;
};

struct Controller
{
    HWND hwnd = nullptr;
    inject_arcade::SharedState* state = nullptr;
    HANDLE mapping = nullptr;
    HANDLE target_process = nullptr;
    HWND target_window = nullptr;
    DWORD target_pid = 0;
    bool owns_target = false;
    bool close_target_on_exit = false;
    bool closing_target = false;
    bool payload_seen = false;
    bool eject_requested = false;
    bool eject_done = false;
    ULONGLONG eject_time = 0;
    ULONGLONG close_time = 0;
    ULONGLONG exit_deadline = 0;
    LONG last_mode = inject_arcade::kModeOff;
    LONG last_paused = 0;
};

Controller g_ctl;
volatile LONG g_interrupted = 0;

std::string to_utf8(const std::wstring& text)
{
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

void log_line(const wchar_t* fmt, ...)
{
    wchar_t buffer[2048]{};
    va_list args;
    va_start(args, fmt);
    vswprintf(buffer, 2048, fmt, args);
    va_end(args);
    std::printf("%s\n", to_utf8(buffer).c_str());
    std::fflush(stdout);
}

std::wstring lower_string(std::wstring s)
{
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring file_name_of(const std::wstring& path)
{
    const std::size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::wstring process_path(DWORD pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) return {};
    wchar_t buffer[1024]{};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    std::wstring result;
    if (QueryFullProcessImageNameW(process, 0, buffer, &size)) {
        result.assign(buffer, size);
    }
    CloseHandle(process);
    return result;
}

bool is_notepad_path(const std::wstring& path)
{
    if (path.empty()) return false;
    const std::wstring lower = lower_string(path);
    if (lower.find(L"windowsnotepad") != std::wstring::npos) return true;
    return lower_string(file_name_of(path)) == L"notepad.exe";
}

std::wstring window_class_name(HWND hwnd)
{
    wchar_t buffer[256]{};
    const int length = GetClassNameW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return {};
    return std::wstring(buffer, length);
}

std::wstring window_title(HWND hwnd)
{
    const int length = GetWindowTextLengthW(hwnd);
    if (length <= 0) return {};
    std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(hwnd, title.data(), length + 1);
    title.resize(static_cast<std::size_t>(std::max(0, copied)));
    return title;
}

struct EnumWindowsData
{
    std::vector<WindowEntry>* windows = nullptr;
    std::map<DWORD, std::wstring>* path_cache = nullptr;
    bool only_notepad = true;
    bool only_visible = true;
};

BOOL CALLBACK enum_all_windows_proc(HWND hwnd, LPARAM param)
{
    auto* data = reinterpret_cast<EnumWindowsData*>(param);
    if (data->only_visible && !IsWindowVisible(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return TRUE;
    if (data->only_notepad) {
        std::wstring path;
        auto it = data->path_cache->find(pid);
        if (it != data->path_cache->end()) {
            path = it->second;
        } else {
            path = process_path(pid);
            data->path_cache->emplace(pid, path);
        }
        if (!is_notepad_path(path)) return TRUE;
    }
    WindowEntry entry;
    entry.hwnd = hwnd;
    entry.pid = pid;
    entry.class_name = window_class_name(hwnd);
    entry.title = window_title(hwnd);
    entry.visible = IsWindowVisible(hwnd) != FALSE;
    GetWindowRect(hwnd, &entry.rect);
    const long long w = entry.rect.right - entry.rect.left;
    const long long h = entry.rect.bottom - entry.rect.top;
    entry.area = std::max(0LL, w) * std::max(0LL, h);
    data->windows->push_back(entry);
    return TRUE;
}

std::vector<WindowEntry> collect_windows(bool only_notepad, bool only_visible)
{
    std::vector<WindowEntry> windows;
    std::map<DWORD, std::wstring> cache;
    EnumWindowsData data;
    data.windows = &windows;
    data.path_cache = &cache;
    data.only_notepad = only_notepad;
    data.only_visible = only_visible;
    EnumWindows(enum_all_windows_proc, reinterpret_cast<LPARAM>(&data));
    return windows;
}

bool contains_hwnd(const std::vector<HWND>& list, HWND hwnd)
{
    return std::find(list.begin(), list.end(), hwnd) != list.end();
}

std::wstring executable_directory()
{
    wchar_t path[1024]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) return {};
    std::wstring full(path, length);
    const std::size_t pos = full.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    return full.substr(0, pos);
}

std::wstring full_path(const std::wstring& path)
{
    if (path.empty()) return path;
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetFullPathNameW(path.c_str(), static_cast<DWORD>(buffer.size()),
                                           buffer.data(), nullptr);
    if (length == 0 || length >= buffer.size()) return path;
    buffer.resize(length);
    return buffer;
}

bool launch_notepad()
{
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    wchar_t command[] = L"notepad.exe";
    BOOL ok = CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    if (ok) {
        if (pi.hThread != nullptr) CloseHandle(pi.hThread);
        if (pi.hProcess != nullptr) CloseHandle(pi.hProcess);
        return true;
    }
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"open";
    info.lpFile = L"notepad.exe";
    info.nShow = SW_SHOWNORMAL;
    ok = ShellExecuteExW(&info);
    if (ok) {
        if (info.hProcess != nullptr) CloseHandle(info.hProcess);
        return true;
    }
    return false;
}

bool launch_and_find_window(WindowEntry& found)
{
    std::vector<HWND> before;
    for (const auto& entry : collect_windows(true, true)) before.push_back(entry.hwnd);
    if (!launch_notepad()) {
        log_line(L"[inject] failed to launch notepad.exe  error=%lu",
                 static_cast<unsigned long>(GetLastError()));
        return false;
    }
    log_line(L"[inject] launched notepad.exe  waiting for window");
    for (int attempt = 0; attempt < 90; ++attempt) {
        Sleep(100);
        const auto windows = collect_windows(true, true);
        bool have = false;
        WindowEntry best;
        for (const auto& entry : windows) {
            if (contains_hwnd(before, entry.hwnd)) continue;
            if (entry.visible && !entry.title.empty() && entry.area >= 120LL * 80LL) {
                if (!have || entry.area > best.area) {
                    best = entry;
                    have = true;
                }
            }
        }
        if (have) {
            found = best;
            return true;
        }
    }
    log_line(L"[inject] no new notepad window found");
    return false;
}

bool find_window_for_pid(DWORD pid, WindowEntry& found)
{
    for (int attempt = 0; attempt < 25; ++attempt) {
        const auto windows = collect_windows(true, true);
        bool have = false;
        WindowEntry best;
        for (const auto& entry : windows) {
            if (entry.pid != pid) continue;
            if (!entry.visible || entry.title.empty() || entry.area < 120LL * 80LL) continue;
            if (!have || entry.area > best.area) {
                best = entry;
                have = true;
            }
        }
        if (have) {
            found = best;
            return true;
        }
        Sleep(100);
    }
    return false;
}

void print_usage()
{
    log_line(L"inject_arcade  -  inject a text-game DLL into Windows Notepad");
    log_line(L"");
    log_line(L"usage:");
    log_line(L"  inject_arcade.exe [--game snake|2048|off] [--dll path]");
    log_line(L"  inject_arcade.exe --pid <PID> [--game ...] [--allow-any]");
    log_line(L"  inject_arcade.exe --inspect");
    log_line(L"  inject_arcade.exe --eject");
    log_line(L"");
    log_line(L"controller hotkeys:");
    log_line(L"  Ctrl+Alt+1  snake");
    log_line(L"  Ctrl+Alt+2  2048");
    log_line(L"  Ctrl+Alt+P  pause/resume");
    log_line(L"  Ctrl+Alt+R  restart");
    log_line(L"  Ctrl+Alt+0  stop game and restore text");
    log_line(L"  Ctrl+Alt+Q  eject payload DLL");
    log_line(L"");
    log_line(L"in game: Arrow/WASD move  P pause  R restart  Esc restore and exit");
    log_line(L"env: COSINE_EXIT_AFTER=seconds  smoke auto exit");
}

bool parse_mode(const std::wstring& text, LONG& mode)
{
    const std::wstring s = lower_string(text);
    if (s == L"0" || s == L"off" || s == L"none") {
        mode = inject_arcade::kModeOff;
        return true;
    }
    if (s == L"1" || s == L"snake" || s == L"snakes") {
        mode = inject_arcade::kModeSnake;
        return true;
    }
    if (s == L"2" || s == L"2048" || s == L"game2048") {
        mode = inject_arcade::kMode2048;
        return true;
    }
    return false;
}

bool parse_options(int argc, wchar_t** argv, Options& options)
{
    const wchar_t* env_exit = _wgetenv(L"COSINE_EXIT_AFTER");
    if (env_exit != nullptr) {
        const double value = std::wcstod(env_exit, nullptr);
        if (value > 0.0) options.exit_after = value;
    }
    options.dll_path = executable_directory() + L"\\inject_arcade_payload.dll";

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--help" || arg == L"-h") {
            print_usage();
            options.help = true;
            return true;
        }
        if (arg == L"--inspect") {
            options.inspect = true;
        } else if (arg == L"--eject") {
            options.eject_only = true;
        } else if (arg == L"--allow-any") {
            options.allow_any = true;
        } else if (arg == L"--pid" && i + 1 < argc) {
            options.pid = static_cast<DWORD>(std::wcstoul(argv[++i], nullptr, 10));
        } else if ((arg == L"--mode" || arg == L"--game") && i + 1 < argc) {
            const std::wstring mode_text = argv[++i];
            if (!parse_mode(mode_text, options.mode)) {
                log_line(L"[args] unknown mode: %ls", mode_text.c_str());
                return false;
            }
        } else if (arg == L"--dll" && i + 1 < argc) {
            options.dll_path = argv[++i];
        } else if (arg == L"--exit-after" && i + 1 < argc) {
            options.exit_after = std::wcstod(argv[++i], nullptr);
        } else {
            log_line(L"[args] unknown argument: %ls", arg.c_str());
            return false;
        }
    }
    if (options.inspect && (options.pid != 0 || options.eject_only)) {
        log_line(L"[args] --inspect cannot be combined with --pid or --eject");
        return false;
    }
    if (options.eject_only && (options.pid != 0 || options.inspect)) {
        log_line(L"[args] --eject cannot be combined with --pid or --inspect");
        return false;
    }
    options.dll_path = full_path(options.dll_path);
    return true;
}

void inspect_notepad()
{
    log_line(L"[inspect] notepad processes and windows");
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        log_line(L"[inspect] CreateToolhelp32Snapshot failed  error=%lu",
                 static_cast<unsigned long>(GetLastError()));
        return;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::vector<DWORD> pids;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const std::wstring exe_name = lower_string(entry.szExeFile);
            const std::wstring path = process_path(entry.th32ProcessID);
            if (is_notepad_path(path) || exe_name == L"notepad.exe") {
                pids.push_back(entry.th32ProcessID);
                log_line(L"process pid=%lu ppid=%lu name=%ls path=%ls",
                         static_cast<unsigned long>(entry.th32ProcessID),
                         static_cast<unsigned long>(entry.th32ParentProcessID),
                         entry.szExeFile, path.c_str());
                const auto windows = collect_windows(false, false);
                for (const auto& window : windows) {
                    if (window.pid != entry.th32ProcessID) continue;
                    log_line(L"  window hwnd=0x%p class=%ls visible=%d title=%ls rect=%ld,%ld,%ld,%ld",
                             window.hwnd, window.class_name.c_str(), window.visible ? 1 : 0,
                             window.title.c_str(), window.rect.left, window.rect.top,
                             window.rect.right, window.rect.bottom);
                    EnumChildWindows(
                        window.hwnd,
                        [](HWND child_hwnd, LPARAM) -> BOOL {
                            RECT r{};
                            GetWindowRect(child_hwnd, &r);
                            log_line(L"    child hwnd=0x%p class=%ls title=%ls rect=%ld,%ld,%ld,%ld",
                                     child_hwnd, window_class_name(child_hwnd).c_str(),
                                     window_title(child_hwnd).c_str(), r.left, r.top, r.right,
                                     r.bottom);
                            return TRUE;
                        },
                        0);
                }
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    if (pids.empty()) log_line(L"[inspect] no notepad process found");
}

bool open_target_process(DWORD pid, bool allow_any, HANDLE& process, std::wstring& error)
{
    if (pid == 0) {
        error = L"invalid pid 0";
        return false;
    }
    const std::wstring path = process_path(pid);
    if (!allow_any && !is_notepad_path(path)) {
        error = L"refusing non-Notepad process pid=" + std::to_wstring(pid) + L" path=" + path;
        return false;
    }
    process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_LIMITED_INFORMATION |
                              PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
                              SYNCHRONIZE,
                          FALSE, pid);
    if (process == nullptr) {
        error = L"OpenProcess failed pid=" + std::to_wstring(pid) +
                L" error=" + std::to_wstring(GetLastError());
        return false;
    }
    return true;
}

bool inject_dll(HANDLE process, const std::wstring& dll_path, std::wstring& error)
{
    const DWORD attributes = GetFileAttributesW(dll_path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        error = L"DLL not found: " + dll_path;
        return false;
    }
    const SIZE_T bytes = (dll_path.size() + 1) * sizeof(wchar_t);
    void* remote_path = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE,
                                       PAGE_READWRITE);
    if (remote_path == nullptr) {
        error = L"VirtualAllocEx failed error=" + std::to_wstring(GetLastError());
        return false;
    }
    if (!WriteProcessMemory(process, remote_path, dll_path.c_str(), bytes, nullptr)) {
        error = L"WriteProcessMemory failed error=" + std::to_wstring(GetLastError());
        VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
        return false;
    }
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        reinterpret_cast<void*>(GetProcAddress(kernel32, "LoadLibraryW")));
    if (load_library == nullptr) {
        error = L"GetProcAddress(LoadLibraryW) failed";
        VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
        return false;
    }
    HANDLE thread = CreateRemoteThread(process, nullptr, 0, load_library, remote_path, 0, nullptr);
    if (thread == nullptr) {
        error = L"CreateRemoteThread failed error=" + std::to_wstring(GetLastError());
        VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
        return false;
    }
    const DWORD wait = WaitForSingleObject(thread, 5000);
    DWORD exit_code = 0;
    GetExitCodeThread(thread, &exit_code);
    CloseHandle(thread);
    VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
    if (wait != WAIT_OBJECT_0) {
        error = L"remote LoadLibrary timed out";
        return false;
    }
    if (exit_code == 0) {
        error = L"remote LoadLibrary returned null";
        return false;
    }
    return true;
}

bool create_shared_state(LONG mode, DWORD target_pid)
{
    g_ctl.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                       sizeof(inject_arcade::SharedState),
                                       inject_arcade::kSharedMemoryName);
    if (g_ctl.mapping == nullptr) {
        log_line(L"[shared] CreateFileMapping failed error=%lu",
                 static_cast<unsigned long>(GetLastError()));
        return false;
    }
    void* view = MapViewOfFile(g_ctl.mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                               sizeof(inject_arcade::SharedState));
    if (view == nullptr) {
        log_line(L"[shared] MapViewOfFile failed error=%lu",
                 static_cast<unsigned long>(GetLastError()));
        CloseHandle(g_ctl.mapping);
        g_ctl.mapping = nullptr;
        return false;
    }
    auto* state = reinterpret_cast<inject_arcade::SharedState*>(view);
    state->magic = inject_arcade::kMagic;
    state->version = inject_arcade::kVersion;
    InterlockedExchange(&state->mode, mode);
    InterlockedExchange(&state->paused, 0);
    InterlockedExchange(&state->restart_requested, 0);
    InterlockedExchange(&state->eject_requested, 0);
    InterlockedExchange(&state->payload_ready, 0);
    state->controller_pid = GetCurrentProcessId();
    state->target_pid = target_pid;
    g_ctl.state = state;
    g_ctl.last_mode = mode;
    g_ctl.last_paused = 0;
    return true;
}

bool send_eject_only()
{
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                      inject_arcade::kSharedMemoryName);
    if (mapping == nullptr) {
        log_line(L"[eject] no injected payload found");
        return false;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                               sizeof(inject_arcade::SharedState));
    if (view == nullptr) {
        CloseHandle(mapping);
        log_line(L"[eject] MapViewOfFile failed");
        return false;
    }
    auto* state = reinterpret_cast<inject_arcade::SharedState*>(view);
    if (state->magic != inject_arcade::kMagic || state->version != inject_arcade::kVersion) {
        UnmapViewOfFile(view);
        CloseHandle(mapping);
        log_line(L"[eject] shared state invalid");
        return false;
    }
    InterlockedExchange(&state->mode, inject_arcade::kModeOff);
    InterlockedExchange(&state->eject_requested, 1);
    log_line(L"[eject] eject requested pid=%lu",
             static_cast<unsigned long>(state->target_pid));
    UnmapViewOfFile(view);
    CloseHandle(mapping);
    return true;
}

LONG current_payload_ready()
{
    if (g_ctl.state == nullptr) return 0;
    return InterlockedCompareExchange(&g_ctl.state->payload_ready, 0, 0);
}

void request_eject(const wchar_t* reason)
{
    if (g_ctl.eject_requested) return;
    g_ctl.eject_requested = true;
    g_ctl.eject_time = GetTickCount64();
    if (g_ctl.state != nullptr) {
        InterlockedExchange(&g_ctl.state->mode, inject_arcade::kModeOff);
        InterlockedExchange(&g_ctl.state->eject_requested, 1);
    }
    log_line(L"[eject] requested (%ls)", reason);
}

void poll_controller()
{
    if (g_ctl.state != nullptr) {
        if (current_payload_ready() != 0) g_ctl.payload_seen = true;
        const LONG mode = InterlockedCompareExchange(&g_ctl.state->mode, 0, 0);
        if (mode != g_ctl.last_mode) {
            g_ctl.last_mode = mode;
            log_line(L"[mode] %ls", inject_arcade::mode_name(mode));
        }
        const LONG paused = InterlockedCompareExchange(&g_ctl.state->paused, 0, 0);
        if (paused != g_ctl.last_paused) {
            g_ctl.last_paused = paused;
            log_line(L"[pause] %ls", paused ? L"paused" : L"resumed");
        }
    }
    if (!g_ctl.eject_requested) {
        if (g_ctl.state != nullptr &&
            InterlockedCompareExchange(&g_ctl.state->eject_requested, 0, 0) != 0) {
            g_ctl.eject_requested = true;
            g_ctl.eject_time = GetTickCount64();
            log_line(L"[eject] requested (external)");
            return;
        }
        if (InterlockedCompareExchange(&g_interrupted, 0, 0) != 0) {
            request_eject(L"console interrupt");
            return;
        }
        if (g_ctl.target_process != nullptr &&
            WaitForSingleObject(g_ctl.target_process, 0) == WAIT_OBJECT_0) {
            log_line(L"[target] notepad exited");
            PostQuitMessage(0);
            return;
        }
        if (g_ctl.exit_deadline != 0 && GetTickCount64() >= g_ctl.exit_deadline) {
            log_line(L"[smoke] COSINE_EXIT_AFTER reached");
            g_ctl.close_target_on_exit = g_ctl.owns_target;
            request_eject(L"exit-after");
            return;
        }
        return;
    }

    const bool ready = current_payload_ready() != 0;
    const ULONGLONG elapsed = GetTickCount64() - g_ctl.eject_time;
    const bool ejected = (g_ctl.payload_seen && !ready) || elapsed >= 1800;
    if (!ejected) return;
    if (!g_ctl.eject_done) {
        g_ctl.eject_done = true;
        log_line(L"[eject] payload unloaded");
    }
    if (g_ctl.close_target_on_exit && g_ctl.target_process != nullptr) {
        if (!g_ctl.closing_target && g_ctl.target_window != nullptr &&
            IsWindow(g_ctl.target_window)) {
            PostMessageW(g_ctl.target_window, WM_CLOSE, 0, 0);
            g_ctl.closing_target = true;
            g_ctl.close_time = GetTickCount64();
        }
        if (WaitForSingleObject(g_ctl.target_process, 0) == WAIT_OBJECT_0) {
            PostQuitMessage(0);
            return;
        }
        if (g_ctl.closing_target && GetTickCount64() - g_ctl.close_time >= 1200) {
            TerminateProcess(g_ctl.target_process, 0);
            PostQuitMessage(0);
            return;
        }
        return;
    }
    PostQuitMessage(0);
}

LRESULT CALLBACK controller_wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)lparam;
    switch (message) {
        case WM_HOTKEY: {
            if (g_ctl.state == nullptr) return 0;
            switch (wparam) {
                case 1:
                    InterlockedExchange(&g_ctl.state->mode, inject_arcade::kModeSnake);
                    log_line(L"[hotkey] snake");
                    return 0;
                case 2:
                    InterlockedExchange(&g_ctl.state->mode, inject_arcade::kMode2048);
                    log_line(L"[hotkey] 2048");
                    return 0;
                case 3: {
                    const LONG current = InterlockedCompareExchange(&g_ctl.state->paused, 0, 0);
                    InterlockedExchange(&g_ctl.state->paused, current == 0 ? 1 : 0);
                    log_line(L"[hotkey] pause toggle");
                    return 0;
                }
                case 4:
                    InterlockedExchange(&g_ctl.state->restart_requested, 1);
                    log_line(L"[hotkey] restart");
                    return 0;
                case 5:
                    InterlockedExchange(&g_ctl.state->mode, inject_arcade::kModeOff);
                    log_line(L"[hotkey] off");
                    return 0;
                case 6:
                    request_eject(L"hotkey Ctrl+Alt+Q");
                    return 0;
                default:
                    return 0;
            }
        }
        case WM_TIMER:
            if (wparam == 1) poll_controller();
            return 0;
        case WM_CLOSE:
            request_eject(L"window close");
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

BOOL WINAPI console_ctrl_handler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        InterlockedExchange(&g_interrupted, 1);
        return TRUE;
    }
    return FALSE;
}

bool register_controller_window(HINSTANCE instance)
{
    const wchar_t* class_name = L"CosineInjectArcadeController_v1";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = controller_wnd_proc;
    wc.hInstance = instance;
    wc.lpszClassName = class_name;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    g_ctl.hwnd = CreateWindowExW(0, class_name, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                                 nullptr, instance, nullptr);
    return g_ctl.hwnd != nullptr;
}

void register_hotkeys(bool& any_hotkey)
{
    struct HotkeyDef { int id; UINT vk; const wchar_t* label; };
    const HotkeyDef defs[] = {
        {1, '1', L"Ctrl+Alt+1 snake"},
        {2, '2', L"Ctrl+Alt+2 2048"},
        {3, 'P', L"Ctrl+Alt+P pause"},
        {4, 'R', L"Ctrl+Alt+R restart"},
        {5, '0', L"Ctrl+Alt+0 off"},
        {6, 'Q', L"Ctrl+Alt+Q eject"},
    };
    any_hotkey = false;
    for (const auto& def : defs) {
        bool registered = RegisterHotKey(g_ctl.hwnd, def.id, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,
                                        def.vk) != 0;
        if (!registered && def.id == 4) {
            registered = RegisterHotKey(g_ctl.hwnd, def.id,
                                        MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT,
                                        def.vk) != 0;
        }
        if (registered) {
            any_hotkey = true;
        } else {
            log_line(L"[hotkey] %ls unavailable  error=%lu", def.label,
                     static_cast<unsigned long>(GetLastError()));
        }
    }
}

void cleanup_controller()
{
    if (g_ctl.hwnd != nullptr) {
        KillTimer(g_ctl.hwnd, 1);
        DestroyWindow(g_ctl.hwnd);
        g_ctl.hwnd = nullptr;
    }
    if (g_ctl.target_process != nullptr) {
        CloseHandle(g_ctl.target_process);
        g_ctl.target_process = nullptr;
    }
    if (g_ctl.state != nullptr) {
        UnmapViewOfFile(g_ctl.state);
        g_ctl.state = nullptr;
    }
    if (g_ctl.mapping != nullptr) {
        CloseHandle(g_ctl.mapping);
        g_ctl.mapping = nullptr;
    }
}

int run_controller(const Options& options)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    if (!register_controller_window(instance)) {
        log_line(L"[controller] CreateWindow failed error=%lu",
                 static_cast<unsigned long>(GetLastError()));
        return 1;
    }
    bool any_hotkey = false;
    register_hotkeys(any_hotkey);
    SetTimer(g_ctl.hwnd, 1, 100, nullptr);

    if (options.exit_after > 0.0) {
        g_ctl.exit_deadline = GetTickCount64() +
                              static_cast<ULONGLONG>(options.exit_after * 1000.0);
    }

    log_line(L"[ready] target pid=%lu  dll=%ls  game=%ls",
             static_cast<unsigned long>(g_ctl.target_pid), options.dll_path.c_str(),
             inject_arcade::mode_name(options.mode));
    if (any_hotkey) {
        log_line(L"[ready] hotkeys: Ctrl+Alt+1 snake  2 2048  P pause  R restart  0 off  Q eject");
    } else {
        log_line(L"[ready] no global hotkeys registered  close console or use --eject");
    }
    log_line(L"[ready] keep this console open  Ctrl+C exits cleanly");

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    const bool still_running = g_ctl.eject_requested && !g_ctl.eject_done &&
                                current_payload_ready() != 0;
    if (still_running) {
        InterlockedExchange(&g_ctl.state->eject_requested, 1);
        Sleep(250);
    }
    cleanup_controller();
    return 0;
}
}

int main()
{
    SetConsoleOutputCP(CP_UTF8);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) return 1;

    Options options;
    const bool parsed = parse_options(argc, argv, options);
    LocalFree(argv);
    if (!parsed) return 1;
    if (options.help) return 0;

    if (options.inspect) {
        inspect_notepad();
        return 0;
    }
    if (options.eject_only) {
        return send_eject_only() ? 0 : 1;
    }

    WindowEntry target_window;
    if (options.pid != 0) {
        std::wstring error;
        if (!open_target_process(options.pid, options.allow_any, g_ctl.target_process, error)) {
            log_line(L"[inject] %ls", error.c_str());
            return 1;
        }
        g_ctl.target_pid = options.pid;
        g_ctl.owns_target = false;
        if (!find_window_for_pid(g_ctl.target_pid, target_window)) {
            log_line(L"[inject] no visible window found for pid=%lu  injecting anyway",
                     static_cast<unsigned long>(g_ctl.target_pid));
        } else {
            g_ctl.target_window = target_window.hwnd;
        }
    } else {
        if (!launch_and_find_window(target_window)) return 1;
        g_ctl.target_pid = target_window.pid;
        g_ctl.target_window = target_window.hwnd;
        g_ctl.owns_target = true;
        std::wstring error;
        if (!open_target_process(g_ctl.target_pid, false, g_ctl.target_process, error)) {
            log_line(L"[inject] %ls", error.c_str());
            return 1;
        }
        log_line(L"[inject] target pid=%lu hwnd=0x%p title=%ls",
                 static_cast<unsigned long>(g_ctl.target_pid), g_ctl.target_window,
                 target_window.title.c_str());
    }

    const std::wstring target_path = process_path(g_ctl.target_pid);
    log_line(L"[inject] target path=%ls", target_path.c_str());

    if (!create_shared_state(options.mode, g_ctl.target_pid)) {
        cleanup_controller();
        return 1;
    }
    std::wstring error;
    log_line(L"[inject] injecting %ls", options.dll_path.c_str());
    if (!inject_dll(g_ctl.target_process, options.dll_path, error)) {
        log_line(L"[inject] failed: %ls", error.c_str());
        if (g_ctl.owns_target && g_ctl.target_window != nullptr) {
            PostMessageW(g_ctl.target_window, WM_CLOSE, 0, 0);
        }
        cleanup_controller();
        return 1;
    }

    bool ready = false;
    for (int i = 0; i < 40; ++i) {
        if (current_payload_ready() != 0) {
            ready = true;
            break;
        }
        Sleep(50);
    }
    if (ready) {
        log_line(L"[inject] payload ready");
    } else {
        log_line(L"[inject] warning: payload not ready yet  target may be slow or injection blocked");
    }
    return run_controller(options);
}
