// native_window：原生 Win32 窗口 + 自定义标题栏 + DWM 亚克力标题栏
// 不使用任何 cosine src 代码，只调用 Win32 / DWM / GDI 原生 API
//
// 环境变量：COSINE_EXIT_AFTER=秒（冒烟用，自动退出）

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
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <cstring>
#include <cstdint>

namespace
{
enum ButtonId
{
    kButtonMenu = 1,
    kButtonMinimize = 2,
    kButtonMaximize = 3,
    kButtonClose = 4,
};

struct ButtonInfo
{
    int id = 0;
    RECT rect{};
};

struct AppState
{
    HWND hwnd = nullptr;
    int dpi = 96;
    int hovered = 0;
    int pressed = 0;
    bool active = true;
    bool acrylic_ready = false;
    bool acrylic_wca_fallback = false;
    HFONT title_font = nullptr;
    HFONT body_font = nullptr;
    HFONT small_font = nullptr;
    ButtonInfo buttons[4]{};
    UINT_PTR exit_timer = 0;
    HDC dib_dc = nullptr;
    HBITMAP dib_bitmap = nullptr;
    HGDIOBJ dib_old = nullptr;
    void* dib_bits = nullptr;
    int dib_w = 0;
    int dib_h = 0;
};

AppState g_app;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_TRANSIENTWINDOW
#define DWMSBT_TRANSIENTWINDOW 3
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// Win10 1809+ 的 SetWindowCompositionAttribute 亚克力 fallback
enum AccentState : DWORD
{
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
};

struct AccentPolicy
{
    DWORD accent_state = 0;
    DWORD accent_flags = 0;
    DWORD gradient_color = 0;
    DWORD animation_id = 0;
};

struct WindowCompositionAttributeData
{
    DWORD attribute = 0;
    PVOID data = nullptr;
    SIZE_T size = 0;
};

constexpr DWORD kWCA_ACCENT_POLICY = 19;

using SetWindowCompositionAttributeFn =
    BOOL(WINAPI*)(HWND, WindowCompositionAttributeData*);

int scale_for(int dpi, int px)
{
    return std::max(1, MulDiv(px, dpi, 96));
}

int title_height()
{
    return scale_for(g_app.dpi, 44);
}

void destroy_fonts()
{
    if (g_app.title_font) DeleteObject(g_app.title_font);
    if (g_app.body_font) DeleteObject(g_app.body_font);
    if (g_app.small_font) DeleteObject(g_app.small_font);
    g_app.title_font = nullptr;
    g_app.body_font = nullptr;
    g_app.small_font = nullptr;
}

void create_fonts()
{
    destroy_fonts();
    const int dpi = g_app.dpi;
    g_app.title_font = CreateFontW(-MulDiv(13, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE,
                                    FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                    CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_app.body_font = CreateFontW(-MulDiv(12, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                   FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                   DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_app.small_font = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                   FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                   DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void layout_buttons(int client_width)
{
    const int dpi = g_app.dpi;
    const int th = title_height();
    const int caption_w = scale_for(dpi, 46);
    const int menu_w = scale_for(dpi, 40);
    const int gap = scale_for(dpi, 6);
    RECT menu_rect{scale_for(dpi, 8), 0, scale_for(dpi, 8) + menu_w, th};
    RECT close_rect{client_width - caption_w, 0, client_width, th};
    RECT max_rect{close_rect.left - caption_w, 0, close_rect.left, th};
    RECT min_rect{max_rect.left - caption_w, 0, max_rect.left, th};
    g_app.buttons[0] = {kButtonMenu, menu_rect};
    g_app.buttons[1] = {kButtonMinimize, min_rect};
    g_app.buttons[2] = {kButtonMaximize, max_rect};
    g_app.buttons[3] = {kButtonClose, close_rect};
    (void)gap;
}

int button_at(HWND hwnd, POINT client)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    layout_buttons(rc.right);
    for (const auto& b : g_app.buttons) {
        if (PtInRect(&b.rect, client)) return b.id;
    }
    return 0;
}

const ButtonInfo* button_by_id(int id)
{
    for (const auto& b : g_app.buttons) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

void invalidate_button(HWND hwnd, int id)
{
    if (const auto* b = button_by_id(id); b != nullptr) {
        InvalidateRect(hwnd, &b->rect, FALSE);
    }
}

bool call_wca_acrylic(HWND hwnd)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 == nullptr) return false;
    auto fn = reinterpret_cast<SetWindowCompositionAttributeFn>(
        GetProcAddress(user32, "SetWindowCompositionAttribute"));
    if (fn == nullptr) return false;
    AccentPolicy policy;
    policy.accent_state = ACCENT_ENABLE_ACRYLICBLURBEHIND;
    // 0xAABBGGRR 深色半透明着色 让标题栏控件文字可读
    policy.gradient_color = 0x99202428;
    policy.accent_flags = 0;
    WindowCompositionAttributeData data;
    data.attribute = kWCA_ACCENT_POLICY;
    data.data = &policy;
    data.size = sizeof(policy);
    return fn(hwnd, &data) != FALSE;
}

void apply_acrylic(HWND hwnd)
{
    // 扩展 DWM 帧到整个客户区 标题栏区域才能透出系统 backdrop
    MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    // Win11 22H2+：DWMWA_SYSTEMBACKDROP_TYPE = TRANSIENTWINDOW (Acrylic)
    DWORD backdrop = DWMSBT_TRANSIENTWINDOW;
    HRESULT hr = DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop,
                                       sizeof(backdrop));
    const bool dwm_ok = SUCCEEDED(hr);
    // 同时尝试 WCA 亚克力 部分 GDI 窗口在 Win11 上只有 WCA 能透出效果
    const bool wca_ok = call_wca_acrylic(hwnd);
    g_app.acrylic_ready = dwm_ok || wca_ok;
    g_app.acrylic_wca_fallback = !dwm_ok && wca_ok;
}

void paint_button(HDC dc, const ButtonInfo& button, bool hovered, bool pressed)
{
    const int s = g_app.dpi;
    RECT r = button.rect;
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int icon = scale_for(s, 5);
    const int pen_width = scale_for(s, 1);
    COLORREF color = RGB(232, 236, 244);
    if (!g_app.active) color = RGB(150, 156, 168);
    if (hovered) color = RGB(255, 255, 255);
    if (pressed) color = RGB(170, 180, 196);
    if (button.id == kButtonClose && (hovered || pressed)) color = RGB(255, 120, 110);
    HPEN pen = CreatePen(PS_SOLID, pen_width, color);
    HPEN old_pen = static_cast<HPEN>(SelectObject(dc, pen));
    auto line = [&](int x0, int y0, int x1, int y1) {
        MoveToEx(dc, x0, y0, nullptr);
        LineTo(dc, x1, y1);
    };
    switch (button.id) {
        case kButtonMenu: {
            const int arm = scale_for(s, 7);
            const int dy = scale_for(s, 4);
            line(cx - arm, cy - dy, cx + arm, cy - dy);
            line(cx - arm, cy, cx + arm, cy);
            line(cx - arm, cy + dy, cx + arm, cy + dy);
            break;
        }
        case kButtonMinimize:
            line(cx - icon, cy, cx + icon, cy);
            break;
        case kButtonMaximize: {
            RECT box{cx - icon, cy - icon, cx + icon, cy + icon};
            // 选中态恢复时画双层矩形 其余画单层
            if (IsZoomed(g_app.hwnd)) {
                RECT back{cx - icon + scale_for(s, 2), cy - icon - scale_for(s, 2),
                          cx + icon - scale_for(s, 2), cy + icon - scale_for(s, 2)};
                FrameRect(dc, &back, static_cast<HBRUSH>(GetStockObject(NULL_BRUSH)));
                HBRUSH frame = CreateSolidBrush(color);
                HBRUSH old = static_cast<HBRUSH>(SelectObject(dc, frame));
                RECT front{cx - icon - scale_for(s, 1), cy - icon + scale_for(s, 1),
                           cx + icon - scale_for(s, 1), cy + icon + scale_for(s, 1)};
                FrameRect(dc, &front, frame);
                SelectObject(dc, old);
                DeleteObject(frame);
            } else {
                HBRUSH frame = CreateSolidBrush(color);
                HBRUSH old = static_cast<HBRUSH>(SelectObject(dc, frame));
                FrameRect(dc, &box, frame);
                SelectObject(dc, old);
                DeleteObject(frame);
            }
            break;
        }
        case kButtonClose:
            line(cx - icon, cy - icon, cx + icon, cy + icon);
            line(cx + icon, cy - icon, cx - icon, cy + icon);
            break;
        default:
            break;
    }
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

void paint_titlebar(HWND hwnd, HDC dc, const RECT& client)
{
    layout_buttons(client.right);
    const int th = title_height();
    const int s = g_app.dpi;

    // DWM 扩展玻璃区域把纯黑当作透出区域；标题栏填黑后透出亚克力
    RECT bar{0, 0, client.right, th};
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &bar, black);
    DeleteObject(black);
    HGDIOBJ old_font = SelectObject(dc, g_app.title_font);
    const COLORREF text_color = g_app.active ? RGB(238, 242, 250) : RGB(150, 156, 168);
    SetTextColor(dc, text_color);
    SetBkMode(dc, TRANSPARENT);
    const int title_left = g_app.buttons[0].rect.right + scale_for(s, 10);
    const int title_right = g_app.buttons[1].rect.left - scale_for(s, 10);
    if (title_right > title_left) {
        RECT text_rect{title_left, 0, title_right, th};
        DrawTextW(dc, L"Native Win32 Window — Acrylic Titlebar", -1, &text_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    for (const auto& b : g_app.buttons) {
        paint_button(dc, b, g_app.hovered == b.id, g_app.pressed == b.id);
    }
    SelectObject(dc, old_font);

    // 标题栏底部细分隔线
    HPEN sep = CreatePen(PS_SOLID, scale_for(s, 1), g_app.active ? RGB(95, 110, 130)
                                                                 : RGB(62, 68, 78));
    HPEN old_pen = static_cast<HPEN>(SelectObject(dc, sep));
    MoveToEx(dc, 0, th - 1, nullptr);
    LineTo(dc, client.right, th - 1);
    SelectObject(dc, old_pen);
    DeleteObject(sep);
}

void paint_content(HWND hwnd, HDC dc, const RECT& client)
{
    const int th = title_height();
    const RECT body{0, th, client.right, client.bottom};
    if (body.bottom <= body.top) return;

    // 主体不透明深色区域 标题栏以外没有亚克力
    HBRUSH bg = CreateSolidBrush(RGB(19, 22, 27));
    FillRect(dc, &body, bg);
    DeleteObject(bg);

    const int s = g_app.dpi;
    const int pad = scale_for(s, 28);
    const int card_w = std::min(static_cast<int>(client.right) - pad * 2, scale_for(s, 680));
    const int card_h = scale_for(s, 210);
    RECT card{pad, th + pad, pad + std::max(10, card_w), th + pad + card_h};
    if (card.right > client.right - pad) card.right = client.right - pad;
    if (card.bottom > client.bottom - pad) card.bottom = client.bottom - pad;

    HBRUSH card_bg = CreateSolidBrush(RGB(29, 34, 43));
    HBRUSH card_border = CreateSolidBrush(RGB(66, 78, 96));
    FillRect(dc, &card, card_bg);
    FrameRect(dc, &card, card_border);
    DeleteObject(card_bg);
    DeleteObject(card_border);

    SetBkMode(dc, TRANSPARENT);
    const int inner = scale_for(s, 20);
    const int text_left = card.left + inner;
    const int text_right = card.right - inner;

    HGDIOBJ old_font = SelectObject(dc, g_app.body_font);
    SetTextColor(dc, RGB(238, 242, 250));
    RECT head{text_left, card.top + inner, text_right, card.top + inner + scale_for(s, 32)};
    DrawTextW(dc, L"原生 Win32 窗口 + DWM 亚克力标题栏", -1, &head,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(dc, g_app.small_font);
    SetTextColor(dc, RGB(168, 178, 194));
    const wchar_t* acrylic_text = g_app.acrylic_ready
        ? (g_app.acrylic_wca_fallback ? L"Acrylic 状态: 已启用 (SetWindowCompositionAttribute fallback)"
                                      : L"Acrylic 状态: 已启用 (DWMWA_SYSTEMBACKDROP_TYPE)")
        : L"Acrylic 状态: 当前系统不支持 使用普通半透明窗口";
    const wchar_t* lines[] = {
        acrylic_text,
        L"标题栏由自绘 GDI 图标按钮组成: 菜单 / 最小化 / 最大化 / 关闭",
        L"原生行为: WM_NCHITTEST 拖拽标题栏 · 双击标题栏最大化 · 窗口边缘缩放",
        L"标题栏背景不绘制 让 DWM Acrylic 透出 · 主体区域由 GDI 绘制",
    };
    int y = head.bottom + scale_for(s, 14);
    for (const wchar_t* line : lines) {
        RECT r{text_left, y, text_right, y + scale_for(s, 22)};
        DrawTextW(dc, line, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        y += scale_for(s, 26);
    }
    SelectObject(dc, old_font);
    (void)hwnd;
}

void perform_button_action(HWND hwnd, int id)
{
    switch (id) {
        case kButtonMenu:
            MessageBoxW(hwnd,
                        L"这里是自定义 Win32 标题栏。\n拖拽标题栏可移动窗口，双击切换最大化。",
                        L"Native Win32 Demo", MB_OK | MB_ICONINFORMATION);
            break;
        case kButtonMinimize:
            ShowWindow(hwnd, SW_MINIMIZE);
            break;
        case kButtonMaximize:
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            break;
        case kButtonClose:
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            break;
        default:
            break;
    }
}

void update_hover(HWND hwnd, POINT client)
{
    const int next = button_at(hwnd, client);
    if (next == g_app.hovered) return;
    const int old = g_app.hovered;
    g_app.hovered = next;
    invalidate_button(hwnd, old);
    invalidate_button(hwnd, next);
}

void update_cursor_from_screen(HWND hwnd)
{
    POINT screen{};
    GetCursorPos(&screen);
    ScreenToClient(hwnd, &screen);
    update_hover(hwnd, screen);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (screen.x < 0 || screen.y < 0 || screen.x >= rc.right || screen.y >= rc.bottom) {
        const int old = g_app.hovered;
        g_app.hovered = 0;
        invalidate_button(hwnd, old);
    }
}

LRESULT hit_test(HWND hwnd, LPARAM lParam, bool& is_caption)
{
    POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
    ScreenToClient(hwnd, &pt);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const bool zoomed = IsZoomed(hwnd) != FALSE;
    const int border = scale_for(g_app.dpi, 6);

    is_caption = false;
    if (!zoomed) {
        const bool left = pt.x < border;
        const bool right = pt.x >= rc.right - border;
        const bool top = pt.y < border;
        const bool bottom = pt.y >= rc.bottom - border;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
    }

    if (pt.y >= 0 && pt.y < title_height()) {
        if (button_at(hwnd, pt) == 0) {
            is_caption = true;
            return HTCAPTION;
        }
    }
    return HTCLIENT;
}

void toggle_maximize(HWND hwnd)
{
    ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

void release_dib()
{
    if (g_app.dib_dc != nullptr) {
        if (g_app.dib_old != nullptr) SelectObject(g_app.dib_dc, g_app.dib_old);
        DeleteDC(g_app.dib_dc);
        g_app.dib_dc = nullptr;
        g_app.dib_old = nullptr;
    }
    if (g_app.dib_bitmap != nullptr) {
        DeleteObject(g_app.dib_bitmap);
        g_app.dib_bitmap = nullptr;
    }
    g_app.dib_bits = nullptr;
    g_app.dib_w = 0;
    g_app.dib_h = 0;
}

bool ensure_dib(int width, int height)
{
    if (width <= 0 || height <= 0) return false;
    if (g_app.dib_dc != nullptr && g_app.dib_w == width && g_app.dib_h == height) return true;
    release_dib();
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    if (dc == nullptr) {
        DeleteObject(bitmap);
        return false;
    }
    g_app.dib_dc = dc;
    g_app.dib_bitmap = bitmap;
    g_app.dib_old = SelectObject(dc, bitmap);
    g_app.dib_bits = bits;
    g_app.dib_w = width;
    g_app.dib_h = height;
    return true;
}

void render_layered(HWND hwnd)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int width = static_cast<int>(rc.right - rc.left);
    const int height = static_cast<int>(rc.bottom - rc.top);
    if (width <= 0 || height <= 0) return;
    if (!ensure_dib(width, height)) return;

    std::memset(g_app.dib_bits, 0, static_cast<std::size_t>(width) * height * 4);
    paint_content(hwnd, g_app.dib_dc, rc);
    paint_titlebar(hwnd, g_app.dib_dc, rc);

    const int th = title_height();
    auto* pixels = static_cast<std::uint32_t*>(g_app.dib_bits);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::uint32_t& px = pixels[static_cast<std::size_t>(y) * width + x];
            if (y < th) {
                const std::uint32_t rgb = px & 0x00FFFFFFu;
                const int b = static_cast<int>(rgb & 0xFFu);
                const int g = static_cast<int>((rgb >> 8) & 0xFFu);
                const int r = static_cast<int>((rgb >> 16) & 0xFFu);
                const int alpha = std::max({b, g, r, 1});
                px = rgb | (static_cast<std::uint32_t>(alpha) << 24);
            } else {
                px |= 0xFF000000u;
            }
        }
    }

    RECT wr{};
    GetWindowRect(hwnd, &wr);
    POINT dst{wr.left, wr.top};
    SIZE size{width, height};
    POINT src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &dst, &size, g_app.dib_dc, &src, 0, &blend,
                        ULW_ALPHA);
}

void handle_wm_paint(HWND hwnd)
{
    PAINTSTRUCT ps{};
    BeginPaint(hwnd, &ps);
    EndPaint(hwnd, &ps);
    render_layered(hwnd);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_CREATE: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            layout_buttons(std::max<int>(1, rc.right));
            break;
        }
        case WM_DESTROY:
            destroy_fonts();
            release_dib();
            PostQuitMessage(0);
            return 0;
        case WM_ERASEBKGND:
            // 不擦背景 保留标题栏区域的透明 / 亚克力
            return 1;
        case WM_NCCALCSIZE: {
            if (wParam == FALSE) return DefWindowProcW(hwnd, msg, wParam, lParam);
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
            if (IsZoomed(hwnd)) {
                const int bx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                const int by = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                params->rgrc[0].left += bx;
                params->rgrc[0].right -= bx;
                params->rgrc[0].top += by;
                params->rgrc[0].bottom -= by;
            }
            return 0;
        }
        case WM_NCACTIVATE: {
            const bool active = wParam != FALSE;
            if (active != g_app.active) {
                g_app.active = active;
                RECT rc{};
                GetClientRect(hwnd, &rc);
                RECT bar{0, 0, rc.right, title_height()};
                InvalidateRect(hwnd, &bar, FALSE);
            }
            return TRUE;
        }
        case WM_ACTIVATE:
            g_app.active = LOWORD(wParam) != WA_INACTIVE;
            break;
        case WM_NCHITTEST: {
            bool caption = false;
            return hit_test(hwnd, lParam, caption);
        }
        case WM_NCLBUTTONDBLCLK: {
            bool caption = false;
            const LRESULT hit = hit_test(hwnd, lParam, caption);
            if (caption || hit == HTCAPTION) {
                toggle_maximize(hwnd);
                return 0;
            }
            break;
        }
        case WM_NCLBUTTONDOWN:
            // 交给系统原生标题栏拖拽循环
            break;
        case WM_NCMOUSEMOVE: {
            update_cursor_from_screen(hwnd);
            break;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSELEAVE: {
            const int old = g_app.hovered;
            g_app.hovered = 0;
            invalidate_button(hwnd, old);
            break;
        }
        case WM_MOUSEMOVE: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            update_hover(hwnd, pt);
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }
        case WM_LBUTTONDOWN: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            const int id = button_at(hwnd, pt);
            if (id != 0) {
                g_app.pressed = id;
                SetCapture(hwnd);
                invalidate_button(hwnd, id);
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP: {
            if (g_app.pressed == 0) break;
            const int pressed = g_app.pressed;
            g_app.pressed = 0;
            ReleaseCapture();
            invalidate_button(hwnd, pressed);
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            if (button_at(hwnd, pt) == pressed) {
                perform_button_action(hwnd, pressed);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (g_app.pressed != 0) {
                const int old = g_app.pressed;
                g_app.pressed = 0;
                invalidate_button(hwnd, old);
            }
            break;
        case WM_SIZE:
            render_layered(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_PAINT:
            handle_wm_paint(hwnd);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = scale_for(g_app.dpi, 640);
            info->ptMinTrackSize.y = scale_for(g_app.dpi, 420);
            return 0;
        }
        case WM_DPICHANGED: {
            g_app.dpi = HIWORD(wParam);
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            create_fonts();
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_DWMCOMPOSITIONCHANGED:
            apply_acrylic(hwnd);
            InvalidateRect(hwnd, nullptr, TRUE);
            break;
        case WM_TIMER:
            if (wParam == g_app.exit_timer) {
                PostQuitMessage(0);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int width_for_monitor(HMONITOR monitor)
{
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    return mi.rcWork.right - mi.rcWork.left;
}

int height_for_monitor(HMONITOR monitor)
{
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    return mi.rcWork.bottom - mi.rcWork.top;
}

void center_window(HWND hwnd, int width, int height)
{
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi)) return;
    const int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - width) / 2;
    const int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - height) / 2;
    SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int)
{
    // 尽量启用 Per-Monitor V2 DPI 感知
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using SetAwarenessFn = BOOL(WINAPI*)(void*);
        auto fn = reinterpret_cast<SetAwarenessFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn != nullptr) fn(reinterpret_cast<void*>(-4));
    }

    g_app.dpi = 96;
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(user32, "GetDpiForWindow"));
        (void)fn;
    }

    const wchar_t* class_name = L"CosineNativeAcrylicWindow";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = class_name;
    RegisterClassExW(&wc);

    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    const DWORD ex_style = WS_EX_APPWINDOW | WS_EX_LAYERED;
    const int width = 1120;
    const int height = 720;
    HWND hwnd = CreateWindowExW(ex_style, class_name, L"Native Win32 Acrylic Window",
                                style, CW_USEDEFAULT, CW_USEDEFAULT, width, height,
                                nullptr, nullptr, instance, nullptr);
    if (hwnd == nullptr) return 1;
    g_app.hwnd = hwnd;

    // 从窗口 DPI 初始化缩放
    {
        HDC screen_dc = GetDC(nullptr);
        if (screen_dc != nullptr) {
            g_app.dpi = GetDeviceCaps(screen_dc, LOGPIXELSX);
            ReleaseDC(nullptr, screen_dc);
        }
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto get_dpi = reinterpret_cast<GetDpiForWindowFn>(
                GetProcAddress(user32, "GetDpiForWindow"));
            if (get_dpi != nullptr) {
                UINT dpi = get_dpi(hwnd);
                if (dpi > 0) g_app.dpi = static_cast<int>(dpi);
            }
        }
    }
    create_fonts();
    center_window(hwnd, scale_for(g_app.dpi, width), scale_for(g_app.dpi, height));
    apply_acrylic(hwnd);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    render_layered(hwnd);
    UpdateWindow(hwnd);

    // Win11 backdrop 通常在窗口显示前后各调用一次更稳
    apply_acrylic(hwnd);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    // frame changed 可能重置 DWM backdrop 状态 再应用一次
    apply_acrylic(hwnd);

    if (const char* raw = std::getenv("COSINE_EXIT_AFTER")) {
        const float seconds = static_cast<float>(std::atof(raw));
        if (seconds > 0.0f) {
            g_app.exit_timer = 1;
            SetTimer(hwnd, g_app.exit_timer, static_cast<UINT>(seconds * 1000.0f), nullptr);
        }
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
