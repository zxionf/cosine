// window_control：外部窗口置顶与描边颜色控制工具
// 独立 Win32 示例 不注入目标进程 不引用 cosine src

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

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

namespace
{
constexpr UINT kMsgPicked = WM_APP + 1;
constexpr UINT kMsgPickCancel = WM_APP + 2;
constexpr UINT_PTR kTimerPoll = 1;
constexpr UINT_PTR kTimerSmoke = 2;
constexpr COLORREF kDefaultBorder = 0xFFFFFFFFu;
constexpr COLORREF kInitialBorder = RGB(86, 200, 255);

enum ControlId : int
{
    kIdSelect = 101,
    kIdClear = 102,
    kIdTopMost = 103,
    kIdColorEnable = 104,
    kIdColorButton = 105,
    kIdRestore = 106,
    kIdInfo = 107,
    kIdHelp = 108,
    kIdStatus = 109,
};

struct AppState
{
    HWND hwnd = nullptr;
    HWND select_button = nullptr;
    HWND clear_button = nullptr;
    HWND topmost_check = nullptr;
    HWND color_check = nullptr;
    HWND color_button = nullptr;
    HWND restore_button = nullptr;
    HWND info_label = nullptr;
    HWND help_label = nullptr;
    HWND status_label = nullptr;
    HFONT font = nullptr;
    bool font_owned = false;
    std::wstring last_info;
    COLORREF custom_colors[16]{};

    HWND target = nullptr;
    bool original_topmost = false;
    bool has_original_border = false;
    COLORREF original_border = kDefaultBorder;
    COLORREF border_color = kInitialBorder;
    bool modified_topmost = false;
    bool modified_border = false;
    bool last_target_foreground = false;

    bool picking = false;
    HHOOK mouse_hook = nullptr;
    int dpi = 96;
    bool smoke_exit = false;
};

AppState g_app;

int scale_for(int dpi, int px)
{
    return std::max(1, MulDiv(px, dpi, 96));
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

int system_dpi()
{
    HDC dc = GetDC(nullptr);
    if (dc == nullptr) return 96;
    const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    return dpi > 0 ? dpi : 96;
}

void enable_dpi_awareness()
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using SetDpiContextFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn != nullptr && fn(reinterpret_cast<HANDLE>(-4))) return;
    }
    SetProcessDPIAware();
}

bool is_checked(HWND hwnd)
{
    return SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void set_checked(HWND hwnd, bool checked)
{
    SendMessageW(hwnd, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
}

std::wstring window_text(HWND hwnd)
{
    if (hwnd == nullptr) return {};
    const int length = GetWindowTextLengthW(hwnd);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(hwnd, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(std::max(0, copied)));
    return text;
}

std::wstring class_name(HWND hwnd)
{
    wchar_t buffer[256]{};
    const int length = GetClassNameW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    if (length <= 0) return {};
    return std::wstring(buffer, length);
}

void set_status(const wchar_t* text)
{
    if (g_app.status_label != nullptr) SetWindowTextW(g_app.status_label, text);
}

void update_fonts()
{
    if (g_app.font_owned && g_app.font != nullptr) DeleteObject(g_app.font);
    g_app.font = nullptr;
    g_app.font_owned = false;
    g_app.font = CreateFontW(-MulDiv(10, g_app.dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (g_app.font == nullptr) {
        g_app.font = CreateFontW(-MulDiv(10, g_app.dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
    if (g_app.font != nullptr) {
        g_app.font_owned = true;
    } else {
        g_app.font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }
    const HWND controls[] = {
        g_app.select_button, g_app.clear_button, g_app.topmost_check, g_app.color_check,
        g_app.color_button, g_app.restore_button, g_app.info_label, g_app.help_label,
        g_app.status_label,
    };
    for (HWND control : controls) {
        if (control != nullptr) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.font), TRUE);
        }
    }
}

void update_info()
{
    if (g_app.info_label == nullptr) return;
    wchar_t text[1024]{};
    if (g_app.target == nullptr || !IsWindow(g_app.target)) {
        swprintf(text, 1024,
                 L"目标窗口: 未选择\n点击“选择窗口”后点击任意窗口\n支持置顶和 Win11 DWM 边框颜色控制");
    } else {
        const std::wstring title = window_text(g_app.target);
        const std::wstring cls = class_name(g_app.target);
        DWORD pid = 0;
        GetWindowThreadProcessId(g_app.target, &pid);
        const bool current_topmost =
            (GetWindowLongPtrW(g_app.target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        swprintf(text, 1024,
                 L"目标窗口: %ls\n类名: %ls  |  PID: %lu  |  HWND: 0x%p\n原始置顶: %ls  |  当前置顶: %ls",
                 title.empty() ? L"(无标题)" : title.c_str(),
                 cls.empty() ? L"(未知)" : cls.c_str(), static_cast<unsigned long>(pid),
                 static_cast<void*>(g_app.target), g_app.original_topmost ? L"是" : L"否",
                 current_topmost ? L"是" : L"否");
    }
    if (g_app.last_info != text) {
        g_app.last_info = text;
        SetWindowTextW(g_app.info_label, text);
    }
}

void update_controls()
{
    const bool has_target = g_app.target != nullptr && IsWindow(g_app.target);
    EnableWindow(g_app.topmost_check, has_target);
    EnableWindow(g_app.color_check, has_target);
    EnableWindow(g_app.color_button, has_target);
    EnableWindow(g_app.restore_button, has_target);
    EnableWindow(g_app.clear_button, has_target);
    SetWindowTextW(g_app.select_button, g_app.picking ? L"取消选择 (Esc)" : L"选择窗口");
    update_info();
    if (g_app.color_button != nullptr) InvalidateRect(g_app.color_button, nullptr, TRUE);
}

void apply_topmost(bool enabled)
{
    if (g_app.target == nullptr || !IsWindow(g_app.target)) return;
    SetWindowPos(g_app.target, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    g_app.modified_topmost = true;
}

void apply_border(COLORREF color)
{
    if (g_app.target == nullptr || !IsWindow(g_app.target)) return;
    const HRESULT hr = DwmSetWindowAttribute(g_app.target, DWMWA_BORDER_COLOR, &color, sizeof(color));
    if (SUCCEEDED(hr)) {
        g_app.modified_border = true;
    } else {
        set_status(L"当前窗口或系统不支持 DWM 描边颜色 需要 Windows 11");
    }
}

void restore_target_state(bool sync_controls)
{
    if (g_app.target != nullptr && IsWindow(g_app.target)) {
        if (g_app.modified_topmost) {
            SetWindowPos(g_app.target, g_app.original_topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0,
                         0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (g_app.modified_border) {
            const COLORREF color = g_app.has_original_border ? g_app.original_border : kDefaultBorder;
            DwmSetWindowAttribute(g_app.target, DWMWA_BORDER_COLOR, &color, sizeof(color));
        }
    }
    g_app.modified_topmost = false;
    g_app.modified_border = false;
    if (sync_controls && g_app.target != nullptr && IsWindow(g_app.target)) {
        set_checked(g_app.topmost_check, g_app.original_topmost);
        set_checked(g_app.color_check, false);
    }
}

void attach_target(HWND hwnd)
{
    if (hwnd == nullptr || hwnd == g_app.hwnd || !IsWindow(hwnd)) return;
    if (g_app.target != nullptr) {
        restore_target_state(false);
        g_app.target = nullptr;
    }
    g_app.target = hwnd;
    g_app.original_topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    g_app.has_original_border = false;
    g_app.original_border = kDefaultBorder;
    COLORREF original = kDefaultBorder;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &original, sizeof(original)))) {
        g_app.original_border = original;
        g_app.has_original_border = true;
    }
    g_app.modified_topmost = false;
    g_app.modified_border = false;
    g_app.last_target_foreground = false;
    set_checked(g_app.topmost_check, g_app.original_topmost);
    set_checked(g_app.color_check, false);
    wchar_t status[256]{};
    swprintf(status, 256, L"已选择窗口: %ls", window_text(hwnd).c_str());
    set_status(status);
    update_controls();
}

void detach_target(bool restore)
{
    if (g_app.target != nullptr) {
        if (restore) restore_target_state(false);
        g_app.target = nullptr;
    }
    g_app.modified_topmost = false;
    g_app.modified_border = false;
    g_app.last_target_foreground = false;
    g_app.original_topmost = false;
    g_app.has_original_border = false;
    set_checked(g_app.topmost_check, false);
    set_checked(g_app.color_check, false);
    set_status(L"已清除目标窗口");
    update_controls();
}

void end_picker(const wchar_t* message)
{
    if (g_app.mouse_hook != nullptr) {
        UnhookWindowsHookEx(g_app.mouse_hook);
        g_app.mouse_hook = nullptr;
    }
    if (g_app.picking) {
        g_app.picking = false;
        if (message != nullptr) set_status(message);
        update_controls();
    }
}

void begin_picker()
{
    if (g_app.picking) {
        end_picker(L"已取消选择窗口");
        return;
    }
    g_app.picking = true;
    g_app.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, [](int code, WPARAM wparam, LPARAM lparam) -> LRESULT {
        if (code == HC_ACTION) {
            if (wparam == WM_LBUTTONDOWN) {
                auto* info = reinterpret_cast<MSLLHOOKSTRUCT*>(lparam);
                HWND under = WindowFromPoint(info->pt);
                HWND root = under != nullptr ? GetAncestor(under, GA_ROOT) : nullptr;
                if (root != nullptr && root != g_app.hwnd) {
                    PostMessageW(g_app.hwnd, kMsgPicked, 0, reinterpret_cast<LPARAM>(root));
                    return 1;
                }
                return CallNextHookEx(g_app.mouse_hook, code, wparam, lparam);
            }
            if (wparam == WM_RBUTTONDOWN) {
                PostMessageW(g_app.hwnd, kMsgPickCancel, 0, 0);
                return 1;
            }
        }
        return CallNextHookEx(g_app.mouse_hook, code, wparam, lparam);
    }, GetModuleHandleW(nullptr), 0);
    if (g_app.mouse_hook == nullptr) {
        g_app.picking = false;
        set_status(L"安装鼠标选择钩子失败");
        update_controls();
        return;
    }
    set_status(L"请点击目标窗口 (右键或 Esc 取消)");
    update_controls();
}

void layout_controls(HWND hwnd)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    const int m = scale_for(g_app.dpi, 20);
    const int gap = scale_for(g_app.dpi, 12);
    const int btn_h = scale_for(g_app.dpi, 32);
    const int row_h = scale_for(g_app.dpi, 26);
    const int info_h = scale_for(g_app.dpi, 76);
    const int help_h = scale_for(g_app.dpi, 38);
    const int status_h = scale_for(g_app.dpi, 24);

    int y = scale_for(g_app.dpi, 16);
    if (g_app.info_label != nullptr) {
        MoveWindow(g_app.info_label, m, y, std::max(10, w - m * 2), info_h, TRUE);
    }
    y += info_h + gap;
    const int select_w = scale_for(g_app.dpi, 140);
    const int clear_w = scale_for(g_app.dpi, 100);
    if (g_app.select_button != nullptr) {
        MoveWindow(g_app.select_button, m, y, select_w, btn_h, TRUE);
    }
    if (g_app.clear_button != nullptr) {
        MoveWindow(g_app.clear_button, m + select_w + gap, y, clear_w, btn_h, TRUE);
    }
    y += btn_h + gap;
    if (g_app.topmost_check != nullptr) {
        MoveWindow(g_app.topmost_check, m, y, std::max(10, w - m * 2), row_h, TRUE);
    }
    y += row_h + scale_for(g_app.dpi, 4);
    if (g_app.color_check != nullptr) {
        MoveWindow(g_app.color_check, m, y, std::max(10, w - m * 2), row_h, TRUE);
    }
    y += row_h + scale_for(g_app.dpi, 8);
    const int color_w = scale_for(g_app.dpi, 240);
    const int restore_w = scale_for(g_app.dpi, 150);
    if (g_app.color_button != nullptr) {
        MoveWindow(g_app.color_button, m, y, color_w, btn_h, TRUE);
    }
    if (g_app.restore_button != nullptr) {
        MoveWindow(g_app.restore_button, m + color_w + gap, y, restore_w, btn_h, TRUE);
    }
    y += btn_h + gap;
    const int bottom_space = help_h + status_h + gap + scale_for(g_app.dpi, 10);
    if (g_app.help_label != nullptr) {
        MoveWindow(g_app.help_label, m, std::max(y, h - bottom_space), std::max(10, w - m * 2),
                   help_h, TRUE);
    }
    if (g_app.status_label != nullptr) {
        MoveWindow(g_app.status_label, m, h - scale_for(g_app.dpi, 10) - status_h,
                   std::max(10, w - m * 2), status_h, TRUE);
    }
}

void create_controls(HWND hwnd)
{
    const DWORD static_style = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX;
    g_app.info_label = CreateWindowExW(0, L"STATIC", L"", static_style, 0, 0, 10, 10, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInfo)),
                                       nullptr, nullptr);
    g_app.select_button = CreateWindowExW(
        0, L"BUTTON", L"选择窗口", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 10, 10,
        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSelect)), nullptr, nullptr);
    g_app.clear_button = CreateWindowExW(
        0, L"BUTTON", L"清除", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 10, 10,
        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdClear)), nullptr, nullptr);
    g_app.topmost_check = CreateWindowExW(
        0, L"BUTTON", L"始终置顶", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 10,
        10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTopMost)), nullptr, nullptr);
    g_app.color_check = CreateWindowExW(
        0, L"BUTTON", L"启用描边颜色", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0,
        10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdColorEnable)), nullptr,
        nullptr);
    g_app.color_button = CreateWindowExW(
        0, L"BUTTON", L"描边颜色", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10,
        10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdColorButton)), nullptr, nullptr);
    g_app.restore_button = CreateWindowExW(
        0, L"BUTTON", L"恢复窗口默认", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0,
        10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdRestore)), nullptr, nullptr);
    g_app.help_label = CreateWindowExW(
        0, L"STATIC",
        L"外部控制 不注入目标进程。置顶会持续监控 描边使用 Win11 DWM 属性。\n切换或退出时恢复目标窗口的置顶状态和边框颜色。",
        static_style, 0, 0, 10, 10, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdHelp)), nullptr, nullptr);
    g_app.status_label = CreateWindowExW(
        0, L"STATIC", L"等待选择窗口", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 10,
        10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStatus)), nullptr, nullptr);
    for (int i = 0; i < 16; ++i) g_app.custom_colors[i] = RGB(255, 255, 255);
    g_app.custom_colors[0] = g_app.border_color;
    update_fonts();
    update_controls();
}

void draw_color_button(const DRAWITEMSTRUCT* draw)
{
    if (draw == nullptr) return;
    RECT rc = draw->rcItem;
    HDC dc = draw->hDC;
    const bool disabled = (draw->itemState & ODS_DISABLED) != 0;
    const bool pressed = (draw->itemState & ODS_SELECTED) != 0;
    FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    UINT flags = DFCS_BUTTONPUSH;
    if (pressed) flags |= DFCS_PUSHED;
    if (disabled) flags |= DFCS_INACTIVE;
    DrawFrameControl(dc, &rc, DFC_BUTTON, flags);

    const int sw_h = std::max(8, static_cast<int>(rc.bottom - rc.top) - 12);
    const int sw_w = sw_h;
    RECT sw{rc.left + 10, rc.top + (rc.bottom - rc.top - sw_h) / 2,
            rc.left + 10 + sw_w, rc.top + (rc.bottom - rc.top + sw_h) / 2};
    HBRUSH fill = CreateSolidBrush(disabled ? GetSysColor(COLOR_GRAYTEXT) : g_app.border_color);
    FillRect(dc, &sw, fill);
    DeleteObject(fill);
    FrameRect(dc, &sw, GetSysColorBrush(COLOR_WINDOWFRAME));

    wchar_t label[128]{};
    swprintf(label, 128, L"描边颜色  #%02X%02X%02X", GetRValue(g_app.border_color),
             GetGValue(g_app.border_color), GetBValue(g_app.border_color));
    RECT text_rc = rc;
    text_rc.left = sw.right + 10;
    text_rc.right -= 8;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? GetSysColor(COLOR_GRAYTEXT) : GetSysColor(COLOR_BTNTEXT));
    HGDIOBJ old_font = SelectObject(dc, g_app.font);
    DrawTextW(dc, label, -1, &text_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, old_font);
    if (draw->itemState & ODS_FOCUS) {
        RECT focus = rc;
        InflateRect(&focus, -3, -3);
        DrawFocusRect(dc, &focus);
    }
}

void choose_border_color(HWND owner)
{
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.lpCustColors = g_app.custom_colors;
    cc.rgbResult = g_app.border_color;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return;
    g_app.border_color = cc.rgbResult;
    g_app.custom_colors[0] = g_app.border_color;
    set_checked(g_app.color_check, true);
    apply_border(g_app.border_color);
    if (g_app.target != nullptr) set_status(L"已更新描边颜色");
    if (g_app.color_button != nullptr) InvalidateRect(g_app.color_button, nullptr, TRUE);
    update_controls();
}

void poll_timer(HWND hwnd)
{
    if (g_app.picking && (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
        end_picker(L"已取消选择窗口");
    }
    if (g_app.target == nullptr) return;
    if (!IsWindow(g_app.target)) {
        g_app.target = nullptr;
        g_app.modified_topmost = false;
        g_app.modified_border = false;
        g_app.original_topmost = false;
        set_checked(g_app.topmost_check, false);
        set_checked(g_app.color_check, false);
        set_status(L"目标窗口已关闭");
        update_controls();
        return;
    }
    if (is_checked(g_app.topmost_check)) {
        const LONG_PTR ex_style = GetWindowLongPtrW(g_app.target, GWL_EXSTYLE);
        if ((ex_style & WS_EX_TOPMOST) == 0) apply_topmost(true);
    }
    const HWND foreground = GetForegroundWindow();
    const bool foreground_target = foreground != nullptr &&
        (foreground == g_app.target || GetAncestor(foreground, GA_ROOT) == g_app.target);
    if (foreground_target && !g_app.last_target_foreground) {
        if (is_checked(g_app.topmost_check)) apply_topmost(true);
        if (is_checked(g_app.color_check)) apply_border(g_app.border_color);
    }
    g_app.last_target_foreground = foreground_target;
    update_info();
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
        case WM_CREATE: {
            g_app.hwnd = hwnd;
            g_app.dpi = window_dpi(hwnd);
            create_controls(hwnd);
            layout_controls(hwnd);
            SetTimer(hwnd, kTimerPoll, 150, nullptr);
            if (const char* raw = std::getenv("COSINE_EXIT_AFTER")) {
                const double seconds = std::atof(raw);
                if (seconds > 0.0) {
                    g_app.smoke_exit = true;
                    SetTimer(hwnd, kTimerSmoke, static_cast<UINT>(seconds * 1000.0), nullptr);
                }
            }
            return 0;
        }
        case WM_SIZE:
            layout_controls(hwnd);
            return 0;
        case WM_DPICHANGED: {
            g_app.dpi = HIWORD(wparam);
            update_fonts();
            const RECT* suggested = reinterpret_cast<const RECT*>(lparam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            layout_controls(hwnd);
            update_controls();
            return 0;
        }
        case WM_CTLCOLORSTATIC:
            if (reinterpret_cast<HWND>(lparam) == g_app.status_label ||
                reinterpret_cast<HWND>(lparam) == g_app.help_label ||
                reinterpret_cast<HWND>(lparam) == g_app.info_label) {
                HDC dc = reinterpret_cast<HDC>(wparam);
                SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
                SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
            }
            break;
        case WM_DRAWITEM:
            if (reinterpret_cast<const DRAWITEMSTRUCT*>(lparam)->CtlID == kIdColorButton) {
                draw_color_button(reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
                return TRUE;
            }
            break;
        case WM_COMMAND: {
            const int id = LOWORD(wparam);
            switch (id) {
                case kIdSelect:
                    begin_picker();
                    return 0;
                case kIdClear:
                    detach_target(true);
                    return 0;
                case kIdTopMost:
                    if (HIWORD(wparam) == BN_CLICKED && g_app.target != nullptr) {
                        const bool enabled = is_checked(g_app.topmost_check);
                        apply_topmost(enabled);
                        set_status(enabled ? L"已置顶目标窗口" : L"已取消目标窗口置顶");
                        update_controls();
                    }
                    return 0;
                case kIdColorEnable:
                    if (HIWORD(wparam) == BN_CLICKED && g_app.target != nullptr) {
                        const bool enabled = is_checked(g_app.color_check);
                        if (enabled) {
                            apply_border(g_app.border_color);
                            if (g_app.modified_border) set_status(L"已启用描边颜色");
                        } else {
                            const COLORREF color = g_app.has_original_border
                                ? g_app.original_border : kDefaultBorder;
                            apply_border(color);
                            set_status(L"已恢复描边颜色");
                        }
                        update_controls();
                    }
                    return 0;
                case kIdColorButton:
                    if (HIWORD(wparam) == BN_CLICKED) {
                        choose_border_color(hwnd);
                    }
                    return 0;
                case kIdRestore:
                    if (HIWORD(wparam) == BN_CLICKED && g_app.target != nullptr) {
                        restore_target_state(true);
                        set_status(L"已恢复目标窗口原始状态");
                        update_controls();
                    }
                    return 0;
                default:
                    break;
            }
            break;
        }
        case kMsgPicked: {
            const HWND picked = reinterpret_cast<HWND>(lparam);
            end_picker(nullptr);
            attach_target(picked);
            return 0;
        }
        case kMsgPickCancel:
            end_picker(L"已取消选择窗口");
            return 0;
        case WM_TIMER:
            if (wparam == kTimerPoll) poll_timer(hwnd);
            if (wparam == kTimerSmoke) {
                KillTimer(hwnd, kTimerSmoke);
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_CLOSE:
            end_picker(nullptr);
            detach_target(true);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            end_picker(nullptr);
            if (g_app.target != nullptr) detach_target(true);
            KillTimer(hwnd, kTimerPoll);
            if (g_app.font_owned && g_app.font != nullptr) {
                DeleteObject(g_app.font);
            }
            g_app.font = nullptr;
            g_app.font_owned = false;
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int)
{
    enable_dpi_awareness();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"CosineWindowControlDemo";
    if (RegisterClassExW(&wc) == 0) return 1;

    const int initial_dpi = system_dpi();
    RECT rect{0, 0, MulDiv(560, initial_dpi, 96), MulDiv(350, initial_dpi, 96)};
    AdjustWindowRectEx(&rect, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE,
                       WS_EX_APPWINDOW);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const int screen_w = GetSystemMetrics(SM_CXSCREEN);
    const int screen_h = GetSystemMetrics(SM_CYSCREEN);
    const int x = (screen_w - width) / 2;
    const int y = (screen_h - height) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Window Control — 置顶与描边控制",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, x, y,
                                width, height, nullptr, nullptr, instance, nullptr);
    if (hwnd == nullptr) return 1;
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
