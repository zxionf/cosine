// 阶段 5.2：平台服务抽象 / 窗口后端选择 / 公共头与独立示例隔离测试
#include "platform/platform.hpp"
#include "platform/window.hpp"

#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

namespace
{
int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

void set_env(const char* name, const char* value)
{
#if defined(_WIN32)
    _putenv_s(name, value == nullptr ? "" : value);
#else
    if (value == nullptr) unsetenv(name);
    else setenv(name, value, 1);
#endif
}

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct FakeServices final : xel::platform::SystemServices
{
    mutable std::string clipboard;
    mutable xel::platform::SystemTheme theme = xel::platform::SystemTheme::Dark;
    mutable xel::platform::FileDialogOptions last_open;
    mutable xel::platform::FileDialogOptions last_save;
    xel::platform::FileDialogResult open_result{true, true, "/virtual/open.cos"};
    xel::platform::FileDialogResult save_result{true, true, "/virtual/save.cos"};

    bool clipboard_get(std::string& out) const override
    {
        out = clipboard;
        return true;
    }
    bool clipboard_set(std::string_view text) const override
    {
        clipboard = std::string(text);
        return true;
    }
    xel::platform::SystemTheme system_theme() const override { return theme; }
    xel::platform::FileDialogResult open_file(
        const xel::platform::FileDialogOptions& options) const override
    {
        last_open = options;
        return open_result;
    }
    xel::platform::FileDialogResult save_file(
        const xel::platform::FileDialogOptions& options) const override
    {
        last_save = options;
        return save_result;
    }
};

void test_system_services_injection()
{
    auto fake_owner = std::make_unique<FakeServices>();
    FakeServices* fake = fake_owner.get();
    xel::platform::set_system_services(std::move(fake_owner));

    check(xel::platform::clipboard_set_text("cosine clipboard"), "fake clipboard set");
    std::string copied;
    check(xel::platform::clipboard_get_text(copied) && copied == "cosine clipboard",
          "fake clipboard get");
    check(xel::platform::system_theme() == xel::platform::SystemTheme::Dark,
          "fake system theme");

    xel::platform::FileDialogOptions options;
    options.title = "Open Test";
    options.filters = {{"Cos Files", "*.cos"}};
    const auto opened = xel::platform::open_file_dialog(options);
    check(opened.supported && opened.accepted && opened.path == "/virtual/open.cos",
          "fake open file dialog");
    check(fake->last_open.title == "Open Test" &&
              fake->last_open.filters.size() == 1 &&
              fake->last_open.filters[0].patterns == "*.cos",
          "file dialog options forwarded");

    options.title = "Save Test";
    options.default_extension = "cos";
    const auto saved = xel::platform::save_file_dialog(options);
    check(saved.accepted && saved.path == "/virtual/save.cos" &&
              fake->last_save.default_extension == "cos",
          "fake save file dialog");
    xel::platform::reset_system_services();
}

void test_window_backends()
{
    set_env("COSINE_WINDOW_BACKEND", nullptr);
    xel::platform::set_window_backend_preference(xel::platform::WindowBackendPreference::Glfw);
    try {
        xel::backend::Window window(64, 64, "platform glfw window", false);
        check(std::string(window.backend_name()) == "glfw", "glfw backend selectable");
        window.poll();
        const auto extent = window.get_extent();
        check(extent.width > 0 || window.framebuffer_scale().first > 0.0f,
              "glfw window extent available");
        window.set_window_size(80, 64);
        window.poll();
        window.set_ime_active(true);
        window.set_ime_cursor_area({12.0f, 20.0f}, {1.0f, 22.0f});
        window.set_ime_active(false);
        window.request_quit();
        check(window.quit_requested(), "glfw quit requested");
        window.cancel_quit();
        check(!window.quit_requested(), "glfw quit canceled");
        window.set_cursor(xel::backend::Window::Cursor::ResizeEW);
        window.hide();
        const auto extensions = xel::backend::window_instance_extensions();
        check(!extensions.empty(), "glfw instance extensions available");
    } catch (const std::exception& error) {
        check(false, ("glfw window creation failed: " + std::string(error.what())).c_str());
    }

#if defined(_WIN32)
    xel::platform::set_window_backend_preference(xel::platform::WindowBackendPreference::Win32);
    try {
        xel::backend::Window window(64, 64, "platform win32 window", false);
        check(std::string(window.backend_name()) == "win32", "win32 backend selectable");
        window.poll();
        const auto extent = window.get_extent();
        check(extent.width > 0 && extent.height > 0, "win32 window extent available");
        window.set_window_size(96, 72);
        window.poll();
        window.set_ime_active(true);
        window.set_ime_cursor_area({12.0f, 20.0f}, {1.0f, 22.0f});
        window.set_ime_active(false);
        window.request_quit();
        check(window.quit_requested(), "win32 quit requested");
        window.cancel_quit();
        check(!window.quit_requested(), "win32 quit canceled");
        window.set_cursor(xel::backend::Window::Cursor::ResizeNS);
        window.hide();
        const auto extensions = xel::backend::window_instance_extensions();
        bool has_win32 = false;
        for (const char* name : extensions) {
            if (name != nullptr && std::string(name) == "VK_KHR_win32_surface") has_win32 = true;
        }
        check(has_win32, "win32 instance extensions available");
    } catch (const std::exception& error) {
        check(false, ("win32 window creation failed: " + std::string(error.what())).c_str());
    }
    // 环境变量可切换后端
    xel::platform::set_window_backend_preference(xel::platform::WindowBackendPreference::Glfw);
    set_env("COSINE_WINDOW_BACKEND", "win32");
    try {
        xel::backend::Window env_window(64, 64, "env win32 window", false);
        check(std::string(env_window.backend_name()) == "win32",
              "COSINE_WINDOW_BACKEND selects win32");
    } catch (const std::exception& error) {
        check(false, ("env win32 window failed: " + std::string(error.what())).c_str());
    }
    set_env("COSINE_WINDOW_BACKEND", nullptr);
#endif
    xel::platform::set_window_backend_preference(xel::platform::WindowBackendPreference::Auto);
}

void test_public_headers_are_platform_neutral()
{
#if defined(COSINE_SOURCE_DIR)
    const std::filesystem::path src = COSINE_SOURCE_DIR;
    int glfw_includes = 0;
    int win32_conditionals = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(src)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".hpp") continue;
        const std::string text = read_text(entry.path());
        if (text.find("#include <GLFW/") != std::string::npos) ++glfw_includes;
        if (text.find("#if defined(_WIN32)") != std::string::npos ||
            text.find("#ifdef _WIN32") != std::string::npos) {
            ++win32_conditionals;
        }
    }
    check(glfw_includes == 0, "public headers do not include GLFW directly");
    check(win32_conditionals == 0, "public headers do not gate on _WIN32 directly");

    // 独立 Win32 示例不引用 cosine src 公共装配
    const char* isolated_dirs[] = {"examples/native_window", "examples/window_control",
                                   "examples/inject_lab", "examples/inject_arcade",
                                   "examples/pixel_lens"};
    int isolated_hits = 0;
    for (const char* dir_name : isolated_dirs) {
        const std::filesystem::path dir = src.parent_path() / dir_name;
        if (!std::filesystem::exists(dir)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;
            if (entry.path().extension() != ".cpp" && entry.path().extension() != ".hpp") {
                continue;
            }
            const std::string text = read_text(entry.path());
            if (text.find("#include \"xel_application.hpp\"") != std::string::npos ||
                text.find("#include \"platform/") != std::string::npos ||
                text.find("#include \"ui/") != std::string::npos ||
                text.find("#include \"backend/") != std::string::npos) {
                ++isolated_hits;
                std::fprintf(stderr, "isolated example includes src header: %s\n",
                             entry.path().string().c_str());
            }
        }
    }
    check(isolated_hits == 0, "native Win32 examples stay isolated from src");
#endif
}
} // namespace

int main()
{
    test_system_services_injection();
    test_window_backends();
    test_public_headers_are_platform_neutral();
    if (g_failures != 0) {
        std::fprintf(stderr, "platform service tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("platform service tests passed\n");
    return 0;
}
