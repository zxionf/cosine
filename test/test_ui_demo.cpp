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
#include "ui/widgets/composites/scroll_panel.hpp"

#include "events/event.hpp"
#include "ui/input/hit_test.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/containers/vbox.hpp"

#include <algorithm>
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

// 2) 外壳 顶栏 / 双标签 TabView / 状态栏 首屏已构建
void test_shell_is_built()
{
    Fixture fixture;
    check(fixture.demo != nullptr, "demo instance exists");
    check(fixture.demo->shell().tabs != nullptr, "shell has a tab view");
    check(fixture.demo->shell().tabs->page_count() == 3, "tab view has controls layout and overlays pages");
    check(fixture.demo->shell().page != nullptr, "shell has a current content page");
    check(fixture.demo->shell().status != nullptr, "shell has a status label");
    check(fixture.demo->current_index() == 0, "first section is shown by default");
    check(fixture.ui.root()->child_count() == 1, "shell is attached as the single root child");
    check(fixture.demo->built_page_count() == 1, "only the first page is built up front");
}

// 3) 三页：后两页懒构建 重复切换不重建 未知 id 只提示
void test_three_pages()
{
    Fixture fixture;
    const auto& list = demo::section_list();
    check(list.size() == 3, "registry contains three sections",
          "sections=" + std::to_string(list.size()));

    fixture.demo->show_section(0);
    check(fixture.demo->current_index() == 0, "show_section(0) stays on controls");
    check(fixture.demo->built_page_count() == 1, "first page is built once");

    fixture.demo->show_section(1);
    check(fixture.demo->current_index() == 1, "show_section(1) opens layout");
    check(fixture.demo->built_page_count() == 2, "layout page builds lazily");

    fixture.demo->show_section(2);
    check(fixture.demo->current_index() == 2, "show_section(2) opens overlays");
    check(fixture.demo->built_page_count() == 3, "overlays page builds lazily");
    check(fixture.demo->shell().tabs->selected() == 2, "tab bar follows show_section");

    fixture.demo->show_section(0);
    check(fixture.demo->built_page_count() == 3, "switching back does not rebuild");

    fixture.demo->show_section(99);
    check(fixture.demo->current_index() == 0, "invalid section index is ignored");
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


// 9) 悬停帮助宿主：文字来自 semantics_help 富内容由 factory 提供
void test_hover_help_host()
{
    Fixture fixture;
    // 找到第一个带 semantics_help 的节点
    std::function<ui::Node*(ui::Node*)> find = [&](ui::Node* node) -> ui::Node* {
        if (node == nullptr) return nullptr;
        if (!node->semantics_help().empty()) return node;
        for (const auto& child : node->children()) {
            if (auto* found = find(child.get())) return found;
        }
        return nullptr;
    };
    ui::Node* target = find(fixture.ui.root());
    check(target != nullptr, "gallery has a node with semantics_help");
    if (target == nullptr) return;

    auto& host = fixture.demo->hover_help();
    host.update(*fixture.ui.root(), target, {10.0f, 10.0f}, 0.5f);
    check(host.content() != nullptr, "hover help card is built after the delay");
    check(host.visible(), "hover help card is visible");
    check(host.target() == target, "hover help tracks the hovered node");

    // 富内容 factory 优先
    host.set_factory([](ui::Node&) -> std::unique_ptr<ui::Node> {
        auto label = std::make_unique<ui::Label>("rich help");
        return label;
    });
    host.update(*fixture.ui.root(), nullptr, {10.0f, 10.0f}, 0.1f);
    check(!host.visible(), "help hides when the pointer leaves");
    host.update(*fixture.ui.root(), target, {10.0f, 10.0f}, 0.5f);
    check(host.content() != nullptr, "help rebuilds with the factory");

    // 卡片自带内边距：内容必须缩进 否则文字像贴在边框上
    ui::Node* card = host.content();
    check(card->padding_left() > 0.0f && card->padding_top() > 0.0f,
          "help card keeps its own padding",
          "pad=" + std::to_string(card->padding_left()));
    check(!card->children().empty(), "help card has content");
    if (!card->children().empty()) {
        const ui::Node& content = *card->children().front();
        check(content.bounds().pos.x >= card->bounds().pos.x + card->padding_left() - 0.5f,
              "content is inset by the card padding",
              "content=" + std::to_string(content.bounds().pos.x)
                  + " card=" + std::to_string(card->bounds().pos.x));
    }

    // 光标跟随：卡片贴在右下方 且随指针平移
    host.set_delay(0.0f);
    host.set_placement(ui::HoverHelpHost::Placement::Follow);
    host.update(*fixture.ui.root(), target, {200.0f, 200.0f}, 0.02f);
    const ui::Rect a = host.content()->bounds();
    check(a.pos.x > 200.0f && a.pos.y > 200.0f, "card sits at the bottom right of the cursor",
          "pos=" + std::to_string(a.pos.x) + "," + std::to_string(a.pos.y));
    host.update(*fixture.ui.root(), target, {300.0f, 260.0f}, 0.02f);
    const ui::Rect b = host.content()->bounds();
    check(b.pos.x - a.pos.x == 100.0f && b.pos.y - a.pos.y == 60.0f,
          "card follows the cursor without drifting");

    // 右边界放不下就翻到光标左侧
    const float viewport_w = fixture.ui.root()->bounds().size.x;
    host.update(*fixture.ui.root(), target, {viewport_w - 20.0f, 200.0f}, 0.02f);
    const ui::Rect flipped = host.content()->bounds();
    check(flipped.pos.x + flipped.size.x <= viewport_w - 8.0f + 0.5f,
          "card stays inside the viewport at the right edge");
    check(flipped.pos.x < viewport_w - 20.0f, "card flips to the left of the cursor");

    // 回到中间时翻回来（hysteresis 生效 不会每帧横跳）
    host.update(*fixture.ui.root(), target, {200.0f, 200.0f}, 0.02f);
    check(host.content()->bounds().pos.x > 200.0f, "card flips back after leaving the edge");

    // root 重排后位置不被覆盖
    const glm::vec2 kept = host.content()->bounds().pos;
    fixture.ui.root()->layout();
    check(host.content()->bounds().pos.x == kept.x && host.content()->bounds().pos.y == kept.y,
          "root layout does not clobber the card position");

    // 控件锚定模式：贴在控件下方
    host.set_placement(ui::HoverHelpHost::Placement::Anchor);
    host.update(*fixture.ui.root(), target, {0.0f, 0.0f}, 0.02f);
    const ui::Rect anchored = host.content()->bounds();
    check(anchored.pos.x >= target->bounds().pos.x - 0.5f,
          "anchor mode aligns with the widget",
          "card=" + std::to_string(anchored.pos.x));
    check(anchored.pos.y <= target->bounds().pos.y + target->bounds().size.y + 8.0f
              || anchored.pos.y + anchored.size.y <= target->bounds().pos.y,
          "anchor mode sits above or below the widget");

    // 隐藏时不报可见 也不重建卡片（避免每次进出一个新浮层）
    host.set_placement(ui::HoverHelpHost::Placement::Follow);
    host.update(*fixture.ui.root(), nullptr, {200.0f, 200.0f}, 0.02f);
    check(!host.visible(), "hover help hides when nothing is hovered");
    check(host.content() != nullptr, "hidden card is kept for reuse");

    // 延迟期内不显示
    host.set_delay(0.5f);
    host.update(*fixture.ui.root(), nullptr, {200.0f, 200.0f}, 0.02f);
    host.update(*fixture.ui.root(), target, {200.0f, 200.0f}, 0.1f);
    check(!host.visible(), "help stays hidden inside the delay window");
    host.update(*fixture.ui.root(), target, {200.0f, 200.0f}, 0.5f);
    check(host.visible(), "help appears after the delay");
}
// 10) 浮层页的富内容提示：factory 只在命中 key 时返回卡片 其余回退纯文字
void test_rich_help_factory()
{
    Fixture fixture;
    fixture.demo->show_section("overlays");

    // 在整棵树里找两个挂富内容 key 的按钮和一个普通按钮
    std::function<ui::Node*(ui::Node*, std::string_view)> find_help =
        [&](ui::Node* node, std::string_view key) -> ui::Node* {
        if (node == nullptr) return nullptr;
        if (node->semantics_help() == key) return node;
        for (const auto& child : node->children()) {
            if (auto* found = find_help(child.get(), key)) return found;
        }
        return nullptr;
    };

    ui::Node* asset = find_help(fixture.ui.root(), "help:asset");
    ui::Node* material = find_help(fixture.ui.root(), "help:material");
    ui::Node* plain = find_help(fixture.ui.root(), "Plain text help only");
    check(asset != nullptr, "overlay page has the asset help target");
    check(material != nullptr, "overlay page has the material help target");
    check(plain != nullptr, "overlay page has the plain help target");
    if (asset == nullptr || material == nullptr || plain == nullptr) return;

    auto& host = fixture.demo->hover_help();
    host.set_delay(0.0f);

    // 富内容：卡片有多个子项（标题 正文 分隔线 事实行 标签）
    host.update(*fixture.ui.root(), asset, {200.0f, 200.0f}, 0.02f);
    ui::Node* rich = host.content();
    check(rich != nullptr && !rich->children().empty(), "asset help yields a card");
    if (rich != nullptr && !rich->children().empty()) {
        const std::size_t parts = rich->children().front()->children().size();
        check(parts >= 5, "rich help has several sections", "parts=" + std::to_string(parts));
        check(rich->bounds().size.x <= 360.0f + 0.5f,
              "rich card respects the max width",
              "w=" + std::to_string(rich->bounds().size.x));
    }

    // 两个目标内容不同：换目标必须重建
    const float asset_h = rich != nullptr ? rich->bounds().size.y : 0.0f;
    host.update(*fixture.ui.root(), material, {200.0f, 200.0f}, 0.02f);
    check(host.target() == material, "help tracks the new rich target");
    check(host.content() == rich, "the card node is reused across targets");
    check(asset_h > 0.0f, "asset card had a height");

    // 普通文字目标：回退到 Label
    host.update(*fixture.ui.root(), plain, {200.0f, 200.0f}, 0.02f);
    ui::Node* text_card = host.content();
    check(text_card == rich, "the same card serves plain text too");
    if (text_card != nullptr && !text_card->children().empty()) {
        const ui::Node& only = *text_card->children().front();
        check(dynamic_cast<const ui::Label*>(&only) != nullptr,
              "plain help falls back to a text label");
    }
}

// 11) 可交互悬停卡片：指针能移到卡片上 不被下层命中接管
void test_interactive_help()
{
    Fixture fixture;
    fixture.demo->show_section("overlays");

    std::function<ui::Node*(ui::Node*)> find_rich = [&](ui::Node* node) -> ui::Node* {
        if (node == nullptr) return nullptr;
        if (node->semantics_help() == "help:asset") return node;
        for (const auto& child : node->children()) {
            if (auto* found = find_rich(child.get())) return found;
        }
        return nullptr;
    };
    ui::Node* target = find_rich(fixture.ui.root());
    check(target != nullptr, "rich help target is present");
    if (target == nullptr) return;

    auto& host = fixture.demo->hover_help();
    host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
    host.set_entry(ui::HoverHelpHost::Entry::Allowed);
    host.set_tracking(ui::HoverHelpHost::Tracking::Frozen);

    host.update(*fixture.ui.root(), target, {200.0f, 200.0f}, 0.02f);
    ui::Node* card = host.content();
    check(card != nullptr && host.visible(), "interactive help card shows");
    if (card == nullptr) return;

    // 卡片必须能被命中 否则指针无法移上去
    check(card->hit_testable(), "interactive card accepts hits");
    // 可交互时不能跟跟光标 否则卡片会从指针下跑掉
    const glm::vec2 card_pos = card->bounds().pos;
    host.update(*fixture.ui.root(), target, {400.0f, 400.0f}, 0.02f);
    check(card->bounds().pos.x == card_pos.x && card->bounds().pos.y == card_pos.y,
          "interactive card does not chase the cursor",
          "pos=" + std::to_string(card->bounds().pos.x));

    // 指针移到卡片上：目标保持不变 卡片继续显示
    host.update(*fixture.ui.root(), card, {card_pos.x + 5.0f, card_pos.y + 5.0f}, 0.02f);
    check(host.visible(), "card stays open while the pointer is on it");
    check(host.target() == target, "hovering the card keeps the original target");

    // 离开后在缓冲期内仍显示
    host.set_leave_delay(0.2f);
    host.update(*fixture.ui.root(), nullptr, {200.0f, 200.0f}, 0.05f);
    check(host.visible(), "card survives a short leave grace period");
    // 超过缓冲期后隐藏
    host.update(*fixture.ui.root(), nullptr, {200.0f, 200.0f}, 0.3f);
    check(!host.visible(), "card hides after the leave grace period");
}

// 12) Placement 切换必须生效：可交互不能偷偷把定位改成锚定
void test_placement_switch()
{
    Fixture fixture;
    fixture.demo->show_section("overlays");

    std::function<ui::Node*(ui::Node*)> find_rich = [&](ui::Node* node) -> ui::Node* {
        if (node == nullptr) return nullptr;
        if (node->semantics_help() == "help:asset") return node;
        for (const auto& child : node->children()) {
            if (auto* found = find_rich(child.get())) return found;
        }
        return nullptr;
    };
    ui::Node* target = find_rich(fixture.ui.root());
    check(target != nullptr, "placement test finds the rich target");
    if (target == nullptr) return;

    auto& host = fixture.demo->hover_help();
    host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
    host.set_entry(ui::HoverHelpHost::Entry::Allowed);
    host.set_tracking(ui::HoverHelpHost::Tracking::Frozen);

    // Follow：卡片在光标右下方 与控件位置无关
    host.set_placement(ui::HoverHelpHost::Placement::Follow);
    host.update(*fixture.ui.root(), nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*fixture.ui.root(), target, {300.0f, 250.0f}, 0.02f);
    ui::Node* card = host.content();
    check(card != nullptr, "follow mode shows the card");
    if (card == nullptr) return;
    const ui::Rect follow = card->bounds();
    check(follow.pos.x > 300.0f && follow.pos.y > 250.0f,
          "follow mode anchors on the cursor",
          "pos=" + std::to_string(follow.pos.x) + "," + std::to_string(follow.pos.y));

    // Anchor：卡片贴控件 不再看光标
    host.set_placement(ui::HoverHelpHost::Placement::Anchor);
    host.update(*fixture.ui.root(), nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*fixture.ui.root(), target, {300.0f, 250.0f}, 0.02f);
    const ui::Rect anchor = card->bounds();
    check(anchor.pos.x >= target->bounds().pos.x - 0.5f,
          "anchor mode lines up with the widget",
          "card=" + std::to_string(anchor.pos.x)
              + " widget=" + std::to_string(target->bounds().pos.x));
    check(anchor.pos.y + 0.5f < follow.pos.y || anchor.pos.y > follow.pos.y + 0.5f,
          "anchor mode places the card differently from follow mode");

    // 可交互不能覆盖 placement：切回 Follow 又要跟光标
    host.set_placement(ui::HoverHelpHost::Placement::Follow);
    host.update(*fixture.ui.root(), nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*fixture.ui.root(), target, {520.0f, 260.0f}, 0.02f);
    const ui::Rect follow2 = card->bounds();
    check(follow2.pos.x > 520.0f,
          "interactive keeps honoring the placement mode",
          "pos=" + std::to_string(follow2.pos.x));
}

// 13) 四个参数互相独立：Reveal / Placement / Tracking / Entry
void test_help_parameters()
{
    Fixture fixture;
    fixture.demo->show_section("overlays");

    std::function<ui::Node*(ui::Node*)> find_rich = [&](ui::Node* node) -> ui::Node* {
        if (node == nullptr) return nullptr;
        if (node->semantics_help() == "help:asset") return node;
        for (const auto& child : node->children()) {
            if (auto* found = find_rich(child.get())) return found;
        }
        return nullptr;
    };
    ui::Node* target = find_rich(fixture.ui.root());
    check(target != nullptr, "parameter test finds the rich target");
    if (target == nullptr) return;

    auto& host = fixture.demo->hover_help();
    auto* root = fixture.ui.root();

    // Reveal::Delayed：延迟内不出现 过了才出现
    host.set_reveal(ui::HoverHelpHost::Reveal::Delayed);
    host.set_delay(0.4f);
    host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*root, target, {200.0f, 200.0f}, 0.1f);
    check(!host.visible(), "delayed reveal waits for the delay");
    host.update(*root, target, {200.0f, 200.0f}, 0.4f);
    check(host.visible(), "delayed reveal appears after the delay");

    // Reveal::Immediate：第一帧就出现
    host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
    host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*root, target, {200.0f, 200.0f}, 0.0f);
    check(host.visible(), "immediate reveal shows on the first frame");
    ui::Node* card = host.content();
    if (card == nullptr) return;

    // Entry::Allowed / Blocked 只影响命中 不影响定位
    host.set_entry(ui::HoverHelpHost::Entry::Allowed);
    check(card->hit_testable(), "entry allowed lets the pointer into the card");
    host.set_entry(ui::HoverHelpHost::Entry::Blocked);
    check(!card->hit_testable(), "entry blocked keeps the pointer out");

    // Tracking::Live：每帧都跟 包括小步长拖动
    host.set_entry(ui::HoverHelpHost::Entry::Blocked);
    host.set_placement(ui::HoverHelpHost::Placement::Follow);
    host.set_tracking(ui::HoverHelpHost::Tracking::Live);
    host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*root, target, {300.0f, 300.0f}, 0.0f);
    const glm::vec2 base = card->bounds().pos;
    check(base.x > 300.0f, "live tracking places the card at the cursor");

    // 小步长拖动：每帧都必须跟上 不能累积滞后
    for (int i = 1; i <= 12; ++i) {
        host.update(*root, target, {300.0f + 5.0f * static_cast<float>(i), 300.0f}, 0.02f);
    }
    check(card->bounds().pos.x > base.x + 40.0f,
          "live tracking follows a slow drag",
          "pos=" + std::to_string(card->bounds().pos.x));

    // Tracking::Frozen：显形后不再动
    host.set_tracking(ui::HoverHelpHost::Tracking::Frozen);
    host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*root, target, {500.0f, 300.0f}, 0.0f);
    const glm::vec2 frozen = card->bounds().pos;
    host.update(*root, target, {600.0f, 500.0f}, 0.02f);
    check(card->bounds().pos.x == frozen.x && card->bounds().pos.y == frozen.y,
          "frozen tracking never moves after the first placement");

    // Anchor + Live：位置由控件决定 光标跑多远都不该重排
    host.set_placement(ui::HoverHelpHost::Placement::Anchor);
    host.set_tracking(ui::HoverHelpHost::Tracking::Live);
    host.set_entry(ui::HoverHelpHost::Entry::Blocked);
    host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
    host.update(*root, target, {300.0f, 300.0f}, 0.0f);
    const glm::vec2 anchor_base = card->bounds().pos;
    host.update(*root, target, {900.0f, 700.0f}, 0.02f);
    check(card->bounds().pos.x == anchor_base.x && card->bounds().pos.y == anchor_base.y,
          "anchor placement ignores cursor movement",
          "pos=" + std::to_string(card->bounds().pos.x));
}

// 14) 本轮修复的回归锁：空闲不重排 / Blocked 整树穿透 / 宽度约束 / 指针可达
void test_hover_help_regressions()
{
    // ── 空闲时不能标脏 ──
    // 旧实现 hide() 每帧 set_visible(false) 无条件 mark_layout_dirty
    // 导致整棵 UI 树每帧重排
    {
        Fixture fixture;
        fixture.demo->show_section("overlays");
        auto* root = fixture.ui.root();

        std::function<ui::Node*(ui::Node*)> find = [&](ui::Node* n) -> ui::Node* {
            if (n == nullptr) return nullptr;
            if (n->semantics_help() == "help:asset") return n;
            for (const auto& child : n->children()) {
                if (auto* f = find(child.get())) return f;
            }
            return nullptr;
        };
        ui::Node* target = find(root);
        check(target != nullptr, "regression test finds the rich target");
        if (target == nullptr) return;

        auto& host = fixture.demo->hover_help();
        host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
        host.set_tracking(ui::HoverHelpHost::Tracking::Frozen);
        host.update(*root, target, {300.0f, 300.0f}, 0.02f);
        check(host.visible(), "regression card is visible before the idle check");

        root->layout();
        root->clear_layout_dirty();
        // 卡片可见且静止：反复 update 不该重新标脏
        for (int i = 0; i < 10; ++i) host.update(*root, target, {300.0f, 300.0f}, 1.0f / 60.0f);
        check(!root->layout_dirty(), "idle visible card does not dirty the tree");

        // 卡片隐藏后反复 update 也不该标脏
        host.update(*root, nullptr, {0.0f, 0.0f}, 0.02f);
        root->layout();
        root->clear_layout_dirty();
        for (int i = 0; i < 10; ++i) host.update(*root, nullptr, {0.0f, 0.0f}, 1.0f / 60.0f);
        check(!root->layout_dirty(), "idle hidden card does not dirty the tree");
    }

    // ── Entry::Blocked 必须连子孙一起穿透 ──
    // 旧实现只否定自身 hit_testable 卡片里的按钮仍能点到
    {
        auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 800.0f, 600.0f);
        ui::UISystem ui{std::move(root)};
        auto* r = ui.root();

        int clicks = 0;
        class Target : public ui::Label
        {
        public:
            Target() : ui::Label("t") {}
            std::string_view semantics_help() const override { return "rich"; }
        };
        auto node = std::make_unique<Target>();
        Target* raw = node.get();
        raw->set_size({80.0f, 20.0f});
        r->add(std::move(node));

        ui::HoverHelpHost host;
        host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
        host.set_factory([&clicks](ui::Node&) -> std::unique_ptr<ui::Node> {
            auto button = std::make_unique<ui::Button>("click");
            button->set_on_click([&clicks] { ++clicks; });
            return button;
        });

        host.set_entry(ui::HoverHelpHost::Entry::Blocked);
        host.update(*r, raw, {100.0f, 100.0f}, 0.02f);
        ui::Node* card = host.content();
        check(card != nullptr, "blocked card exists");
        if (card == nullptr) return;

        ui::Node* inner = const_cast<ui::Node*>(card->children().front().get());
        const glm::vec2 at = inner->bounds().pos + inner->bounds().size * 0.5f;
        auto path = ui::input::hit_path(r, at);
        check(std::find(path.begin(), path.end(), inner) == path.end(),
              "blocked card blocks its own children from hit testing");

        xel::event::InputEvent down;
        down.type = xel::event::InputEvent::Type::MouseButtonDown;
        down.mouse_pos = at;
        down.mouse_button = 0;
        ui.dispatch(down);
        xel::event::InputEvent up = down;
        up.type = xel::event::InputEvent::Type::MouseButtonUp;
        ui.dispatch(up);
        check(clicks == 0, "blocked card swallows no clicks for its children",
              "clicks=" + std::to_string(clicks));

        // Allowed 时才可点
        host.set_entry(ui::HoverHelpHost::Entry::Allowed);
        host.update(*r, raw, {100.0f, 100.0f}, 0.02f);
        ui.dispatch(down);
        ui.dispatch(up);
        check(clicks == 1, "allowed card lets its children be clicked",
              "clicks=" + std::to_string(clicks));
    }

    // ── 富内容必须尊重 max_width ──
    {
        auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 1200.0f, 800.0f);
        ui::UISystem ui{std::move(root)};
        auto* r = ui.root();

        class Target : public ui::Label
        {
        public:
            Target() : ui::Label("t") {}
            std::string_view semantics_help() const override { return "rich"; }
        };
        auto node = std::make_unique<Target>();
        Target* raw = node.get();
        raw->set_size({80.0f, 20.0f});
        r->add(std::move(node));

        ui::HoverHelpHost host;
        host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
        host.set_max_width(200.0f);
        host.set_factory([](ui::Node&) -> std::unique_ptr<ui::Node> {
            auto box = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
            auto wide = std::make_unique<ui::ColorRect>(0.0f, 0.0f, 0.0f, 0.0f,
                                                        glm::vec4{1.0f, 0.0f, 0.0f, 1.0f});
            wide->set_preferred_size({600.0f, 40.0f});
            wide->set_min_size({600.0f, 40.0f});
            box->add(std::move(wide));
            return box;
        });
        host.update(*r, raw, {100.0f, 100.0f}, 0.02f);
        ui::Node* card = host.content();
        check(card != nullptr, "wide factory card exists");
        if (card == nullptr) return;
        check(card->bounds().size.x <= 200.0f + 0.5f,
              "rich card never exceeds the max width",
              "w=" + std::to_string(card->bounds().size.x));
    }

    // ── Entry::Allowed 时指针能穿过空档进入卡片 ──
    // 旧实现相邻处立即 hide 卡片 可交互模式永远追不上
    {
        auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 1200.0f, 800.0f);
        ui::UISystem ui{std::move(root)};
        auto* r = ui.root();

        class Target : public ui::Label
        {
        public:
            Target() : ui::Label("t") {}
            std::string_view semantics_help() const override { return "rich"; }
        };
        auto node = std::make_unique<Target>();
        Target* raw = node.get();
        raw->set_size({80.0f, 20.0f});
        raw->set_pos({100.0f, 100.0f});
        r->add(std::move(node));
        r->layout();

        ui::HoverHelpHost host;
        host.set_reveal(ui::HoverHelpHost::Reveal::Immediate);
        host.set_entry(ui::HoverHelpHost::Entry::Allowed);
        host.set_placement(ui::HoverHelpHost::Placement::Follow);
        host.set_tracking(ui::HoverHelpHost::Tracking::Frozen);
        host.update(*r, raw, {140.0f, 110.0f}, 0.02f);
        ui::Node* card = host.content();
        check(card != nullptr && host.visible(), "interactive card is shown");
        if (card == nullptr) return;

        const ui::Rect c = card->bounds();
        const glm::vec2 mid{(140.0f + c.pos.x) * 0.5f, (110.0f + c.pos.y) * 0.5f};
        host.update(*r, nullptr, mid, 0.02f);
        check(host.visible(), "card survives the gap between widget and card");

        host.update(*r, card, c.pos + c.size * 0.5f, 0.02f);
        check(host.visible(), "pointer reaches the interactive card");

        // 远离后仍然收起
        host.update(*r, nullptr, {1000.0f, 700.0f}, 0.02f);
        check(!host.visible(), "card still hides after a real leave");
    }
}

int main()
{
    test_section_registry();
    test_shell_is_built();
    test_three_pages();
    test_theme_switches();
    test_status_line();
    test_gallery_scrolls();
    test_debug_window_integration();
    test_debug_window_shortcut();
    test_hover_help_host();
    test_rich_help_factory();
    test_interactive_help();
    test_placement_switch();
    test_help_parameters();
    test_hover_help_regressions();

    std::printf("ui demo: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
