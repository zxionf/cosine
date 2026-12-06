// ui_demo 结构契约测试 不需要窗口或 Vulkan
//
// 覆盖：
//   1. 注册表只有一个展示页
//   2. 外壳 顶栏 内容页 状态栏
//   3. 重复 show_section 不重建
//   4. 主题开关推进 context revision
//   5. 状态栏包含指标
#include "demo.hpp"

#include "ui/widgets/composites/debug_window.hpp"

#include "events/event.hpp"
#include "ui/system/ui_system.hpp"

#include <cstdio>
#include <set>
#include <string>

using namespace xel;

namespace
{
int g_passed = 0;
int g_failed = 0;

void check(bool ok, const std::string& name, const std::string& detail = std::string())
{
    if (ok) {
        ++g_passed;
        std::printf("ok      %s\n", name.c_str());
        return;
    }
    ++g_failed;
    std::printf("FAIL    %s -- %s\n", name.c_str(), detail.c_str());
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

struct Fixture
{
    std::unique_ptr<ui::UIRoot> root{std::make_unique<ui::UIRoot>(0.0f, 0.0f, 1200.0f, 800.0f)};
    ui::UISystem ui{std::move(root)};
    std::unique_ptr<demo::Demo> demo;

    Fixture() { demo = demo::create(*ui.root(), {}, {}, &ui); }
};
} // namespace

// 1) 注册表本身：可扩展性的前提是每条记录都完整
void test_section_registry()
{
    const auto& list = demo::section_list();
    check(!list.empty(), "registry is not empty");

    std::set<std::string> ids;
    int incomplete = 0;
    for (const auto& section : list) {
        if (section.id.empty() || section.title.empty() || section.build == nullptr) ++incomplete;
        ids.insert(section.id);
    }
    check(incomplete == 0, "every section has id/title/build",
          "incomplete=" + std::to_string(incomplete));
    check(ids.size() == list.size(), "section ids are unique",
          "unique=" + std::to_string(ids.size()) + " total=" + std::to_string(list.size()));
}

// 2) 外壳 顶栏 / 单标签 TabView / 状态栏 首屏已构建
void test_shell_is_built()
{
    Fixture fixture;
    check(fixture.demo != nullptr, "demo instance exists");
    check(fixture.demo->shell().tabs != nullptr, "shell has a tab view");
    check(fixture.demo->shell().tabs->page_count() == 1, "tab view has exactly one page");
    check(fixture.demo->shell().page != nullptr, "shell has a single content page");
    check(fixture.demo->shell().status != nullptr, "shell has a status label");
    check(fixture.demo->current_index() == 0, "first section is shown by default");
    check(fixture.ui.root()->child_count() == 1, "shell is attached as the single root child");
    check(fixture.demo->built_page_count() == 1, "the only page is built up front");
}

// 3) 单页：重复 show_section 不重建 未知 id 只提示
void test_single_page()
{
    Fixture fixture;
    const auto& list = demo::section_list();
    check(list.size() == 1, "registry contains exactly one section",
          "sections=" + std::to_string(list.size()));

    fixture.demo->show_section(0);
    check(fixture.demo->current_index() == 0, "show_section(0) stays on the only page");
    check(fixture.demo->built_page_count() == 1, "same page is not rebuilt");

    fixture.demo->show_section(99);
    check(fixture.demo->current_index() == 0, "invalid section index is ignored");
    check(fixture.demo->built_page_count() == 1, "invalid section does not build a page");
}
// 4) 主题开关：revision 必须推进 否则样式过渡缓存不会重建
void test_theme_switches()
{
    Fixture fixture;
    auto* context = fixture.ui.context();
    check(context != nullptr, "context exists");
    if (context == nullptr) return;

    const std::uint64_t before = context->theme_revision();
    fixture.demo->toggle_dark();
    check(!fixture.demo->dark(), "toggle_dark flips to light");
    check(context->theme_revision() > before, "theme revision advances on switch");

    fixture.demo->cycle_density();
    fixture.demo->cycle_focus_policy();
    fixture.demo->toggle_rounded();
    fixture.demo->toggle_transitions();
    check(context->theme_revision() > before, "every theme tweak goes through set_theme");

    const auto& scale = fixture.demo->ui_scale();
    check(scale == 1.0f, "default ui scale is 1.0");
    fixture.demo->set_ui_scale(1.25f); // 未注入回调时应给出提示而不是崩溃
    check(fixture.demo->ui_scale() == 1.0f, "scale is unchanged without a host hook");
}

// 5) 状态栏：update() 后带当前分区名与运行指标
void test_status_line()
{
    Fixture fixture;
    graphics::FrameStats stats;
    stats.fps = 60.0;
    stats.frame_time_ms = 16.7;
    stats.draw.draw_calls = 7;
    stats.draw.vertices = 1234;

    fixture.demo->show_section(0);
    fixture.demo->update(1.0f / 60.0f, stats, nullptr, nullptr);

    const std::string text{fixture.demo->shell().status->semantics_label()};
    check(contains(text, demo::section_list()[0].title), "status shows the active section", text);
    check(contains(text, "fps"), "status shows fps", text);
    check(contains(text, "draw 7"), "status shows draw calls", text);

    fixture.demo->note("自定义反馈");
    fixture.demo->update(1.0f / 60.0f, stats, nullptr, nullptr);
    check(contains(std::string{fixture.demo->shell().status->semantics_label()}, "自定义反馈"),
          "note() is surfaced in the status bar");
}



// 5b) 单页内容必须能滚动 不能只靠外层裁剪
void test_gallery_scrolls()
{
    Fixture fixture;
    fixture.ui.tick(1.0f / 60.0f);

    auto* panel = dynamic_cast<ui::ScrollPanel*>(fixture.demo->shell().tabs->page(0));
    check(panel != nullptr, "tab page is a ScrollPanel");
    if (panel == nullptr) return;

    auto* scroll = panel->scroll_view();
    check(scroll != nullptr, "scroll panel exposes a ScrollView");
    if (scroll == nullptr) return;

    check(scroll->scrollbar_visible(true), "gallery content is taller than the viewport");
    const auto& page_theme = fixture.ui.root()->ui_theme();
    const auto track = scroll->scrollbar_track_rect(true);
    check(track.pos.x + track.size.x
              == scroll->bounds().pos.x + scroll->bounds().size.x - page_theme.scrollbar_margin,
          "page scrollbar sits on the viewport edge");
    check(track.size.x == page_theme.scrollbar_width,
          "page scrollbar uses the shared track width");
    scroll->set_scroll_mode(ui::ScrollMode::Line);
    const float before = scroll->scroll_offset();
    const glm::vec2 point = scroll->bounds().pos + glm::vec2{4.0f, 4.0f};
    check(scroll->on_scroll(point, {0.0f, -1.0f}), "gallery accepts wheel input");
    check(scroll->scroll_offset() > before, "gallery offset moves after wheel input");
}
// 6) 调试窗口按需创建：默认不占 root 打开后作为第二个 root 子项存在
void test_debug_window_integration()
{
    Fixture fixture;
    check(!fixture.demo->debug_window_visible(), "debug window starts hidden");
    check(fixture.ui.root()->child_count() == 1, "debug window is lazy-created");
    check(fixture.demo->debug_window() == nullptr, "no debug widget before first open");

    fixture.demo->show_debug_window(3);
    check(fixture.demo->debug_window_visible(), "debug window opens on demand");
    check(fixture.demo->debug_window() != nullptr, "debug widget exists after open");
    check(fixture.demo->debug_window()->active_tab() == 3, "debug window honors initial tab");
    check(fixture.ui.root()->child_count() == 2, "debug window is attached to root");

    fixture.demo->toggle_debug_window();
    check(!fixture.demo->debug_window_visible(), "toggle hides the debug window");
    check(fixture.ui.root()->child_count() == 2, "hidden window stays for reopening");

    fixture.demo->show_debug_window(0);
    check(fixture.demo->debug_window_visible(), "debug window reopens after hide");
}

// 7) F12 由 Demo 安装的全局快捷键打开 / 关闭调试窗口
void test_debug_window_shortcut()
{
    Fixture fixture;
    event::InputEvent key;
    key.type = event::InputEvent::Type::KeyDown;
    key.key = event::KeyCode::F12;

    check(!fixture.demo->debug_window_visible(), "shortcut starts with hidden debug window");
    fixture.ui.dispatch(key);
    check(fixture.demo->debug_window_visible(), "F12 opens the debug window");
    fixture.ui.dispatch(key);
    check(!fixture.demo->debug_window_visible(), "F12 closes the debug window");
}

int main()
{
    test_section_registry();
    test_shell_is_built();
    test_single_page();
    test_theme_switches();
    test_status_line();
    test_gallery_scrolls();
    test_debug_window_integration();
    test_debug_window_shortcut();

    std::printf("ui demo: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
