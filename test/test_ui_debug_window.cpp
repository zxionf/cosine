#include "events/event.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <cassert>
#include <cstdio>
#include <format>
#include <functional>
#include <memory>
#include <vector>

using namespace xel;

namespace
{
void move(ui::UISystem& system, glm::vec2 pos)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::MouseMove;
    event.mouse_pos = pos;
    system.dispatch(event);
}

void wheel(ui::UISystem& system, glm::vec2 pos, float delta)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::MouseScroll;
    event.mouse_pos = pos;
    event.scroll_delta = delta;
    system.dispatch(event);
}

// 展开状态下树里的可见行数（折叠的子树不计）
int visible_rows(const ui::TreeView& tree)
{
    int count = 0;
    const std::function<void(const std::vector<ui::TreeNode>&)> walk =
        [&](const std::vector<ui::TreeNode>& nodes) {
            for (const auto& node : nodes) {
                ++count;
                if (node.expanded) walk(node.children);
            }
        };
    walk(tree.roots());
    return count;
}
} // namespace

int main()
{
    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 900.0f, 600.0f);
    auto button = std::make_unique<ui::Button>("Target");
    button->set_pos(600.0f, 40.0f);
    button->set_size(120.0f, 32.0f);
    ui::Button* target = button.get();
    root->add(std::move(button));

    ui::UISystem system(std::move(root));
    system.tick();

    ui::DebugWindow::Options options;
    options.position = {20.0f, 20.0f};
    options.size = {560.0f, 360.0f};
    options.visible = true;
    options.hover_delay = 0.0f;
    ui::DebugWindow debug(*system.root(), options);
    system.tick();

    assert(debug.visible());
    assert(debug.window() != nullptr);
    assert(debug.tree_view() != nullptr);
    assert(debug.tabs() != nullptr);
    assert(debug.tabs()->page_count() == 4);
    debug.set_active_tab(3);
    assert(debug.active_tab() == 3);
    debug.set_active_tab(0);
    assert(debug.filter_input() != nullptr);

    // 回归：控件树默认展开 打开就能看到整棵树
    // （曾经的缺陷：默认全折叠 → 只有 UIRoot 一行 → content_height < 视口 → 无法滚动）
    assert(visible_rows(*debug.tree_view()) > 1);

    debug.set_target(target);
    assert(debug.target() == target);
    assert(debug.tree_view()->selected_path() == std::vector<int>({0, 0}));

    debug.set_filter("Target");
    assert(debug.tree_view()->roots().size() == 1);
    debug.set_filter("");
    assert(debug.target() == target);

    debug.tabs()->set_selected(2);
    assert(debug.tabs()->selected() == 2);

    debug.hide();
    assert(!debug.visible());
    debug.show();
    assert(debug.visible());

    debug.set_target(nullptr);
    debug.set_follow_hover(true);
    move(system, {650.0f, 55.0f});
    system.tick();
    debug.update(system, 0.0f);
    assert(debug.target() == target);

    system.root()->remove(target);
    system.tick();
    debug.update(system, 0.0f);
    assert(debug.target() == nullptr);

    const std::size_t before = system.root()->child_count();
    {
        ui::DebugWindow temporary(*system.root(), options);
        system.tick();
        assert(system.root()->child_count() == before + 1);
    }
    system.tick();
    assert(system.root()->child_count() == before);

    // 回归：左侧控件树能滚动
    // 两大前置：树默认展开（有内容）+ 滚轮不依赖「先 MouseMove 过」
    {
        ui::DebugWindow dbg(*system.root(), options);
        dbg.show();
        for (int i = 0; i < 3; ++i) system.tick();

        ui::TreeView* tree = dbg.tree_view();
        assert(tree != nullptr);
        const auto bounds = tree->bounds();
        assert(bounds.size.y > 0.0f);
        assert(visible_rows(*tree) > 1);

        // 不先移动鼠标直接滚：命中链按当前坐标重算 能送到树上
        const glm::vec2 middle{bounds.pos.x + bounds.size.x * 0.5f,
                               bounds.pos.y + bounds.size.y * 0.5f};
        tree->set_scroll_offset(0.0f);
        wheel(system, middle, -1.0f);
        for (int i = 0; i < 30; ++i) system.tick();
        assert(tree->scroll_offset() > 1.0f);

        // 平滑滚动需要多帧推进后停在目标
        assert(tree->scroll_target() > 1.0f);

        // 回滚回顶部
        tree->set_scroll_offset(0.0f);
        for (int i = 0; i < 3; ++i) system.tick();
        assert(tree->scroll_offset() == 0.0f);
    }
    system.tick();

    // 回归：每帧重建树不能吃掉滚动
    // 两个隐患：
    // 1) tree_signature 曾把 semantics_label 算进哈希 → 文本每帧变（FPS/坐标）就重建
    // 2) rebuild 后只恢复 offset → jump_to 把 target 拉回当前位置 平滑动画永远停在第一帧
    {
        // 一个文本每帧变化的控件（模拟状态栏 FPS）：它不得触发树重建
        auto fps = std::make_unique<ui::Label>("0.0 fps");
        ui::Label* fps_ptr = fps.get();
        system.root()->add(std::move(fps));

        ui::DebugWindow dbg(*system.root(), options);
        dbg.show();
        for (int i = 0; i < 3; ++i) system.tick();

        ui::TreeView* tree = dbg.tree_view();
        const auto bounds = tree->bounds();
        const glm::vec2 middle{bounds.pos.x + bounds.size.x * 0.5f,
                               bounds.pos.y + bounds.size.y * 0.5f};
        tree->set_scroll_offset(0.0f);
        wheel(system, middle, -1.0f);
        const float target_after_wheel = tree->scroll_target();
        assert(target_after_wheel > 1.0f);

        // 连续调用 update（模拟编辑器每帧调用）+ tick，滚动必须能推进到目标
        for (int i = 0; i < 40; ++i) {
            fps_ptr->set_text(std::format("{:.1f} fps", 60.0f + static_cast<float>(i)));
            dbg.update(system, 0.016f);
            system.tick(0.016f);
        }
        // 目标没有被重建清零
        assert(tree->scroll_target() >= target_after_wheel - 0.5f);
        // 平滑已收敛：offset 追上 target
        assert(tree->scroll_offset() > 1.0f);
        assert(tree->scroll_target() - tree->scroll_offset() < 1.0f);

        // 滚动中发生结构变化 → 必须重建树，而重建不得吃掉平滑目标
        // （旧实现只恢复 offset，jump_to 会把 target 拉回当前位置）
        tree->set_scroll_offset(0.0f);
        wheel(system, middle, -3.0f);
        const float pending = tree->scroll_target();
        assert(pending > 1.0f);

        auto extra = std::make_unique<ui::Label>("struct change");
        ui::Label* extra_ptr = extra.get();
        system.root()->add(std::move(extra));
        dbg.update(system, 0.016f); // 结构变了 → 重建
        assert(tree->scroll_target() >= pending - 0.5f);
        for (int i = 0; i < 40; ++i) system.tick(0.016f);
        assert(tree->scroll_offset() > 1.0f);
        assert(tree->scroll_target() - tree->scroll_offset() < 1.0f);

        system.root()->remove(extra_ptr);
        system.tick();

        system.root()->remove(fps_ptr);
        system.tick();
    }
    system.tick();

    std::printf("test_ui_debug_window: all passed\n");
    return 0;
}
