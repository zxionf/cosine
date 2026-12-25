// inject_payload：在记事本进程内直接操作目标窗口
// 只依赖 Win32 / DWM / GDI 不依赖 cosine src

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

#include <dwmapi.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif
#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif

namespace
{
HMODULE g_module = nullptr;

struct TimerPeriod
{
    bool active = false;

    TimerPeriod()
    {
        active = timeBeginPeriod(1) == TIMERR_NOERROR;
    }

    ~TimerPeriod()
    {
        if (active) timeEndPeriod(1);
    }
};

double now_seconds()
{
    static LARGE_INTEGER freq{};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(freq.QuadPart);
}

COLORREF hsv_colorref(float hue, float sat, float val)
{
    hue = hue - std::floor(hue);
    const float h = hue * 6.0f;
    const int sector = static_cast<int>(h) % 6;
    const float f = h - std::floor(h);
    const float p = val * (1.0f - sat);
    const float q = val * (1.0f - sat * f);
    const float t = val * (1.0f - sat * (1.0f - f));
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    switch (sector) {
        case 0: r = val; g = t; b = p; break;
        case 1: r = q; g = val; b = p; break;
        case 2: r = p; g = val; b = t; break;
        case 3: r = p; g = q; b = val; break;
        case 4: r = t; g = p; b = val; break;
        default: r = val; g = p; b = q; break;
    }
    const auto to_byte = [](float v) {
        return static_cast<BYTE>(std::clamp(v, 0.0f, 1.0f) * 255.0f);
    };
    return RGB(to_byte(r), to_byte(g), to_byte(b));
}

bool same_rect(const RECT& a, const RECT& b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

bool is_cloaked(HWND hwnd)
{
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
        return cloaked != 0;
    }
    return false;
}

struct FindWindowData
{
    DWORD pid = 0;
    HWND best = nullptr;
    long long best_area = 0;
};

BOOL CALLBACK enum_target_window(HWND hwnd, LPARAM param)
{
    auto* data = reinterpret_cast<FindWindowData*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != data->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex_style & WS_EX_TOOLWINDOW) != 0) return TRUE;
    if (is_cloaked(hwnd)) return TRUE;
    RECT r{};
    if (!GetWindowRect(hwnd, &r)) return TRUE;
    const long long w = r.right - r.left;
    const long long h = r.bottom - r.top;
    if (w < 120 || h < 80) return TRUE;
    const long long area = w * h;
    if (data->best == nullptr || area > data->best_area) {
        data->best = hwnd;
        data->best_area = area;
    }
    return TRUE;
}

HWND find_main_window(DWORD pid)
{
    FindWindowData data;
    data.pid = pid;
    EnumWindows(enum_target_window, reinterpret_cast<LPARAM>(&data));
    return data.best;
}

bool target_is_foreground(HWND target)
{
    if (target == nullptr) return false;
    const HWND foreground = GetForegroundWindow();
    if (foreground == nullptr) return false;
    return foreground == target || GetAncestor(foreground, GA_ROOT) == target;
}

bool pump_thread_messages()
{
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) > 0) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

struct PrankState
{
    DWORD pid = 0;
    HWND target = nullptr;
    LONG mode = inject_lab::kModeOff;
    double anim_time = 0.0;

    bool has_base = false;
    RECT base_rect{};
    RECT last_applied{};
    bool position_moved = false;

    double dodge_dx = 0.0;
    double dodge_dy = 0.0;
    double dodge_safe_time = 0.0;

    bool shaking = false;
    double shake_time = 0.0;
    double shake_duration = 0.55;
    bool trigger_on_activate = false;
    bool key_enter_down = false;
    bool key_s_down = false;

    HRGN original_region = nullptr;
    bool has_original_region = false;
    bool region_applied = false;
    double jelly_accum = 0.0;
    double jelly_clock = 0.0;

    bool dwm_touched = false;
    double rainbow_accum = 0.0;
    double rainbow_clock = 0.0;
};

void capture_base(PrankState& s)
{
    s.has_base = false;
    s.position_moved = false;
    s.dodge_dx = 0.0;
    s.dodge_dy = 0.0;
    s.dodge_safe_time = 0.0;
    s.shaking = false;
    s.shake_time = 0.0;
    if (s.target == nullptr || !IsWindow(s.target)) return;
    RECT r{};
    if (!GetWindowRect(s.target, &r)) return;
    s.base_rect = r;
    s.last_applied = r;
    s.has_base = true;
}

void restore_position(PrankState& s)
{
    if (s.target != nullptr && IsWindow(s.target)) {
        if (s.has_base && s.position_moved && !IsIconic(s.target) && !IsZoomed(s.target)) {
            SetWindowPos(s.target, nullptr, s.base_rect.left, s.base_rect.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            RECT raw{};
            if (GetWindowRect(s.target, &raw)) s.last_applied = raw;
        }
    }
    s.has_base = false;
    s.position_moved = false;
    s.dodge_dx = 0.0;
    s.dodge_dy = 0.0;
    s.dodge_safe_time = 0.0;
    s.shaking = false;
    s.shake_time = 0.0;
    s.trigger_on_activate = false;
    s.key_enter_down = false;
    s.key_s_down = false;
}

void save_original_region(PrankState& s)
{
    s.original_region = nullptr;
    s.has_original_region = false;
    s.region_applied = false;
    s.jelly_accum = 0.0;
    s.jelly_clock = 0.0;
    if (s.target == nullptr || !IsWindow(s.target)) return;
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (region == nullptr) return;
    const int type = GetWindowRgn(s.target, region);
    if (type != ERROR) {
        s.original_region = region;
        s.has_original_region = true;
    } else {
        DeleteObject(region);
    }
}

void restore_region(PrankState& s)
{
    if (s.target != nullptr && IsWindow(s.target)) {
        if (s.has_original_region && s.original_region != nullptr) {
            if (SetWindowRgn(s.target, s.original_region, TRUE) != 0) {
                s.original_region = nullptr;
            } else {
                DeleteObject(s.original_region);
                s.original_region = nullptr;
                SetWindowRgn(s.target, nullptr, TRUE);
            }
        } else if (s.region_applied) {
            SetWindowRgn(s.target, nullptr, TRUE);
        }
    } else if (s.original_region != nullptr) {
        DeleteObject(s.original_region);
        s.original_region = nullptr;
    }
    s.has_original_region = false;
    s.region_applied = false;
    s.jelly_accum = 0.0;
}

void restore_dwm(PrankState& s)
{
    if (s.dwm_touched && s.target != nullptr && IsWindow(s.target)) {
        const COLORREF def = 0xFFFFFFFFu;
        DwmSetWindowAttribute(s.target, DWMWA_CAPTION_COLOR, &def, sizeof(def));
        DwmSetWindowAttribute(s.target, DWMWA_BORDER_COLOR, &def, sizeof(def));
        DwmSetWindowAttribute(s.target, DWMWA_TEXT_COLOR, &def, sizeof(def));
    }
    s.dwm_touched = false;
    s.rainbow_accum = 0.0;
}

void deactivate_mode(PrankState& s)
{
    restore_position(s);
    restore_region(s);
    restore_dwm(s);
    s.mode = inject_lab::kModeOff;
}

void activate_mode(PrankState& s, LONG mode)
{
    deactivate_mode(s);
    s.mode = mode;
    if (mode == inject_lab::kModeOff || s.target == nullptr || !IsWindow(s.target)) return;
    if (mode == inject_lab::kModeDodge || mode == inject_lab::kModeQuake) {
        capture_base(s);
    }
    if (mode == inject_lab::kModeQuake) {
        s.trigger_on_activate = true;
        s.key_enter_down = false;
        s.key_s_down = false;
    }
    if (mode == inject_lab::kModeJelly) {
        save_original_region(s);
        s.jelly_clock = 0.0;
        s.jelly_accum = 0.0;
    }
    if (mode == inject_lab::kModeRainbow) {
        s.dwm_touched = false;
        s.rainbow_clock = 0.0;
        s.rainbow_accum = 0.0;
    }
}

int window_dpi(HWND hwnd)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
        if (fn != nullptr) {
            const UINT dpi = fn(hwnd);
            if (dpi >= 48 && dpi <= 480) return static_cast<int>(dpi);
        }
    }
    return 96;
}

void dodge_update(PrankState& s, double dt)
{
    if (s.target == nullptr || !IsWindow(s.target) || IsIconic(s.target) || IsZoomed(s.target)) {
        return;
    }
    if (!s.has_base) capture_base(s);
    if (!s.has_base) return;

    RECT raw{};
    if (!GetWindowRect(s.target, &raw)) return;
    const bool idle = !s.position_moved && s.dodge_dx == 0.0 && s.dodge_dy == 0.0;
    if (idle && !same_rect(raw, s.last_applied)) {
        s.base_rect = raw;
        s.last_applied = raw;
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    bool danger = false;
    if (target_is_foreground(s.target)) {
        const LONG top_zone = raw.top + MulDiv(60, window_dpi(s.target), 96);
        if (cursor.x >= raw.left - 8 && cursor.x <= raw.right + 8 &&
            cursor.y >= raw.top - 8 && cursor.y <= top_zone) {
            danger = true;
        }
    }

    if (danger) {
        s.dodge_safe_time = 0.0;
        const double center_x = (s.base_rect.left + s.base_rect.right) * 0.5;
        const double dir = cursor.x < center_x ? 1.0 : -1.0;
        s.dodge_dx += dir * 560.0 * dt;
        s.dodge_dy += 140.0 * dt;
    } else {
        s.dodge_safe_time += dt;
        if (s.dodge_safe_time >= 0.35) {
            const double step = 440.0 * dt;
            if (std::abs(s.dodge_dx) <= step) {
                s.dodge_dx = 0.0;
            } else {
                s.dodge_dx -= (s.dodge_dx > 0.0 ? step : -step);
            }
            if (std::abs(s.dodge_dy) <= step) {
                s.dodge_dy = 0.0;
            } else {
                s.dodge_dy -= (s.dodge_dy > 0.0 ? step : -step);
            }
        }
    }

    const int win_w = s.base_rect.right - s.base_rect.left;
    const int win_h = s.base_rect.bottom - s.base_rect.top;
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    const HMONITOR monitor = MonitorFromWindow(s.target, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &mi)) work = mi.rcWork;

    const double min_x = static_cast<double>(work.left);
    const double max_x = std::max(min_x, static_cast<double>(work.right - win_w));
    const double min_y = static_cast<double>(work.top);
    const double max_y = std::max(min_y, static_cast<double>(work.bottom - win_h));
    double target_x = std::clamp(static_cast<double>(s.base_rect.left) + s.dodge_dx, min_x, max_x);
    double target_y = std::clamp(static_cast<double>(s.base_rect.top) + s.dodge_dy, min_y, max_y);
    s.dodge_dx = target_x - s.base_rect.left;
    s.dodge_dy = target_y - s.base_rect.top;

    const int nx = static_cast<int>(std::lround(target_x));
    const int ny = static_cast<int>(std::lround(target_y));
    const bool at_base = s.dodge_dx == 0.0 && s.dodge_dy == 0.0;
    if (at_base) {
        if (s.position_moved) {
            SetWindowPos(s.target, nullptr, s.base_rect.left, s.base_rect.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            s.position_moved = false;
        }
        if (GetWindowRect(s.target, &s.last_applied)) {
            if (same_rect(s.last_applied, s.base_rect) == false) s.base_rect = s.last_applied;
        }
        return;
    }
    if (raw.left != nx || raw.top != ny) {
        SetWindowPos(s.target, nullptr, nx, ny, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        s.position_moved = true;
        if (GetWindowRect(s.target, &raw)) s.last_applied = raw;
    }
}

void start_quake(PrankState& s)
{
    if (s.target == nullptr || !IsWindow(s.target) || IsIconic(s.target) || IsZoomed(s.target)) {
        return;
    }
    if (!s.has_base) capture_base(s);
    if (!s.has_base) return;
    if (!s.shaking) {
        RECT raw{};
        if (GetWindowRect(s.target, &raw) && !same_rect(raw, s.last_applied)) {
            s.base_rect = raw;
        }
    }
    s.shaking = true;
    s.shake_time = 0.0;
    s.shake_duration = 0.55;
}

void quake_update(PrankState& s, double dt)
{
    if (s.target == nullptr || !IsWindow(s.target) || IsIconic(s.target) || IsZoomed(s.target)) {
        s.shaking = false;
        return;
    }
    if (!s.has_base) capture_base(s);
    if (!s.has_base) return;

    bool trigger = false;
    if (target_is_foreground(s.target)) {
        const bool enter = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
        if (enter && !s.key_enter_down) trigger = true;
        s.key_enter_down = enter;
        const bool s_key = (GetAsyncKeyState('S') & 0x8000) != 0;
        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        if (s_key && ctrl && !s.key_s_down) trigger = true;
        s.key_s_down = s_key;
    } else {
        s.key_enter_down = false;
        s.key_s_down = false;
    }
    if (s.trigger_on_activate) {
        trigger = true;
        s.trigger_on_activate = false;
    }

    RECT raw{};
    if (!GetWindowRect(s.target, &raw)) return;
    if (!s.shaking) {
        if (!same_rect(raw, s.last_applied)) {
            s.base_rect = raw;
            s.last_applied = raw;
        }
        if (trigger) start_quake(s);
        return;
    }

    if (trigger) s.shake_time = 0.0;
    s.shake_time += dt;
    if (s.shake_time >= s.shake_duration) {
        SetWindowPos(s.target, nullptr, s.base_rect.left, s.base_rect.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        s.shaking = false;
        s.position_moved = false;
        if (GetWindowRect(s.target, &raw)) s.last_applied = raw;
        return;
    }
    const double progress = s.shake_time / s.shake_duration;
    const double amp = 17.0 * (1.0 - progress);
    const double ox = std::sin(s.shake_time * 88.0) * amp;
    const double oy = std::cos(s.shake_time * 71.0) * amp * 0.72;
    const int nx = s.base_rect.left + static_cast<int>(std::lround(ox));
    const int ny = s.base_rect.top + static_cast<int>(std::lround(oy));
    if (raw.left != nx || raw.top != ny) {
        SetWindowPos(s.target, nullptr, nx, ny, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        s.position_moved = true;
        if (GetWindowRect(s.target, &raw)) s.last_applied = raw;
    }
}

void jelly_update(PrankState& s, double dt)
{
    if (s.target == nullptr || !IsWindow(s.target) || IsIconic(s.target) || IsZoomed(s.target)) {
        return;
    }
    s.jelly_clock += dt;
    s.jelly_accum += dt;
    if (s.jelly_accum < 1.0 / 20.0) return;
    s.jelly_accum = 0.0;

    RECT raw{};
    if (!GetWindowRect(s.target, &raw)) return;
    const int w = raw.right - raw.left;
    const int h = raw.bottom - raw.top;
    if (w < 80 || h < 60) return;

    const int total_points = 80;
    const double perimeter = 2.0 * (static_cast<double>(w) + static_cast<double>(h));
    const auto wave = [&](double t) {
        const double a = 0.5 + 0.5 * std::sin(t * 6.28318530718 * 3.0 + s.jelly_clock * 2.7);
        const double b = 0.5 + 0.5 * std::sin(t * 6.28318530718 * 5.0 - s.jelly_clock * 1.9);
        return 1.5 + 6.5 * a + 3.0 * b;
    };

    std::vector<POINT> points;
    points.reserve(static_cast<std::size_t>(total_points));
    for (int i = 0; i < total_points; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(total_points);
        const double d = t * perimeter;
        const double wv = wave(t);
        double x = 0.0;
        double y = 0.0;
        if (d < w) {
            x = d;
            y = wv;
        } else if (d < w + h) {
            x = w - wv;
            y = d - w;
        } else if (d < 2.0 * w + h) {
            x = w - (d - w - h);
            y = h - wv;
        } else {
            x = wv;
            y = h - (d - 2.0 * w - h);
        }
        points.push_back({
            static_cast<LONG>(std::clamp(x, 0.0, static_cast<double>(w - 1))),
            static_cast<LONG>(std::clamp(y, 0.0, static_cast<double>(h - 1))),
        });
    }
    HRGN region = CreatePolygonRgn(points.data(), static_cast<int>(points.size()), WINDING);
    if (region == nullptr) return;
    if (SetWindowRgn(s.target, region, TRUE) == 0) {
        DeleteObject(region);
    } else {
        s.region_applied = true;
    }
}

void rainbow_update(PrankState& s, double dt)
{
    if (s.target == nullptr || !IsWindow(s.target) || IsIconic(s.target) || IsZoomed(s.target)) {
        return;
    }
    s.rainbow_clock += dt;
    s.rainbow_accum += dt;
    if (s.rainbow_accum < 1.0 / 20.0) return;
    s.rainbow_accum = 0.0;
    const float hue = static_cast<float>(std::fmod(s.rainbow_clock * 0.14, 1.0));
    const COLORREF caption = hsv_colorref(hue, 0.78f, 0.88f);
    const COLORREF border = hsv_colorref(hue + 0.2f, 0.86f, 1.0f);
    const int r = GetRValue(caption);
    const int g = GetGValue(caption);
    const int b = GetBValue(caption);
    const int luma = static_cast<int>(0.3 * r + 0.59 * g + 0.11 * b);
    const COLORREF text = luma > 150 ? RGB(18, 18, 20) : RGB(248, 248, 252);
    const HRESULT hr1 = DwmSetWindowAttribute(s.target, DWMWA_CAPTION_COLOR, &caption,
                                              sizeof(caption));
    const HRESULT hr2 = DwmSetWindowAttribute(s.target, DWMWA_BORDER_COLOR, &border,
                                              sizeof(border));
    const HRESULT hr3 = DwmSetWindowAttribute(s.target, DWMWA_TEXT_COLOR, &text, sizeof(text));
    if (SUCCEEDED(hr1) || SUCCEEDED(hr2) || SUCCEEDED(hr3)) s.dwm_touched = true;
}

bool run_payload(HMODULE module)
{
    wchar_t mutex_name[128]{};
    swprintf(mutex_name, 128, L"Local\\CosineInjectLabPayload_%lu",
             static_cast<unsigned long>(GetCurrentProcessId()));
    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, mutex_name);
    const bool already_running = instance_mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS;
    if (already_running) {
        if (instance_mutex != nullptr) {
            ReleaseMutex(instance_mutex);
            CloseHandle(instance_mutex);
        }
        return true;
    }

    TimerPeriod timer_period;
    Sleep(80);

    inject_lab::SharedState fallback{};
    fallback.magic = inject_lab::kMagic;
    fallback.version = inject_lab::kVersion;
    fallback.mode = inject_lab::kModeDodge;
    fallback.overlay_visible = 1;
    fallback.target_pid = GetCurrentProcessId();

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                      inject_lab::kSharedMemoryName);
    void* view = nullptr;
    inject_lab::SharedState* state = &fallback;
    bool mapped_shared = false;
    if (mapping != nullptr) {
        view = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                             sizeof(inject_lab::SharedState));
        if (view != nullptr) {
            auto* shared = reinterpret_cast<inject_lab::SharedState*>(view);
            if (shared->magic == inject_lab::kMagic && shared->version == inject_lab::kVersion) {
                state = shared;
                mapped_shared = true;
            }
        }
    }

    double target_fps = 60.0;
    if (const wchar_t* raw_fps = _wgetenv(L"COSINE_INJECT_FPS")) {
        const double parsed = std::wcstod(raw_fps, nullptr);
        if (parsed >= 15.0 && parsed <= 144.0) target_fps = parsed;
    }
    const double frame_interval = 1.0 / target_fps;

    PrankState prank;
    prank.pid = GetCurrentProcessId();
    prank.mode = inject_lab::kModeOff;
    double last_tick = now_seconds();
    double next_frame = 0.0;
    double next_target_check = 0.0;

    if (mapped_shared) InterlockedExchange(&state->payload_ready, 1);

    while (true) {
        if (!pump_thread_messages()) break;
        if (mapped_shared && InterlockedCompareExchange(&state->eject_requested, 0, 0) != 0) break;

        LONG desired_mode = mapped_shared ? InterlockedCompareExchange(&state->mode, 0, 0)
                                          : static_cast<LONG>(inject_lab::kModeDodge);
        if (desired_mode < inject_lab::kModeOff || desired_mode > inject_lab::kModeRainbow) {
            desired_mode = inject_lab::kModeDodge;
        }
        const LONG visible_flag = mapped_shared
            ? InterlockedCompareExchange(&state->overlay_visible, 0, 0)
            : 1;
        if (visible_flag == 0) desired_mode = inject_lab::kModeOff;

        const double now = now_seconds();
        const bool target_gone = prank.target == nullptr || !IsWindow(prank.target) ||
                                 !IsWindowVisible(prank.target);
        if (target_gone || now >= next_target_check) {
            const HWND next_target = find_main_window(prank.pid);
            next_target_check = now + 0.75;
            if (next_target != prank.target) {
                deactivate_mode(prank);
                prank.target = next_target;
                prank.mode = inject_lab::kModeOff;
                prank.has_base = false;
                prank.position_moved = false;
            }
        }

        if (prank.target == nullptr) {
            last_tick = now;
            next_frame = 0.0;
            Sleep(16);
            continue;
        }

        if (desired_mode != prank.mode) {
            if (desired_mode == inject_lab::kModeOff) {
                deactivate_mode(prank);
            } else {
                activate_mode(prank, desired_mode);
            }
        }

        if (prank.mode == inject_lab::kModeOff) {
            last_tick = now;
            next_frame = 0.0;
            Sleep(16);
            continue;
        }

        const double tick = now_seconds();
        float dt = static_cast<float>(tick - last_tick);
        last_tick = tick;
        dt = std::clamp(dt, 0.001f, 0.05f);
        prank.anim_time += static_cast<double>(dt);

        switch (prank.mode) {
            case inject_lab::kModeDodge:
                dodge_update(prank, static_cast<double>(dt));
                break;
            case inject_lab::kModeQuake:
                quake_update(prank, static_cast<double>(dt));
                break;
            case inject_lab::kModeJelly:
                jelly_update(prank, static_cast<double>(dt));
                break;
            case inject_lab::kModeRainbow:
                rainbow_update(prank, static_cast<double>(dt));
                break;
            default:
                break;
        }

        const double after = now_seconds();
        if (next_frame <= 0.0 || after - next_frame > frame_interval * 3.0) {
            next_frame = after;
        }
        next_frame += frame_interval;
        const double wait = next_frame - now_seconds();
        if (wait > 0.0015) {
            const DWORD sleep_ms = static_cast<DWORD>(wait * 1000.0);
            if (sleep_ms > 0) Sleep(sleep_ms);
        }
    }

    deactivate_mode(prank);
    if (mapped_shared) {
        InterlockedExchange(&state->payload_ready, 0);
    }
    if (view != nullptr) UnmapViewOfFile(view);
    if (mapping != nullptr) CloseHandle(mapping);
    if (instance_mutex != nullptr) {
        ReleaseMutex(instance_mutex);
        CloseHandle(instance_mutex);
    }
    return true;
}

DWORD WINAPI payload_thread(LPVOID)
{
    const HMODULE module = g_module;
    run_payload(module);
    FreeLibraryAndExitThread(module, 0);
    return 0;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
        HANDLE thread = CreateThread(nullptr, 0, payload_thread, nullptr, 0, nullptr);
        if (thread != nullptr) CloseHandle(thread);
    }
    return TRUE;
}
