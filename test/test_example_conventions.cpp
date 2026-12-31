// 阶段 5.5：实验示例统一规范
// 约束：示例落在 examples/ 下 有独立 CMake target；标准示例走 Application 不直接碰 GLFW/Win32；
// 独立 Win32 示例不引用 src 公共头并处理 COSINE_EXIT_AFTER
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

namespace fs = std::filesystem;

namespace
{
int g_failed = 0;

void check(bool ok, const std::string& name)
{
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", name.c_str());
    ++g_failed;
}

std::string read_text(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool contains(const std::string& text, std::string_view needle)
{
    return text.find(needle) != std::string::npos;
}
} // namespace

int main()
{
#if defined(COSINE_SOURCE_DIR)
    const fs::path root = fs::path(COSINE_SOURCE_DIR).parent_path();
    const fs::path examples = root / "examples";
    const std::string cmake = read_text(examples / "CMakeLists.txt");
    const std::set<std::string> standalone = {
        "native_window",
        "window_control",
        "inject_lab",
        "inject_arcade",
        "pixel_lens",
    };

    for (const auto& entry : fs::directory_iterator(examples)) {
        if (!entry.is_directory()) continue;
        const std::string name = entry.path().filename().string();
        check(contains(cmake, "add_executable(" + name), "example has CMake target: " + name);

        bool has_sources = false;
        bool has_main_application = false;
        bool has_exit_after = false;
        for (const auto& file : fs::recursive_directory_iterator(entry.path())) {
            if (!file.is_regular_file()) continue;
            const std::string ext = file.path().extension().string();
            if (ext != ".cpp" && ext != ".hpp") continue;
            has_sources = true;
            const std::string text = read_text(file.path());
            check(!contains(text, "#include \"../src/") && !contains(text, "#include \"../../src/"),
                  "example does not include private src path: " + file.path().string());
            check(!contains(text, "#include <GLFW/"),
                  "example does not include GLFW directly: " + file.path().string());
            if (file.path().filename() == "main.cpp") {
                if (contains(text, "xel_application.hpp") && contains(text, "Application")) {
                    has_main_application = true;
                }
            }
            if (contains(text, "COSINE_EXIT_AFTER")) has_exit_after = true;
        }
        if (!has_sources) continue;
        if (standalone.contains(name)) {
            bool isolated = true;
            for (const auto& file : fs::recursive_directory_iterator(entry.path())) {
                if (!file.is_regular_file()) continue;
                const std::string ext = file.path().extension().string();
                if (ext != ".cpp" && ext != ".hpp") continue;
                const std::string text = read_text(file.path());
                if (contains(text, "#include \"xel_application.hpp\"") ||
                    contains(text, "#include \"ui/") || contains(text, "#include \"platform/") ||
                    contains(text, "#include \"backend/")) {
                    isolated = false;
                }
            }
            check(isolated, "standalone Win32 example stays isolated: " + name);
            check(has_exit_after, "standalone example handles COSINE_EXIT_AFTER: " + name);
        } else {
            check(fs::exists(entry.path() / "main.cpp"), "standard example has main.cpp: " + name);
            check(has_main_application,
                  "standard example uses Application (no direct window shell): " + name);
            check(!contains(cmake, "add_executable(" + name + " WIN32"),
                  "standard example is not forced WIN32 subsystem: " + name);
        }
    }

    // 产品层视觉约束：旧硬编码颜色/尺寸不得回流；主要标签字号走主题
    const fs::path product = root / "src" / "cosine";
    const char* banned[] = {"0x69A7FF", "0x7BD88F", "0x20262F", "0xFFFFFF",
                            "kToolbarHeight = 30", "kHeaderHeight = 28"};
    if (fs::exists(product)) {
        for (const auto& file : fs::recursive_directory_iterator(product)) {
            if (!file.is_regular_file()) continue;
            const std::string ext = file.path().extension().string();
            if (ext != ".cpp" && ext != ".hpp") continue;
            const std::string text = read_text(file.path());
            for (const char* needle : banned) {
                check(!contains(text, needle),
                      std::string("product code avoids hardcoded visual fallback '") + needle
                          + "': " + file.path().string());
            }
            std::istringstream in(text);
            std::string line;
            while (std::getline(in, line)) {
                if (!contains(line, "Label>(") && !contains(line, "ui::Label ")) continue;
                for (const char* bad_size : {", 12.0f)", ", 14.0f)", ", 15.0f)",
                                              ", 16.0f)", ", 18.0f)", ", 20.0f)"}) {
                    check(!contains(line, bad_size),
                          "product label size follows theme tokens: " + file.path().string());
                }
            }
        }
    }
#endif
    if (g_failed != 0) {
        std::fprintf(stderr, "example conventions failed: %d\n", g_failed);
        return 1;
    }
    std::printf("example conventions passed\n");
    return 0;
}
