#if defined(_WIN32)

#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include "platform/window_backend.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <imm.h>
#include <vulkan/vulkan_win32.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace xel::platform
{
namespace
{
constexpr wchar_t kWindowClass[] = L"CosinePlatformWindow";

std::string wide_to_utf8(std::wstring_view text)
{
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length,
                        nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(std::string_view text)
{
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length);
    return out;
}

UINT window_dpi(HWND hwnd)
{
    using Fn = UINT(WINAPI*)(HWND);
    static Fn fn = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                               "GetDpiForWindow")));
    if (fn != nullptr && hwnd != nullptr) {
        const UINT dpi = fn(hwnd);
        if (dpi > 0) return dpi;
    }
    return 96;
}

event::Modifier modifiers_from_state(WPARAM flags, bool use_buttons)
{
    auto mods = event::Modifier::None;
    const bool shift = use_buttons ? (flags & MK_SHIFT) != 0
                                   : (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = use_buttons ? (flags & MK_CONTROL) != 0
                                  : (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = use_buttons ? false : (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool super = use_buttons ? false
                                   : ((GetKeyState(VK_LWIN) & 0x8000) != 0 ||
                                      (GetKeyState(VK_RWIN) & 0x8000) != 0);
    if (shift) mods = mods | event::Modifier::Shift;
    if (ctrl) mods = mods | event::Modifier::Control;
    if (alt) mods = mods | event::Modifier::Alt;
    if (super) mods = mods | event::Modifier::Super;
    return mods;
}

event::KeyCode map_virtual_key(WPARAM virtual_key)
{
    using K = event::KeyCode;
    if (virtual_key >= 'A' && virtual_key <= 'Z') {
        return static_cast<K>(static_cast<int>(K::A) + static_cast<int>(virtual_key - 'A'));
    }
    if (virtual_key >= '0' && virtual_key <= '9') {
        return static_cast<K>(static_cast<int>(K::Digit0) + static_cast<int>(virtual_key - '0'));
    }
    switch (virtual_key) {
        case VK_TAB: return K::Tab;
        case VK_RETURN: return K::Enter;
        case VK_SPACE: return K::Space;
        case VK_BACK: return K::Backspace;
        case VK_DELETE: return K::Delete;
        case VK_LEFT: return K::Left;
        case VK_RIGHT: return K::Right;
        case VK_UP: return K::Up;
        case VK_DOWN: return K::Down;
        case VK_HOME: return K::Home;
        case VK_END: return K::End;
        case VK_PRIOR: return K::PageUp;
        case VK_NEXT: return K::PageDown;
        case VK_ESCAPE: return K::Escape;
        case VK_F1: return K::F1;
        case VK_F2: return K::F2;
        case VK_F3: return K::F3;
        case VK_F4: return K::F4;
        case VK_F5: return K::F5;
        case VK_F6: return K::F6;
        case VK_F7: return K::F7;
        case VK_F8: return K::F8;
        case VK_F9: return K::F9;
        case VK_F10: return K::F10;
        case VK_F11: return K::F11;
        case VK_F12: return K::F12;
        case VK_OEM_MINUS: return K::Minus;
        case VK_OEM_PLUS: return K::Equal;
        case VK_OEM_4: return K::LeftBracket;
        case VK_OEM_6: return K::RightBracket;
        default: return K::Unknown;
    }
}

UINT_PTR virtual_key_of(event::KeyCode key)
{
    using K = event::KeyCode;
    if (key >= K::A && key <= K::Z) {
        return static_cast<UINT_PTR>('A' + static_cast<int>(key) - static_cast<int>(K::A));
    }
    if (key >= K::Digit0 && key <= K::Digit9) {
        return static_cast<UINT_PTR>('0' + static_cast<int>(key) - static_cast<int>(K::Digit0));
    }
    switch (key) {
        case K::Tab: return VK_TAB;
        case K::Enter: return VK_RETURN;
        case K::KeypadEnter: return VK_RETURN;
        case K::Space: return VK_SPACE;
        case K::Backspace: return VK_BACK;
        case K::Delete: return VK_DELETE;
        case K::Left: return VK_LEFT;
        case K::Right: return VK_RIGHT;
        case K::Up: return VK_UP;
        case K::Down: return VK_DOWN;
        case K::Home: return VK_HOME;
        case K::End: return VK_END;
        case K::PageUp: return VK_PRIOR;
        case K::PageDown: return VK_NEXT;
        case K::Escape: return VK_ESCAPE;
        case K::F1: return VK_F1;
        case K::F2: return VK_F2;
        case K::F3: return VK_F3;
        case K::F4: return VK_F4;
        case K::F5: return VK_F5;
        case K::F6: return VK_F6;
        case K::F7: return VK_F7;
        case K::F8: return VK_F8;
        case K::F9: return VK_F9;
        case K::F10: return VK_F10;
        case K::F11: return VK_F11;
        case K::F12: return VK_F12;
        case K::Minus: return VK_OEM_MINUS;
        case K::Equal: return VK_OEM_PLUS;
        case K::LeftBracket: return VK_OEM_4;
        case K::RightBracket: return VK_OEM_6;
        default: return 0;
    }
    return 0;
}

class Win32WindowBackend final : public WindowBackend
{
public:
    Win32WindowBackend(const WindowConfig& config, WindowCallbacks callbacks)
    : callbacks_(std::move(callbacks))
    {
        static bool dpi_initialized = false;
        if (!dpi_initialized) {
            SetProcessDPIAware();
            dpi_initialized = true;
        }
        hinstance_ = GetModuleHandleW(nullptr);
        ensure_class();
        const wchar_t* class_name = kWindowClass;
        const std::wstring title = utf8_to_wide(config.title);
        const DWORD style = WS_OVERLAPPEDWINDOW;
        const DWORD ex_style = 0;

        HDC screen = GetDC(nullptr);
        dpi_ = screen != nullptr ? static_cast<UINT>(GetDeviceCaps(screen, LOGPIXELSX)) : 96;
        if (screen != nullptr) ReleaseDC(nullptr, screen);
        if (dpi_ == 0) dpi_ = 96;

        RECT rect{};
        rect.right = static_cast<LONG>(std::lround(config.width * static_cast<double>(dpi_) / 96.0));
        rect.bottom = static_cast<LONG>(std::lround(config.height * static_cast<double>(dpi_) / 96.0));
        AdjustWindowRectEx(&rect, style, FALSE, ex_style);
        const int outer_w = rect.right - rect.left;
        const int outer_h = rect.bottom - rect.top;

        hwnd_ = CreateWindowExW(ex_style, class_name, title.c_str(), style,
                                CW_USEDEFAULT, CW_USEDEFAULT, outer_w, outer_h,
                                nullptr, nullptr, hinstance_, this);
        if (hwnd_ == nullptr) {
            throw std::runtime_error("failed to create Win32 window");
        }
        dpi_ = window_dpi(hwnd_);
        cursor_ = LoadCursorA(nullptr, IDC_ARROW);
        // IME 默认关闭，由焦点文本控件激活
        default_ime_ = ImmAssociateContext(hwnd_, nullptr);
        if (config.visible) {
            ShowWindow(hwnd_, SW_SHOW);
            UpdateWindow(hwnd_);
        }
    }

    ~Win32WindowBackend() override
    {
        if (hwnd_ != nullptr) {
            if (default_ime_ != nullptr) {
                ImmAssociateContext(hwnd_, default_ime_);
                default_ime_ = nullptr;
            }
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    void poll() override
    {
        pending_.clear();
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    std::vector<event::InputEvent> take_events() override
    {
        std::vector<event::InputEvent> out;
        out.swap(pending_);
        return out;
    }

    Extent framebuffer_extent() const override
    {
        if (hwnd_ == nullptr) return {};
        RECT rect{};
        GetClientRect(hwnd_, &rect);
        return {static_cast<std::uint32_t>(std::max<LONG>(0, rect.right - rect.left)),
                static_cast<std::uint32_t>(std::max<LONG>(0, rect.bottom - rect.top))};
    }

    Extent window_extent() const override
    {
        const Extent physical = framebuffer_extent();
        const double scale = static_cast<double>(dpi_) / 96.0;
        return {static_cast<std::uint32_t>(std::lround(physical.width / scale)),
                static_cast<std::uint32_t>(std::lround(physical.height / scale))};
    }

    glm::vec2 cursor_pos() const override
    {
        if (hwnd_ == nullptr) return {0.0f, 0.0f};
        POINT point{};
        GetCursorPos(&point);
        ScreenToClient(hwnd_, &point);
        return client_to_window(point.x, point.y);
    }

    void set_cursor(Cursor cursor) override
    {
        LPCSTR id = IDC_ARROW;
        switch (cursor) {
            case Cursor::Arrow: id = IDC_ARROW; break;
            case Cursor::ResizeEW: id = IDC_SIZEWE; break;
            case Cursor::ResizeNS: id = IDC_SIZENS; break;
            case Cursor::ResizeNWSE: id = IDC_SIZENWSE; break;
            case Cursor::ResizeNESW: id = IDC_SIZENESW; break;
        }
        cursor_ = LoadCursorA(nullptr, id);
        if (cursor_ != nullptr) SetCursor(cursor_);
    }

    bool quit_requested() const override { return quit_; }
    void request_quit() override { quit_ = true; }
    void cancel_quit() override { quit_ = false; }
    void hide() override { if (hwnd_ != nullptr) ShowWindow(hwnd_, SW_HIDE); }

    bool key_down(event::KeyCode key) const override
    {
        const UINT_PTR vk = virtual_key_of(key);
        if (vk == 0) return false;
        return (GetKeyState(static_cast<int>(vk)) & 0x8000) != 0;
    }

    void resize(int width, int height) override
    {
        if (hwnd_ == nullptr) return;
        RECT rect{};
        rect.right = static_cast<LONG>(std::lround(width * static_cast<double>(dpi_) / 96.0));
        rect.bottom = static_cast<LONG>(std::lround(height * static_cast<double>(dpi_) / 96.0));
        AdjustWindowRectEx(&rect, GetWindowLongW(hwnd_, GWL_STYLE), FALSE,
                           GetWindowLongW(hwnd_, GWL_EXSTYLE));
        SetWindowPos(hwnd_, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    VkSurfaceKHR create_vulkan_surface(VkInstance instance) const override
    {
        using Fn = PFN_vkCreateWin32SurfaceKHR;
        Fn create = reinterpret_cast<Fn>(
            vkGetInstanceProcAddr(instance, "vkCreateWin32SurfaceKHR"));
        if (create == nullptr) {
            throw std::runtime_error("[Vulkan] vkCreateWin32SurfaceKHR unavailable");
        }
        VkWin32SurfaceCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        info.hinstance = hinstance_;
        info.hwnd = hwnd_;
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (create(instance, &info, nullptr, &surface) != VK_SUCCESS) {
            throw std::runtime_error("[Vulkan] failed to create Win32 window surface");
        }
        return surface;
    }

    std::vector<const char*> instance_extensions() const override
    {
        return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    }

    void set_ime_active(bool active) override
    {
        if (hwnd_ == nullptr || default_ime_ == nullptr) return;
        if (active == ime_active_) return;
        if (active) {
            ImmAssociateContext(hwnd_, default_ime_);
        } else {
            if (HIMC previous = ImmAssociateContext(hwnd_, nullptr)) default_ime_ = previous;
            ime_composing_ = false;
        }
        ime_active_ = active;
    }

    void set_ime_cursor_area(glm::vec2 pos, glm::vec2 size) override
    {
        if (hwnd_ == nullptr) return;
        const double scale = static_cast<double>(dpi_ > 0 ? dpi_ : 96) / 96.0;
        const int x = static_cast<int>(std::lround(pos.x * scale));
        const int y = static_cast<int>(std::lround(pos.y * scale));
        const int height = std::max(1, static_cast<int>(std::lround(size.y * scale)));
        HIMC context = ImmGetContext(hwnd_);
        if (context == nullptr) return;
        COMPOSITIONFORM composition{};
        composition.dwStyle = CFS_POINT;
        composition.ptCurrentPos = POINT{x, y};
        ImmSetCompositionWindow(context, &composition);
        CANDIDATEFORM candidate{};
        candidate.dwIndex = 0;
        candidate.dwStyle = CFS_CANDIDATEPOS;
        candidate.ptCurrentPos = POINT{x, y + height};
        ImmSetCandidateWindow(context, &candidate);
        ImmReleaseContext(hwnd_, context);
    }

    const char* name() const override { return "win32"; }

    int refresh_rate_hz() const override
    {
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) != 0 &&
            mode.dmDisplayFrequency > 1) {
            return static_cast<int>(mode.dmDisplayFrequency);
        }
        return 60;
    }

private:
    static void ensure_class()
    {
        static bool registered = false;
        if (registered) return;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
        wc.lpfnWndProc = &Win32WindowBackend::wnd_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.lpszClassName = kWindowClass;
        if (RegisterClassExW(&wc) != 0) registered = true;
    }

    glm::vec2 client_to_window(int client_x, int client_y) const
    {
        const double scale = 96.0 / static_cast<double>(dpi_ > 0 ? dpi_ : 96);
        return {static_cast<float>(client_x * scale),
                static_cast<float>(client_y * scale)};
    }

    void push_mouse_move(WPARAM wparam, LPARAM lparam)
    {
        const glm::vec2 pos = client_to_window(static_cast<short>(lparam & 0xFFFF),
                                               static_cast<short>((lparam >> 16) & 0xFFFF));
        const event::Modifier mods = modifiers_from_state(wparam, true);
        // 同一轮 poll 内连续移动只保留最新位置 避免高频鼠标撑大事件队列
        if (!pending_.empty() && pending_.back().type == event::InputEvent::Type::MouseMove) {
            pending_.back().mouse_pos = pos;
            pending_.back().mods = mods;
            return;
        }
        event::InputEvent input;
        input.type = event::InputEvent::Type::MouseMove;
        input.mouse_pos = pos;
        input.mods = mods;
        pending_.push_back(input);
    }

    void push_mouse_button(bool down, int button, WPARAM wparam, LPARAM lparam)
    {
        event::InputEvent input;
        input.type = down ? event::InputEvent::Type::MouseButtonDown
                          : event::InputEvent::Type::MouseButtonUp;
        input.mouse_button = button;
        input.mouse_pos = client_to_window(static_cast<short>(lparam & 0xFFFF),
                                           static_cast<short>((lparam >> 16) & 0xFFFF));
        input.mods = modifiers_from_state(wparam, true);
        pending_.push_back(input);
    }

    void push_wheel(bool horizontal, WPARAM wparam, LPARAM lparam)
    {
        POINT point{};
        point.x = static_cast<short>(lparam & 0xFFFF);
        point.y = static_cast<short>((lparam >> 16) & 0xFFFF);
        ScreenToClient(hwnd_, &point);
        event::InputEvent input;
        input.type = event::InputEvent::Type::MouseScroll;
        input.mouse_pos = client_to_window(point.x, point.y);
        const float delta = static_cast<float>(
            static_cast<short>((wparam >> 16) & 0xFFFF) / WHEEL_DELTA);
        if (horizontal) input.scroll_delta_x = delta;
        else input.scroll_delta = delta;
        input.mods = modifiers_from_state(wparam, true);
        pending_.push_back(input);
    }

    void push_key(bool down, WPARAM wparam)
    {
        event::InputEvent input;
        input.type = down ? event::InputEvent::Type::KeyDown
                          : event::InputEvent::Type::KeyUp;
        input.key = map_virtual_key(wparam);
        input.mods = modifiers_from_state(0, false);
        pending_.push_back(input);
    }

    void push_ime_preedit(std::string text)
    {
        event::InputEvent input;
        input.type = event::InputEvent::Type::ImePreedit;
        input.text = std::move(text);
        pending_.push_back(std::move(input));
    }

    void push_ime_commit(std::string text)
    {
        event::InputEvent input;
        input.type = event::InputEvent::Type::ImeCommit;
        input.text = std::move(text);
        pending_.push_back(std::move(input));
    }

    std::string read_ime_string(HIMC context, DWORD flag) const
    {
        if (context == nullptr) return {};
        const LONG bytes = ImmGetCompositionStringW(context, flag, nullptr, 0);
        if (bytes <= 0) return {};
        std::wstring wide(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
        const LONG copied = ImmGetCompositionStringW(context, flag, wide.data(), bytes);
        if (copied <= 0) return {};
        wide.resize(static_cast<std::size_t>(copied) / sizeof(wchar_t));
        return wide_to_utf8(wide);
    }

    void handle_ime_composition(HWND hwnd, LPARAM lparam)
    {
        HIMC context = ImmGetContext(hwnd);
        if (context == nullptr) return;
        const bool has_result = (lparam & GCS_RESULTSTR) != 0;
        const bool has_composition = (lparam & GCS_COMPSTR) != 0;
        std::string composition;
        if (has_composition) composition = read_ime_string(context, GCS_COMPSTR);
        std::string result;
        if (has_result) result = read_ime_string(context, GCS_RESULTSTR);
        ImmReleaseContext(hwnd, context);
        if (has_composition && (!composition.empty() || !has_result)) {
            push_ime_preedit(std::move(composition));
        }
        if (has_result && !result.empty()) {
            push_ime_commit(std::move(result));
        }
    }

    void push_char(WPARAM wparam)
    {
        const char32_t value = static_cast<char32_t>(wparam);
        if (value >= 0xD800 && value <= 0xDBFF) {
            high_surrogate_ = value;
            return;
        }
        char32_t codepoint = value;
        if (value >= 0xDC00 && value <= 0xDFFF && high_surrogate_ != 0) {
            codepoint = 0x10000 + ((high_surrogate_ - 0xD800) << 10) + (value - 0xDC00);
            high_surrogate_ = 0;
        } else {
            high_surrogate_ = 0;
        }
        if (codepoint < 32) return;
        event::InputEvent input;
        input.type = event::InputEvent::Type::CharInput;
        input.codepoint = codepoint;
        pending_.push_back(input);
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
    {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
            if (create != nullptr) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                                  reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            }
        }
        auto* self = reinterpret_cast<Win32WindowBackend*>(
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self == nullptr) return DefWindowProcW(hwnd, message, wparam, lparam);
        return self->handle_message(hwnd, message, wparam, lparam);
    }

    LRESULT handle_message(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
    {
        switch (message) {
            case WM_CLOSE:
                quit_ = true;
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                BeginPaint(hwnd, &paint);
                EndPaint(hwnd, &paint);
                if (callbacks_.refresh) callbacks_.refresh();
                return 0;
            }
            case WM_SIZE: {
                const int width = static_cast<int>(LOWORD(lparam));
                const int height = static_cast<int>(HIWORD(lparam));
                if (callbacks_.framebuffer_resized) callbacks_.framebuffer_resized(width, height);
                return 0;
            }
            case WM_DPICHANGED: {
                dpi_ = HIWORD(wparam);
                const RECT* suggested = reinterpret_cast<const RECT*>(lparam);
                if (suggested != nullptr) {
                    SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                                 suggested->right - suggested->left,
                                 suggested->bottom - suggested->top,
                                 SWP_NOZORDER | SWP_NOACTIVATE);
                }
                return 0;
            }
            case WM_MOUSEMOVE:
                push_mouse_move(wparam, lparam);
                return 0;
            case WM_LBUTTONDOWN:
                SetCapture(hwnd);
                push_mouse_button(true, 0, wparam, lparam);
                return 0;
            case WM_LBUTTONUP:
                push_mouse_button(false, 0, wparam, lparam);
                if ((wparam & (MK_RBUTTON | MK_MBUTTON)) == 0) ReleaseCapture();
                return 0;
            case WM_RBUTTONDOWN:
                SetCapture(hwnd);
                push_mouse_button(true, 1, wparam, lparam);
                return 0;
            case WM_RBUTTONUP:
                push_mouse_button(false, 1, wparam, lparam);
                if ((wparam & (MK_LBUTTON | MK_MBUTTON)) == 0) ReleaseCapture();
                return 0;
            case WM_MBUTTONDOWN:
                SetCapture(hwnd);
                push_mouse_button(true, 2, wparam, lparam);
                return 0;
            case WM_MBUTTONUP:
                push_mouse_button(false, 2, wparam, lparam);
                if ((wparam & (MK_LBUTTON | MK_RBUTTON)) == 0) ReleaseCapture();
                return 0;
            case WM_MOUSEWHEEL:
                push_wheel(false, wparam, lparam);
                return 0;
            case WM_MOUSEHWHEEL:
                push_wheel(true, wparam, lparam);
                return 0;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                if ((lparam & (1LL << 30)) != 0) return 0;
                if (ime_composing_ || wparam == VK_PROCESSKEY) return 0;
                push_key(true, wparam);
                return 0;
            case WM_KEYUP:
            case WM_SYSKEYUP:
                if (ime_composing_ || wparam == VK_PROCESSKEY) return 0;
                push_key(false, wparam);
                return 0;
            case WM_CHAR:
                if (ime_composing_) return 0;
                push_char(wparam);
                return 0;
            case WM_IME_SETCONTEXT:
                lparam &= ~ISC_SHOWUICOMPOSITIONWINDOW;
                return DefWindowProcW(hwnd, message, wparam, lparam);
            case WM_IME_STARTCOMPOSITION:
                ime_composing_ = true;
                return 0;
            case WM_IME_COMPOSITION:
                handle_ime_composition(hwnd, lparam);
                return 0;
            case WM_IME_ENDCOMPOSITION:
                ime_composing_ = false;
                push_ime_preedit({});
                return 0;
            case WM_SETCURSOR:
                if (LOWORD(lparam) == HTCLIENT && cursor_ != nullptr) {
                    SetCursor(cursor_);
                    return TRUE;
                }
                break;
            default:
                break;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    HINSTANCE hinstance_ = nullptr;
    HWND hwnd_ = nullptr;
    HCURSOR cursor_ = nullptr;
    HIMC default_ime_ = nullptr;
    UINT dpi_ = 96;
    bool quit_ = false;
    bool ime_active_ = false;
    bool ime_composing_ = false;
    char32_t high_surrogate_ = 0;
    WindowCallbacks callbacks_;
    std::vector<event::InputEvent> pending_;
};
} // namespace

std::unique_ptr<WindowBackend> create_win32_window_backend(const WindowConfig& config,
                                                          WindowCallbacks callbacks)
{
    return std::make_unique<Win32WindowBackend>(config, std::move(callbacks));
}

std::vector<const char*> win32_window_instance_extensions()
{
    return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
}
} // namespace xel::platform
#endif
