#include "platform/window_backend.hpp"

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <imm.h>
#endif

#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace xel::platform
{
namespace
{
event::KeyCode map_key(int key)
{
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
        return static_cast<event::KeyCode>(static_cast<int>(event::KeyCode::A) +
                                           (key - GLFW_KEY_A));
    }
    switch (key) {
        case GLFW_KEY_TAB: return event::KeyCode::Tab;
        case GLFW_KEY_ENTER: return event::KeyCode::Enter;
        case GLFW_KEY_KP_ENTER: return event::KeyCode::KeypadEnter;
        case GLFW_KEY_SPACE: return event::KeyCode::Space;
        case GLFW_KEY_BACKSPACE: return event::KeyCode::Backspace;
        case GLFW_KEY_DELETE: return event::KeyCode::Delete;
        case GLFW_KEY_LEFT: return event::KeyCode::Left;
        case GLFW_KEY_RIGHT: return event::KeyCode::Right;
        case GLFW_KEY_UP: return event::KeyCode::Up;
        case GLFW_KEY_DOWN: return event::KeyCode::Down;
        case GLFW_KEY_HOME: return event::KeyCode::Home;
        case GLFW_KEY_END: return event::KeyCode::End;
        case GLFW_KEY_PAGE_UP: return event::KeyCode::PageUp;
        case GLFW_KEY_PAGE_DOWN: return event::KeyCode::PageDown;
        case GLFW_KEY_ESCAPE: return event::KeyCode::Escape;
        case GLFW_KEY_F1: return event::KeyCode::F1;
        case GLFW_KEY_F2: return event::KeyCode::F2;
        case GLFW_KEY_F3: return event::KeyCode::F3;
        case GLFW_KEY_F4: return event::KeyCode::F4;
        case GLFW_KEY_F5: return event::KeyCode::F5;
        case GLFW_KEY_F6: return event::KeyCode::F6;
        case GLFW_KEY_F7: return event::KeyCode::F7;
        case GLFW_KEY_F8: return event::KeyCode::F8;
        case GLFW_KEY_F9: return event::KeyCode::F9;
        case GLFW_KEY_F10: return event::KeyCode::F10;
        case GLFW_KEY_F11: return event::KeyCode::F11;
        case GLFW_KEY_F12: return event::KeyCode::F12;
        case GLFW_KEY_0: return event::KeyCode::Digit0;
        case GLFW_KEY_1: return event::KeyCode::Digit1;
        case GLFW_KEY_2: return event::KeyCode::Digit2;
        case GLFW_KEY_3: return event::KeyCode::Digit3;
        case GLFW_KEY_4: return event::KeyCode::Digit4;
        case GLFW_KEY_5: return event::KeyCode::Digit5;
        case GLFW_KEY_6: return event::KeyCode::Digit6;
        case GLFW_KEY_7: return event::KeyCode::Digit7;
        case GLFW_KEY_8: return event::KeyCode::Digit8;
        case GLFW_KEY_9: return event::KeyCode::Digit9;
        case GLFW_KEY_MINUS: return event::KeyCode::Minus;
        case GLFW_KEY_EQUAL: return event::KeyCode::Equal;
        case GLFW_KEY_LEFT_BRACKET: return event::KeyCode::LeftBracket;
        case GLFW_KEY_RIGHT_BRACKET: return event::KeyCode::RightBracket;
        default: return event::KeyCode::Unknown;
    }
}

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wswitch"
#endif
int glfw_key_of(event::KeyCode key)
{
    if (key >= event::KeyCode::A && key <= event::KeyCode::Z) {
        return GLFW_KEY_A + (static_cast<int>(key) - static_cast<int>(event::KeyCode::A));
    }
    switch (key) {
        case event::KeyCode::Tab: return GLFW_KEY_TAB;
        case event::KeyCode::Enter: return GLFW_KEY_ENTER;
        case event::KeyCode::KeypadEnter: return GLFW_KEY_KP_ENTER;
        case event::KeyCode::Space: return GLFW_KEY_SPACE;
        case event::KeyCode::Backspace: return GLFW_KEY_BACKSPACE;
        case event::KeyCode::Delete: return GLFW_KEY_DELETE;
        case event::KeyCode::Left: return GLFW_KEY_LEFT;
        case event::KeyCode::Right: return GLFW_KEY_RIGHT;
        case event::KeyCode::Up: return GLFW_KEY_UP;
        case event::KeyCode::Down: return GLFW_KEY_DOWN;
        case event::KeyCode::Home: return GLFW_KEY_HOME;
        case event::KeyCode::End: return GLFW_KEY_END;
        case event::KeyCode::PageUp: return GLFW_KEY_PAGE_UP;
        case event::KeyCode::PageDown: return GLFW_KEY_PAGE_DOWN;
        case event::KeyCode::Escape: return GLFW_KEY_ESCAPE;
        case event::KeyCode::F1: return GLFW_KEY_F1;
        case event::KeyCode::F2: return GLFW_KEY_F2;
        case event::KeyCode::F3: return GLFW_KEY_F3;
        case event::KeyCode::F4: return GLFW_KEY_F4;
        case event::KeyCode::F5: return GLFW_KEY_F5;
        case event::KeyCode::F6: return GLFW_KEY_F6;
        case event::KeyCode::F7: return GLFW_KEY_F7;
        case event::KeyCode::F8: return GLFW_KEY_F8;
        case event::KeyCode::F9: return GLFW_KEY_F9;
        case event::KeyCode::F10: return GLFW_KEY_F10;
        case event::KeyCode::F11: return GLFW_KEY_F11;
        case event::KeyCode::F12: return GLFW_KEY_F12;
        case event::KeyCode::Digit0: return GLFW_KEY_0;
        case event::KeyCode::Digit1: return GLFW_KEY_1;
        case event::KeyCode::Digit2: return GLFW_KEY_2;
        case event::KeyCode::Digit3: return GLFW_KEY_3;
        case event::KeyCode::Digit4: return GLFW_KEY_4;
        case event::KeyCode::Digit5: return GLFW_KEY_5;
        case event::KeyCode::Digit6: return GLFW_KEY_6;
        case event::KeyCode::Digit7: return GLFW_KEY_7;
        case event::KeyCode::Digit8: return GLFW_KEY_8;
        case event::KeyCode::Digit9: return GLFW_KEY_9;
        case event::KeyCode::Minus: return GLFW_KEY_MINUS;
        case event::KeyCode::Equal: return GLFW_KEY_EQUAL;
        case event::KeyCode::LeftBracket: return GLFW_KEY_LEFT_BRACKET;
        case event::KeyCode::RightBracket: return GLFW_KEY_RIGHT_BRACKET;
        case event::KeyCode::Unknown: break;
    }
    return GLFW_KEY_UNKNOWN;
}
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

event::Modifier map_mods(int mods)
{
    auto result = event::Modifier::None;
    if ((mods & GLFW_MOD_SHIFT) != 0) result = result | event::Modifier::Shift;
    if ((mods & GLFW_MOD_CONTROL) != 0) result = result | event::Modifier::Control;
    if ((mods & GLFW_MOD_ALT) != 0) result = result | event::Modifier::Alt;
    if ((mods & GLFW_MOD_SUPER) != 0) result = result | event::Modifier::Super;
    return result;
}

std::pair<float, float> raw_cursor(GLFWwindow* window)
{
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window, &x, &y);
    return {static_cast<float>(x), static_cast<float>(y)};
}

class GlfwWindowBackend final : public WindowBackend
{
public:
    GlfwWindowBackend(const WindowConfig& config, WindowCallbacks callbacks)
    : callbacks_(std::move(callbacks))
    {
        if (g_sessions_++ == 0) glfwInit();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_VISIBLE, config.visible ? GLFW_TRUE : GLFW_FALSE);
        window_ = glfwCreateWindow(config.width, config.height, config.title.c_str(), nullptr,
                                   nullptr);
        if (window_ == nullptr) {
            if (--g_sessions_ == 0) glfwTerminate();
            throw std::runtime_error("failed to create GLFW window");
        }
        install_callbacks();
#if defined(_WIN32)
        install_ime();
#endif
    }

    ~GlfwWindowBackend() override
    {
        for (auto& [shape, cursor] : cursor_cache_) glfwDestroyCursor(cursor);
        cursor_cache_.clear();
#if defined(_WIN32)
        destroy_ime();
#endif
        if (window_ != nullptr) {
            glfwDestroyWindow(window_);
            window_ = nullptr;
        }
        if (--g_sessions_ == 0) glfwTerminate();
    }

    void poll() override
    {
        pending_.clear();
        glfwPollEvents();
    }

    std::vector<event::InputEvent> take_events() override
    {
        std::vector<event::InputEvent> out;
        out.swap(pending_);
        return out;
    }

    Extent framebuffer_extent() const override
    {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        return {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    }

    Extent window_extent() const override
    {
        int width = 0;
        int height = 0;
        glfwGetWindowSize(window_, &width, &height);
        return {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    }

    glm::vec2 cursor_pos() const override
    {
        const auto [x, y] = raw_cursor(window_);
        return {x, y};
    }

    void set_cursor(Cursor cursor) override
    {
        int shape = GLFW_ARROW_CURSOR;
        switch (cursor) {
            case Cursor::Arrow: shape = GLFW_ARROW_CURSOR; break;
            case Cursor::ResizeEW: shape = GLFW_RESIZE_EW_CURSOR; break;
            case Cursor::ResizeNS: shape = GLFW_RESIZE_NS_CURSOR; break;
            case Cursor::ResizeNWSE: shape = GLFW_RESIZE_NWSE_CURSOR; break;
            case Cursor::ResizeNESW: shape = GLFW_RESIZE_NESW_CURSOR; break;
        }
        auto it = cursor_cache_.find(shape);
        if (it == cursor_cache_.end()) {
            it = cursor_cache_.emplace(shape, glfwCreateStandardCursor(shape)).first;
        }
        glfwSetCursor(window_, it->second);
    }

    bool quit_requested() const override { return glfwWindowShouldClose(window_) != 0; }
    void request_quit() override { glfwSetWindowShouldClose(window_, GLFW_TRUE); }
    void cancel_quit() override { glfwSetWindowShouldClose(window_, GLFW_FALSE); }
    void hide() override { glfwHideWindow(window_); }

    bool key_down(event::KeyCode key) const override
    {
        const int glfw_key = glfw_key_of(key);
        if (glfw_key == GLFW_KEY_UNKNOWN) return false;
        return glfwGetKey(window_, glfw_key) == GLFW_PRESS;
    }

    void set_ime_active(bool active) override
    {
#if defined(_WIN32)
        if (hwnd_ == nullptr || default_ime_ == nullptr) return;
        if (active == ime_active_) return;
        if (active) {
            ImmAssociateContext(hwnd_, default_ime_);
        } else {
            if (HIMC previous = ImmAssociateContext(hwnd_, nullptr)) default_ime_ = previous;
            ime_composing_ = false;
        }
        ime_active_ = active;
#else
        (void)active;
#endif
    }

    void set_ime_cursor_area(glm::vec2 pos, glm::vec2 size) override
    {
#if defined(_WIN32)
        if (hwnd_ == nullptr) return;
        const int x = static_cast<int>(std::lround(pos.x));
        const int y = static_cast<int>(std::lround(pos.y));
        const int height = std::max(1, static_cast<int>(std::lround(size.y)));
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
#else
        (void)pos;
        (void)size;
#endif
    }

    void resize(int width, int height) override
    {
        glfwSetWindowSize(window_, width, height);
    }

    VkSurfaceKHR create_vulkan_surface(VkInstance instance) const override
    {
        VkSurfaceKHR raw = VK_NULL_HANDLE;
        if (glfwCreateWindowSurface(instance, window_, nullptr, &raw) != VK_SUCCESS) {
            throw std::runtime_error("[Vulkan] failed to create window surface (GLFW VK_ERROR)");
        }
        return raw;
    }

    std::vector<const char*> instance_extensions() const override
    {
        uint32_t count = 0;
        const char** names = glfwGetRequiredInstanceExtensions(&count);
        if (names == nullptr) return {};
        return {names, names + count};
    }

    const char* name() const override { return "glfw"; }

    int refresh_rate_hz() const override
    {
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        return mode != nullptr && mode->refreshRate > 0 ? mode->refreshRate : 60;
    }

private:
    static GlfwWindowBackend* from_glfw(GLFWwindow* window)
    {
        return static_cast<GlfwWindowBackend*>(glfwGetWindowUserPointer(window));
    }

    void push_mouse_button(int button, int action, int mods)
    {
        if (action != GLFW_PRESS && action != GLFW_RELEASE) return;
        event::InputEvent event;
        event.type = action == GLFW_PRESS ? event::InputEvent::Type::MouseButtonDown
                                          : event::InputEvent::Type::MouseButtonUp;
        event.mouse_button = button;
        event.mods = map_mods(mods);
        const auto [x, y] = raw_cursor(window_);
        event.mouse_pos = {x, y};
        pending_.push_back(event);
    }

    void push_key(int key, int action, int mods)
    {
        if (action != GLFW_PRESS && action != GLFW_RELEASE) return;
        event::InputEvent event;
        event.type = action == GLFW_PRESS ? event::InputEvent::Type::KeyDown
                                          : event::InputEvent::Type::KeyUp;
        event.key = map_key(key);
        event.mods = map_mods(mods);
        pending_.push_back(event);
    }

    void push_char(unsigned int codepoint)
    {
        event::InputEvent event;
        event.type = event::InputEvent::Type::CharInput;
        event.codepoint = static_cast<char32_t>(codepoint);
        pending_.push_back(event);
    }

    void push_cursor_pos(double mx, double my)
    {
        const glm::vec2 pos{static_cast<float>(mx), static_cast<float>(my)};
        // 同一轮 poll 内连续移动只保留最新位置
        if (!pending_.empty() && pending_.back().type == event::InputEvent::Type::MouseMove) {
            pending_.back().mouse_pos = pos;
            return;
        }
        event::InputEvent event;
        event.type = event::InputEvent::Type::MouseMove;
        event.mouse_pos = pos;
        pending_.push_back(event);
    }

    void push_scroll(double xoffset, double yoffset)
    {
        event::InputEvent event;
        event.type = event::InputEvent::Type::MouseScroll;
        event.scroll_delta_x = static_cast<float>(xoffset);
        event.scroll_delta = static_cast<float>(yoffset);
        if (glfwGetKey(window_, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
            glfwGetKey(window_, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS) {
            event.mods = event::Modifier::Shift;
        }
        const auto [x, y] = raw_cursor(window_);
        event.mouse_pos = {x, y};
        pending_.push_back(event);
    }

    void install_callbacks()
    {
        glfwSetWindowUserPointer(window_, this);
        glfwSetWindowRefreshCallback(window_, [](GLFWwindow* w) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr && self->callbacks_.refresh) self->callbacks_.refresh();
        });
        glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* w, int width, int height) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr && self->callbacks_.framebuffer_resized) {
                self->callbacks_.framebuffer_resized(width, height);
            }
        });
        glfwSetMouseButtonCallback(window_, [](GLFWwindow* w, int button, int action, int mods) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr) self->push_mouse_button(button, action, mods);
        });
        glfwSetKeyCallback(window_, [](GLFWwindow* w, int key, int, int action, int mods) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr) self->push_key(key, action, mods);
        });
        glfwSetCharCallback(window_, [](GLFWwindow* w, unsigned int codepoint) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr) self->push_char(codepoint);
        });
        glfwSetCursorPosCallback(window_, [](GLFWwindow* w, double mx, double my) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr) self->push_cursor_pos(mx, my);
        });
        glfwSetScrollCallback(window_, [](GLFWwindow* w, double xoffset, double yoffset) {
            GlfwWindowBackend* self = from_glfw(w);
            if (self != nullptr) self->push_scroll(xoffset, yoffset);
        });
    }

#if defined(_WIN32)
    static std::string wide_to_utf8(std::wstring_view text)
    {
        if (text.empty()) return {};
        const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                               static_cast<int>(text.size()), nullptr, 0,
                                               nullptr, nullptr);
        if (length <= 0) return {};
        std::string out(static_cast<std::size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                            length, nullptr, nullptr);
        return out;
    }

    static std::string read_ime_string(HIMC context, DWORD flag)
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

    void push_ime_preedit(std::string text)
    {
        event::InputEvent event;
        event.type = event::InputEvent::Type::ImePreedit;
        event.text = std::move(text);
        pending_.push_back(std::move(event));
    }

    void push_ime_commit(std::string text)
    {
        event::InputEvent event;
        event.type = event::InputEvent::Type::ImeCommit;
        event.text = std::move(text);
        pending_.push_back(std::move(event));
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

    static LRESULT CALLBACK ime_wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
    {
        auto* self = reinterpret_cast<GlfwWindowBackend*>(
            GetPropW(hwnd, L"CosineGlfwImeBackend"));
        if (self == nullptr || self->original_wndproc_ == nullptr) {
            return DefWindowProcW(hwnd, message, wparam, lparam);
        }
        switch (message) {
            case WM_IME_SETCONTEXT:
                lparam &= ~ISC_SHOWUICOMPOSITIONWINDOW;
                return CallWindowProcW(self->original_wndproc_, hwnd, message, wparam, lparam);
            case WM_IME_STARTCOMPOSITION:
                self->ime_composing_ = true;
                return 0;
            case WM_IME_COMPOSITION:
                self->handle_ime_composition(hwnd, lparam);
                return 0;
            case WM_IME_ENDCOMPOSITION:
                self->ime_composing_ = false;
                self->push_ime_preedit({});
                return 0;
            case WM_CHAR:
                if (self->ime_composing_) return 0;
                break;
            default:
                break;
        }
        return CallWindowProcW(self->original_wndproc_, hwnd, message, wparam, lparam);
    }

    void install_ime()
    {
        hwnd_ = glfwGetWin32Window(window_);
        if (hwnd_ == nullptr) return;
        SetPropW(hwnd_, L"CosineGlfwImeBackend", reinterpret_cast<HANDLE>(this));
        original_wndproc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&GlfwWindowBackend::ime_wnd_proc)));
        // IME 默认关闭，由焦点文本控件激活
        default_ime_ = ImmAssociateContext(hwnd_, nullptr);
    }

    void destroy_ime()
    {
        if (hwnd_ == nullptr) return;
        if (default_ime_ != nullptr) {
            ImmAssociateContext(hwnd_, default_ime_);
            default_ime_ = nullptr;
        }
        if (original_wndproc_ != nullptr) {
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(original_wndproc_));
            original_wndproc_ = nullptr;
        }
        RemovePropW(hwnd_, L"CosineGlfwImeBackend");
        hwnd_ = nullptr;
    }
#endif

    static int g_sessions_;

    GLFWwindow* window_ = nullptr;
#if defined(_WIN32)
    HWND hwnd_ = nullptr;
    WNDPROC original_wndproc_ = nullptr;
    HIMC default_ime_ = nullptr;
    bool ime_active_ = false;
    bool ime_composing_ = false;
#endif
    WindowCallbacks callbacks_;
    std::unordered_map<int, GLFWcursor*> cursor_cache_;
    std::vector<event::InputEvent> pending_;
};

int GlfwWindowBackend::g_sessions_ = 0;
} // namespace

std::unique_ptr<WindowBackend> create_glfw_window_backend(const WindowConfig& config,
                                                         WindowCallbacks callbacks)
{
    return std::make_unique<GlfwWindowBackend>(config, std::move(callbacks));
}

std::vector<const char*> glfw_window_instance_extensions()
{
    uint32_t count = 0;
    const char** names = glfwGetRequiredInstanceExtensions(&count);
    if (names == nullptr) return {};
    return {names, names + count};
}
} // namespace xel::platform
