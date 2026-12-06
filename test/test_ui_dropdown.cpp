#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/containers/vbox.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{
// 浮层 = layer 非 Content 的 root 子项（弹层 / 菜单 / 模态 / 提示）。
// 浮层不再是单独的 overlay 列表：它们就是 root 的普通子项，靠 Layer 叠在上面。
std::vector<xel::ui::Node*> floating(const xel::ui::UIRoot& root)
{
    std::vector<xel::ui::Node*> out;
    for (const auto& child : root.children()) {
        if (child->layer() != xel::ui::Node::Layer::Content) out.push_back(child.get());
    }
    return out;
}

using xel::event::KeyCode;
using xel::event::Modifier;
} // namespace

int main()
{
    // ---------- 基本状态 ----------
    {
        xel::ui::Dropdown dropdown({"Small", "Medium", "Large"}, 1);
        assert(dropdown.selected() == 1);
        assert(dropdown.selected_text() == "Medium");
        assert(!dropdown.is_open());
        assert(dropdown.measure({200.0f, 30.0f}).y > 0.0f);
    }

    // ---------- 打开 / 键盘选择 / 关闭 ----------
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 600.0f, 400.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(std::vector<std::string>{"A", "B", "C"}, 0);
        auto* dd = dropdown.get();
        int changes = 0;
        int last = -1;
        dd->set_on_change([&](int index) { ++changes; last = index; });
        dd->set_pos(40.0f, 40.0f);
        root->add(std::move(dropdown));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();
        ui.root()->set_theme(ui.root()->ui_theme().with_transition_ms(0.0f));

        // 未聚焦时不能出现 accent 焦点/强调边框 聚焦后必须出现
        const glm::vec4 accent = ui.root()->ui_theme().accent;
        const auto count_accent = [&accent](const xel::graphics::DrawList& list) {
            int count = 0;
            for (const auto& batch : list.batches()) {
                for (const auto& vertex : batch.vertices) {
                    if (std::fabs(vertex.color.x - accent.x) < 0.001f
                        && std::fabs(vertex.color.y - accent.y) < 0.001f
                        && std::fabs(vertex.color.z - accent.z) < 0.001f
                        && std::fabs(vertex.color.w - accent.w) < 0.001f) {
                        ++count;
                    }
                }
            }
            return count;
        };

        xel::graphics::DrawList normal;
        normal.set_full_clip({0.0f, 0.0f, 600.0f, 400.0f});
        dd->append_to(normal);
        assert(count_accent(normal) == 0);

        ui.set_focus(dd);
        ui.tick(0.3f);
        xel::graphics::DrawList focused;
        focused.set_full_clip({0.0f, 0.0f, 600.0f, 400.0f});
        dd->append_to(focused);
        assert(count_accent(focused) > 0);
        ui.set_focus(nullptr);
        const std::size_t base = floating(*ui.root()).size();

        // 焦点转移必须真正清掉 focused：否则 Dropdown 选完后边框会一直是强调色。
        ui.set_focus(dd);
        assert(dd->is_focused());
        ui.set_focus(nullptr);
        assert(!dd->is_focused());

        dd->open();
        ui.tick();
        assert(dd->is_open());
        assert(floating(*ui.root()).size() == base + 2); // scrim + list
        assert(dd->highlight() == 0);

        assert(dd->on_key_down(KeyCode::Down, Modifier::None));
        assert(dd->highlight() == 1);
        assert(dd->on_key_down(KeyCode::End, Modifier::None));
        assert(dd->highlight() == 2);
        assert(dd->on_key_down(KeyCode::Home, Modifier::None));
        assert(dd->highlight() == 0);
        assert(dd->on_key_down(KeyCode::Up, Modifier::None));
        assert(dd->highlight() == 0); // clamp

        assert(dd->on_key_down(KeyCode::Down, Modifier::None));
        assert(dd->on_key_down(KeyCode::Enter, Modifier::None));
        assert(!dd->is_open());
        assert(dd->selected() == 1);
        assert(changes == 1);
        assert(last == 1);
        ui.tick();
        assert(floating(*ui.root()).size() == base);

        // Esc 关闭且不改变选择。
        dd->open();
        ui.tick();
        assert(dd->is_open());
        assert(dd->on_key_down(KeyCode::Escape, Modifier::None));
        assert(!dd->is_open());
        assert(dd->selected() == 1);
        ui.tick();
        assert(floating(*ui.root()).size() == base);

        // Tab 关闭，不消费焦点事件。
        dd->open();
        ui.tick();
        assert(!dd->on_key_down(KeyCode::Tab, Modifier::None));
        assert(!dd->is_open());
        ui.tick();
        assert(floating(*ui.root()).size() == base);

        // 点击遮罩关闭。
        dd->open();
        ui.tick();
        assert(floating(*ui.root()).size() == base + 2);
        auto* scrim = floating(*ui.root())[base];
        assert(scrim->on_mouse_down({10.0f, 10.0f}, 0));
        assert(!dd->is_open());
        ui.tick();
        assert(floating(*ui.root()).size() == base);

        // 点击列表选项提交。
        dd->open();
        ui.tick();
        assert(floating(*ui.root()).size() == base + 2);
        auto* list = floating(*ui.root())[base + 1];
        const auto bounds = list->bounds();
        assert(bounds.size.x >= 160.0f);
        assert(bounds.size.y > 0.0f);

        // 弹层上下各留一份 padding：高度 = 行高 × 项数 + padding × 2（与 MenuBar 一致）。
        const auto drop_theme = xel::ui::Theme::dark();
        const float pad = drop_theme.padding;
        const float row = drop_theme.control_height;
        assert(std::fabs(bounds.size.y - (row * 3.0f + pad * 2.0f)) < 0.01f);

        assert(list->on_click({bounds.pos.x + 4.0f, bounds.pos.y + pad + row * 0.5f}, 0));
        assert(dd->selected() == 0);
        assert(!dd->is_open());
        ui.tick();
        assert(floating(*ui.root()).size() == base);

        // 列表行悬停高亮。
        dd->open();
        ui.tick();
        list = floating(*ui.root())[base + 1];
        const auto list_bounds = list->bounds();
        const float second_row_y = list_bounds.pos.y + pad + row * 1.5f;
        assert(list->on_mouse_move({list_bounds.pos.x + 4.0f, second_row_y}));
        assert(list->on_click({list_bounds.pos.x + 4.0f, second_row_y}, 0));
        assert(dd->selected() == 1);
        ui.tick();
        assert(floating(*ui.root()).size() == base);
    }

    // ---------- 再次点击自身按钮关闭 ----------
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 400.0f, 300.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(std::vector<std::string>{"A", "B"}, 0);
        auto* dd = dropdown.get();
        dd->set_pos(20.0f, 20.0f);
        root->add(std::move(dropdown));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();
        const auto base = floating(*ui.root()).size();

        assert(dd->on_mouse_down({30.0f, 30.0f}, 0));
        ui.tick();
        assert(dd->is_open());
        assert(floating(*ui.root()).size() == base + 2);
        assert(dd->on_mouse_down({30.0f, 30.0f}, 0));
        assert(!dd->is_open());
        ui.tick();
        assert(floating(*ui.root()).size() == base);
    }

    // ---------- 空选项不展开 ----------
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 400.0f, 300.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>();
        auto* dd = dropdown.get();
        root->add(std::move(dropdown));
        xel::ui::UISystem ui{std::move(root)};
        ui.tick();
        const auto before = floating(*ui.root()).size();
        dd->open();
        ui.tick();
        assert(!dd->is_open());
        assert(floating(*ui.root()).size() == before);
    }

    // ---------- 回归：通过事件系统点击下拉项后不悬垂 ----------
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 600.0f, 400.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(std::vector<std::string>{"A", "B", "C"}, 0);
        auto* dd = dropdown.get();
        dd->set_pos(40.0f, 40.0f);
        root->add(std::move(dropdown));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();

        auto mouse = [](xel::event::InputEvent::Type type, glm::vec2 pos) {
            xel::event::InputEvent e;
            e.type = type;
            e.mouse_pos = pos;
            return e;
        };

        // 悬停并点击按钮 → 展开
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseMove, {60.0f, 55.0f}));
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseButtonDown, {60.0f, 55.0f}));
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseButtonUp, {60.0f, 55.0f}));
        ui.tick();
        assert(dd->is_open());
        assert(ui.hovered() == dd);

        // 悬停到列表第二行
        auto* list = floating(*ui.root()).back();
        const auto bounds = list->bounds();
        const glm::vec2 row{bounds.pos.x + 8.0f, bounds.pos.y + 40.0f};
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseMove, row));
        ui.tick();
        assert(ui.hovered() == list);

        // 点击该行：提交并移除 overlay（此时 hovered_ 仍指向列表）
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseButtonDown, row));
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseButtonUp, row));
        assert(dd->selected() == 1);
        assert(!dd->is_open());

        // tick 会销毁已移除的 overlay，并把悬垂的 hover 目标清掉。
        ui.tick();
        assert(ui.hovered() == nullptr);

        // 再次移动鼠标不能崩溃。
        ui.dispatch(mouse(xel::event::InputEvent::Type::MouseMove, {300.0f, 300.0f}));
        assert(ui.hovered() == nullptr);
        ui.tick();
    }

    // ---------- 回归：清空子项后 hover 目标不能悬垂 ----------
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 400.0f, 300.0f);
        auto box = std::make_unique<xel::ui::Vbox>(0.0f, 0.0f, 300.0f, 200.0f);
        auto* box_ptr = box.get();
        auto rect = std::make_unique<xel::ui::ColorRect>(0.0f, 0.0f, 120.0f, 40.0f, glm::vec4{1.0f});
        auto* rect_ptr = rect.get();
        box->add(std::move(rect));
        root->add(std::move(box));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();

        xel::event::InputEvent move;
        move.type = xel::event::InputEvent::Type::MouseMove;
        move.mouse_pos = {20.0f, 20.0f};
        ui.dispatch(move);
        assert(ui.hovered() == rect_ptr);

        // 清空子项：下一次 tick 会销毁控件，hover 目标需要被清理。
        box_ptr->clear_children();
        ui.tick();
        assert(ui.hovered() == nullptr);

        ui.dispatch(move);
        assert(ui.hovered() == nullptr || ui.hovered() == box_ptr);
    }

    // 回归 owner 在浮层打开时被销毁 析构必须把 scrim/list 一起摘掉
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 600.0f, 400.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(
            std::vector<std::string>{"A", "B"}, 0);
        auto* ptr = dropdown.get();
        ptr->set_pos(40.0f, 40.0f);
        root->add(std::move(dropdown));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();
        ptr->open();
        ui.tick();
        assert(floating(*ui.root()).size() == 2);

        ui.root()->remove(ptr);
        ui.tick();
        assert(floating(*ui.root()).empty());
    }

    // root 在浮层打开时整体销毁 析构期间 remove() 不能修改 children_
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 600.0f, 400.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(
            std::vector<std::string>{"A", "B"}, 0);
        auto* ptr = dropdown.get();
        root->add(std::move(dropdown));
        root->layout();
        ptr->open();
        root->layout();
    }

    // 靠近底部时向上翻转并限制高度 列表内部可滚动
    {
        auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 300.0f, 200.0f);
        auto dropdown = std::make_unique<xel::ui::Dropdown>(
            std::vector<std::string>{"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"}, 0);
        auto* ptr = dropdown.get();
        ptr->set_pos(20.0f, 160.0f);
        root->add(std::move(dropdown));

        xel::ui::UISystem ui{std::move(root)};
        ui.tick();
        ptr->open();
        ui.tick();

        auto* list = floating(*ui.root()).back();
        const auto bounds = list->bounds();
        assert(bounds.pos.y >= 0.0f);
        assert(bounds.pos.y + bounds.size.y <= 200.0f);
        assert(bounds.size.y < 10.0f * ptr->row_height());
        assert(list->on_scroll({bounds.pos.x + 4.0f, bounds.pos.y + 4.0f}, {0.0f, -1.0f}));
    }

    std::cout << "ui dropdown tests passed\n";
    return 0;
}
