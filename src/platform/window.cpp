#include "window.hpp"

#include <stdexcept>

namespace xel::backend
{
namespace
{
event::KeyCode map_key(int key)
{
    // A..Z 连续 按偏移一次映射
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
        return static_cast<event::KeyCode>(static_cast<int>(event::KeyCode::A)
                                           + (key - GLFW_KEY_A));
    }
    switch (key) {
        case GLFW_KEY_TAB:        return event::KeyCode::Tab;
        case GLFW_KEY_ENTER:      return event::KeyCode::Enter;
        case GLFW_KEY_KP_ENTER:   return event::KeyCode::KeypadEnter;
        case GLFW_KEY_SPACE:      return event::KeyCode::Space;
        case GLFW_KEY_BACKSPACE:  return event::KeyCode::Backspace;
        case GLFW_KEY_DELETE:     return event::KeyCode::Delete;
        case GLFW_KEY_LEFT:       return event::KeyCode::Left;
        case GLFW_KEY_RIGHT:      return event::KeyCode::Right;
        case GLFW_KEY_UP:         return event::KeyCode::Up;
        case GLFW_KEY_DOWN:       return event::KeyCode::Down;
        case GLFW_KEY_HOME:       return event::KeyCode::Home;
        case GLFW_KEY_END:        return event::KeyCode::End;
        case GLFW_KEY_PAGE_UP:    return event::KeyCode::PageUp;
        case GLFW_KEY_PAGE_DOWN:  return event::KeyCode::PageDown;
        case GLFW_KEY_ESCAPE:     return event::KeyCode::Escape;
        case GLFW_KEY_F1:         return event::KeyCode::F1;
        case GLFW_KEY_F2:         return event::KeyCode::F2;
        case GLFW_KEY_F3:         return event::KeyCode::F3;
        case GLFW_KEY_F4:         return event::KeyCode::F4;
        case GLFW_KEY_F5:         return event::KeyCode::F5;
        case GLFW_KEY_F6:         return event::KeyCode::F6;
        case GLFW_KEY_F7:         return event::KeyCode::F7;
        case GLFW_KEY_F8:         return event::KeyCode::F8;
        case GLFW_KEY_F9:         return event::KeyCode::F9;
        case GLFW_KEY_F10:        return event::KeyCode::F10;
        case GLFW_KEY_F11:        return event::KeyCode::F11;
        case GLFW_KEY_F12:        return event::KeyCode::F12;
        case GLFW_KEY_0:          return event::KeyCode::Digit0;
        case GLFW_KEY_1:          return event::KeyCode::Digit1;
        case GLFW_KEY_2:          return event::KeyCode::Digit2;
        case GLFW_KEY_3:          return event::KeyCode::Digit3;
        case GLFW_KEY_4:          return event::KeyCode::Digit4;
        case GLFW_KEY_5:          return event::KeyCode::Digit5;
        case GLFW_KEY_6:          return event::KeyCode::Digit6;
        case GLFW_KEY_7:          return event::KeyCode::Digit7;
        case GLFW_KEY_8:          return event::KeyCode::Digit8;
        case GLFW_KEY_9:          return event::KeyCode::Digit9;
        case GLFW_KEY_MINUS:      return event::KeyCode::Minus;
        case GLFW_KEY_EQUAL:      return event::KeyCode::Equal;
        case GLFW_KEY_LEFT_BRACKET:  return event::KeyCode::LeftBracket;
        case GLFW_KEY_RIGHT_BRACKET: return event::KeyCode::RightBracket;
        default:                  return event::KeyCode::Unknown;
    }
}

// A..Z 用上面的算术分支算 不走 switch；switch 里不可能列全它们
// 屏蔽 -Wswitch（MSVC 不认识这个 pragma 会报 C4068 所以包在 __GNUC__ 里）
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
        case event::KeyCode::Tab:         return GLFW_KEY_TAB;
        case event::KeyCode::Enter:       return GLFW_KEY_ENTER;
        case event::KeyCode::KeypadEnter: return GLFW_KEY_KP_ENTER;
        case event::KeyCode::Space:       return GLFW_KEY_SPACE;
        case event::KeyCode::Backspace:   return GLFW_KEY_BACKSPACE;
        case event::KeyCode::Delete:      return GLFW_KEY_DELETE;
        case event::KeyCode::Left:        return GLFW_KEY_LEFT;
        case event::KeyCode::Right:       return GLFW_KEY_RIGHT;
        case event::KeyCode::Up:          return GLFW_KEY_UP;
        case event::KeyCode::Down:        return GLFW_KEY_DOWN;
        case event::KeyCode::Home:        return GLFW_KEY_HOME;
        case event::KeyCode::End:         return GLFW_KEY_END;
        case event::KeyCode::PageUp:      return GLFW_KEY_PAGE_UP;
        case event::KeyCode::PageDown:    return GLFW_KEY_PAGE_DOWN;
        case event::KeyCode::Escape:      return GLFW_KEY_ESCAPE;
        case event::KeyCode::F1:          return GLFW_KEY_F1;
        case event::KeyCode::F2:          return GLFW_KEY_F2;
        case event::KeyCode::F3:          return GLFW_KEY_F3;
        case event::KeyCode::F4:          return GLFW_KEY_F4;
        case event::KeyCode::F5:          return GLFW_KEY_F5;
        case event::KeyCode::F6:          return GLFW_KEY_F6;
        case event::KeyCode::F7:          return GLFW_KEY_F7;
        case event::KeyCode::F8:          return GLFW_KEY_F8;
        case event::KeyCode::F9:          return GLFW_KEY_F9;
        case event::KeyCode::F10:         return GLFW_KEY_F10;
        case event::KeyCode::F11:         return GLFW_KEY_F11;
        case event::KeyCode::F12:         return GLFW_KEY_F12;
        case event::KeyCode::Digit0:      return GLFW_KEY_0;
        case event::KeyCode::Digit1:      return GLFW_KEY_1;
        case event::KeyCode::Digit2:      return GLFW_KEY_2;
        case event::KeyCode::Digit3:      return GLFW_KEY_3;
        case event::KeyCode::Digit4:      return GLFW_KEY_4;
        case event::KeyCode::Digit5:      return GLFW_KEY_5;
        case event::KeyCode::Digit6:      return GLFW_KEY_6;
        case event::KeyCode::Digit7:      return GLFW_KEY_7;
        case event::KeyCode::Digit8:      return GLFW_KEY_8;
        case event::KeyCode::Digit9:      return GLFW_KEY_9;
        case event::KeyCode::Minus:       return GLFW_KEY_MINUS;
        case event::KeyCode::Equal:       return GLFW_KEY_EQUAL;
        case event::KeyCode::LeftBracket: return GLFW_KEY_LEFT_BRACKET;
        case event::KeyCode::RightBracket: return GLFW_KEY_RIGHT_BRACKET;
        case event::KeyCode::Unknown:     break;
    }
    return GLFW_KEY_UNKNOWN;
}
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

event::Modifier map_mods(int mods)
{
    auto result = event::Modifier::None;
    if ((mods & GLFW_MOD_SHIFT) != 0)   result = result | event::Modifier::Shift;
    if ((mods & GLFW_MOD_CONTROL) != 0) result = result | event::Modifier::Control;
    if ((mods & GLFW_MOD_ALT) != 0)     result = result | event::Modifier::Alt;
    if ((mods & GLFW_MOD_SUPER) != 0)   result = result | event::Modifier::Super;
    return result;
}

int g_glfw_sessions = 0;
} // namespace

Window::Window(int width, int height, std::string name, bool visible)
: width_{width}, height_{height}, window_name_{name}
{
    if (g_glfw_sessions++ == 0) {
        glfwInit();
    }
    init_window(visible);
    init_callbacks();
}

Window::~Window()
{
    for (auto& [shape, cursor] : cursor_cache_) {
        glfwDestroyCursor(cursor);
    }
    cursor_cache_.clear();
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    if (--g_glfw_sessions == 0) {
        glfwTerminate();
    }
}

void Window::hide()
{
    if (window_ != nullptr) {
        glfwHideWindow(window_);
    }
}

void Window::init_window(bool visible)
{
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);
    window_ = glfwCreateWindow(width_, height_, window_name_.c_str(), nullptr, nullptr);
}

Window* Window::from_glfw(GLFWwindow* window)
{
    return static_cast<Window*>(glfwGetWindowUserPointer(window));
}

void Window::init_callbacks()
{
    glfwSetWindowUserPointer(window_, this);

    // 拖动缩放期间主循环被模态循环阻塞 只有这个回调能被调到
    glfwSetWindowRefreshCallback(window_, [](GLFWwindow* w) {
        Window* self = from_glfw(w);
        if (self != nullptr && self->refresh_handler_) self->refresh_handler_();
    });

    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* w, int width, int height) {
        from_glfw(w)->on_framebuffer_size(width, height);
    });
    glfwSetMouseButtonCallback(window_, [](GLFWwindow* w, int button, int action, int mods) {
        from_glfw(w)->on_mouse_button(button, action, mods);
    });
    glfwSetKeyCallback(window_, [](GLFWwindow* w, int key, int /*scancode*/, int action, int mods) {
        from_glfw(w)->on_key(key, action, mods);
    });
    glfwSetCharCallback(window_, [](GLFWwindow* w, unsigned int codepoint) {
        from_glfw(w)->on_char(codepoint);
    });
    glfwSetCursorPosCallback(window_, [](GLFWwindow* w, double mx, double my) {
        from_glfw(w)->on_cursor_pos(mx, my);
    });
    glfwSetScrollCallback(window_, [](GLFWwindow* w, double xoffset, double yoffset) {
        from_glfw(w)->on_scroll(xoffset, yoffset);
    });
}

void Window::on_framebuffer_size(int width, int height)
{
    set_framebuffer_size(width, height);
}

void Window::on_mouse_button(int button, int action, int mods)
{
    if (action != GLFW_PRESS && action != GLFW_RELEASE) return;
    event::InputEvent event;
    event.type = action == GLFW_PRESS
        ? event::InputEvent::Type::MouseButtonDown
        : event::InputEvent::Type::MouseButtonUp;
    event.mouse_button = button;
    event.mods = map_mods(mods); // 鼠标事件也带修饰键：Shift/Ctrl 追加选择靠它
    event.mouse_pos = window_to_logical(cursor_pos());
    pending_events_.push_back(event);
}

void Window::on_key(int key, int action, int mods)
{
    if (action != GLFW_PRESS && action != GLFW_RELEASE) return;
    event::InputEvent event;
    event.type = action == GLFW_PRESS
        ? event::InputEvent::Type::KeyDown
        : event::InputEvent::Type::KeyUp;
    event.key = map_key(key);
    event.mods = map_mods(mods);
    pending_events_.push_back(event);
}

void Window::on_char(unsigned int codepoint)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::CharInput;
    event.codepoint = static_cast<char32_t>(codepoint);
    pending_events_.push_back(event);
}

void Window::on_cursor_pos(double mx, double my)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::MouseMove;
    event.mouse_pos = window_to_logical(
        {static_cast<float>(mx), static_cast<float>(my)});
    pending_events_.push_back(event);
}

void Window::on_scroll(double xoffset, double yoffset)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::MouseScroll;
    event.scroll_delta_x = static_cast<float>(xoffset);
    event.scroll_delta = static_cast<float>(yoffset);
    if (glfwGetKey(window_, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS
        || glfwGetKey(window_, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS) {
        event.mods = event::Modifier::Shift;
    }
    event.mouse_pos = window_to_logical(cursor_pos());
    pending_events_.push_back(event);
}

void Window::poll()
{
    pending_events_.clear();
    glfwPollEvents();
}

glm::vec2 Window::take_viewport()
{
    viewport_pending_ = false;
    return viewport_;
}

bool Window::quit_requested() const
{
    return glfwWindowShouldClose(window_) != 0;
}

void Window::request_quit()
{
    glfwSetWindowShouldClose(window_, GLFW_TRUE);
}

void Window::cancel_quit()
{
    glfwSetWindowShouldClose(window_, GLFW_FALSE);
}

bool Window::key_down(event::KeyCode key) const
{
    const int glfw_key = glfw_key_of(key);
    if (glfw_key == GLFW_KEY_UNKNOWN) return false;
    return glfwGetKey(window_, glfw_key) == GLFW_PRESS;
}

void Window::set_framebuffer_size(int width, int height)
{
    width_ = width;
    height_ = height;
    framebuffer_resized_ = true;
    viewport_ = {static_cast<float>(width), static_cast<float>(height)};
    viewport_pending_ = width > 0 && height > 0;
}

VkExtent2D Window::get_extent() const
{
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    return {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
}

vulkan::FramebufferSize Window::framebuffer_size() const
{
    const VkExtent2D extent = get_extent();
    return {extent.width, extent.height};
}

bool Window::take_resize_flag()
{
    if (!framebuffer_resized_) return false;
    framebuffer_resized_ = false;
    return true;
}

VkSurfaceKHR Window::create_vulkan_surface(VkInstance instance) const
{
    VkSurfaceKHR raw = VK_NULL_HANDLE;
    if (glfwCreateWindowSurface(instance, window_, nullptr, &raw) != VK_SUCCESS) {
        throw std::runtime_error("[Vulkan] failed to create window surface (GLFW VK_ERROR)");
    }
    return raw;
}

std::vector<const char*> window_instance_extensions()
{
    uint32_t count = 0;
    const char** names = glfwGetRequiredInstanceExtensions(&count);
    if (names == nullptr) return {};
    return {names, names + count};
}

VkExtent2D Window::get_window_extent() const
{
    int width = 0;
    int height = 0;
    glfwGetWindowSize(window_, &width, &height);
    return {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
}

std::pair<float, float> Window::framebuffer_scale() const
{
    const VkExtent2D framebuffer = get_extent();
    const VkExtent2D window = get_window_extent();
    if (window.width == 0 || window.height == 0) return {1.0f, 1.0f};
    return {
        static_cast<float>(framebuffer.width) / static_cast<float>(window.width),
        static_cast<float>(framebuffer.height) / static_cast<float>(window.height)
    };
}

glm::vec2 Window::cursor_pos()
{
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window_, &x, &y);
    return {static_cast<float>(x), static_cast<float>(y)};
}

void Window::set_cursor(Cursor cursor)
{
    int shape = GLFW_ARROW_CURSOR;
    switch (cursor) {
        case Cursor::Arrow:      shape = GLFW_ARROW_CURSOR; break;
        case Cursor::ResizeEW:   shape = GLFW_RESIZE_EW_CURSOR; break;
        case Cursor::ResizeNS:   shape = GLFW_RESIZE_NS_CURSOR; break;
        case Cursor::ResizeNWSE: shape = GLFW_RESIZE_NWSE_CURSOR; break;
        case Cursor::ResizeNESW: shape = GLFW_RESIZE_NESW_CURSOR; break;
    }
    auto it = cursor_cache_.find(shape);
    if (it == cursor_cache_.end()) {
        it = cursor_cache_.emplace(shape, glfwCreateStandardCursor(shape)).first;
    }
    glfwSetCursor(window_, it->second);
}
} // namespace xel::backend
