#include "ui/widgets/composites/dialog.hpp"
#include "ui/system/ui_system.hpp"

#include <cassert>
#include <iostream>
#include <memory>

namespace
{
// 浮层 = layer 非 Content 的 root 子项（弹层 / 菜单 / 模态 / 提示）
// 浮层不再是单独的 overlay 列表：它们就是 root 的普通子项 靠 Layer 叠在上面
std::vector<xel::ui::Node*> floating(const xel::ui::UIRoot& root)
{
    std::vector<xel::ui::Node*> out;
    for (const auto& child : root.children()) {
        if (child->layer() != xel::ui::Node::Layer::Content) out.push_back(child.get());
    }
    return out;
}

using xel::event::InputEvent;
using xel::event::KeyCode;

InputEvent mouse(InputEvent::Type type, glm::vec2 pos)
{
    InputEvent event;
    event.type = type;
    event.mouse_pos = pos;
    return event;
}

InputEvent key(KeyCode code)
{
    InputEvent event;
    event.type = InputEvent::Type::KeyDown;
    event.key = code;
    return event;
}

glm::vec2 center(const xel::ui::Node& widget)
{
    const auto bounds = widget.bounds();
    return {bounds.pos.x + bounds.size.x * 0.5f, bounds.pos.y + bounds.size.y * 0.5f};
}
} // namespace

int main()
{
    auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 1000.0f, 700.0f);
    xel::ui::UISystem ui{std::move(root)};
    auto* root_ptr = ui.root();
    ui.tick();

    // 构造对话框卡片：标题 + 正文 + 两个操作按钮
    auto dialog = std::make_unique<xel::ui::Dialog>("Delete project?", 420.0f);
    dialog->set_message("This removes 3 keyframes. You can undo it later.");
    auto* dialog_ptr = dialog.get();

    int cancel_calls = 0;
    int delete_calls = 0;
    auto* cancel = dialog->add_action("Cancel", [&cancel_calls] { ++cancel_calls; });
    auto* confirm = dialog->add_action("Delete", [&delete_calls] { ++delete_calls; }, true);
    assert(dialog->action_count() == 2);
    assert(dialog->action(0) == cancel);
    assert(dialog->action(1) == confirm);
    assert(cancel->variant() == xel::ui::ButtonVariant::Secondary);
    assert(confirm->variant() == xel::ui::ButtonVariant::Primary);
    assert(dialog->preferred_focus() == confirm);
    assert(dialog->message().find("keyframes") != std::string::npos);

    int close_calls = 0;
    auto* host = xel::ui::show_dialog(*root_ptr, std::move(dialog), [&close_calls] { ++close_calls; });
    ui.tick();

    assert(host != nullptr);
    assert(floating(*root_ptr).size() == 1);
    assert(floating(*root_ptr).front() == host);
    assert(!host->closed());
    assert(host->dialog() == dialog_ptr);

    // 对话框内容区位于窗口中央
    const auto bounds = dialog_ptr->bounds();
    assert(bounds.size.x >= 420.0f - 0.5f);
    assert(bounds.pos.x > 200.0f && bounds.pos.x < 300.0f);
    assert(bounds.pos.y > 100.0f);

    // 点击遮罩关闭
    ui.dispatch(mouse(InputEvent::Type::MouseButtonDown, {6.0f, 6.0f}));
    ui.dispatch(mouse(InputEvent::Type::MouseButtonUp, {6.0f, 6.0f}));
    assert(close_calls == 1);
    ui.tick();
    assert(floating(*root_ptr).empty());

    // 点击操作按钮：先触发回调 再由调用方关闭
    auto dialog2 = std::make_unique<xel::ui::Dialog>("Confirm", 360.0f);
    dialog2->set_message("Proceed?");
    xel::ui::DialogHost* host2 = nullptr;
    auto* ok = dialog2->add_action("OK", [&] {
        ++delete_calls;
        host2->close();
    }, true);
    host2 = xel::ui::show_dialog(*root_ptr, std::move(dialog2), [&close_calls] { ++close_calls; });
    ui.tick();

    ui.dispatch(mouse(InputEvent::Type::MouseButtonDown, center(*ok)));
    ui.dispatch(mouse(InputEvent::Type::MouseButtonUp, center(*ok)));
    assert(delete_calls == 1);
    assert(close_calls == 2);
    ui.tick();
    assert(floating(*root_ptr).empty());

    // Esc 关闭（按键从焦点控件冒泡到宿主）
    auto dialog3 = std::make_unique<xel::ui::Dialog>("Escape test", 320.0f);
    auto* host3 = xel::ui::show_dialog(*root_ptr, std::move(dialog3), [&close_calls] { ++close_calls; });
    ui.tick();
    ui.set_focus(host3->preferred_focus());
    ui.dispatch(key(KeyCode::Escape));
    assert(host3->closed());
    assert(close_calls == 3);
    ui.tick();
    assert(floating(*root_ptr).empty());

    // 不可关闭的对话框：点击遮罩与 Esc 都无效
    auto dialog4 = std::make_unique<xel::ui::Dialog>("Must answer", 320.0f);
    dialog4->set_dismissable(false);
    auto* host4 = xel::ui::show_dialog(*root_ptr, std::move(dialog4), [&close_calls] { ++close_calls; });
    ui.tick();
    ui.dispatch(mouse(InputEvent::Type::MouseButtonDown, {6.0f, 6.0f}));
    ui.dispatch(key(KeyCode::Escape));
    assert(!host4->closed());
    assert(close_calls == 3);
    host4->close();
    ui.tick();
    assert(floating(*root_ptr).empty());
    assert(close_calls == 4);

    // 关闭事件本身能让宿主安全移除自己（不重复回调）
    auto dialog5 = std::make_unique<xel::ui::Dialog>("Once", 300.0f);
    auto* host5 = xel::ui::show_dialog(*root_ptr, std::move(dialog5), [&close_calls] { ++close_calls; });
    ui.tick();
    host5->close();
    host5->close();
    assert(close_calls == 5);

    // 小视口 高度上限必须按 dialog_min_height 裁剪 不能溢出 root
    {
        auto small_root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 320.0f, 160.0f);
        xel::ui::UISystem small{std::move(small_root)};
        small.tick();

        auto tall = std::make_unique<xel::ui::Dialog>("Tall", 260.0f);
        for (int i = 0; i < 16; ++i) {
            tall->add(std::make_unique<xel::ui::Label>("row", 14.0f));
        }
        auto* tall_host = xel::ui::show_dialog(*small.root(), std::move(tall));
        small.tick();

        const float margin = small.root()->ui_theme().dialog_margin;
        const auto bounds = tall_host->dialog()->bounds();
        assert(bounds.size.y <= 160.0f - margin * 2.0f + 0.5f);
        assert(bounds.pos.y >= margin - 0.5f);
        assert(bounds.pos.y + bounds.size.y <= 160.0f - margin + 0.5f);
        tall_host->close();
        small.tick();
    }

    std::cout << "dialog tests passed\n";
    return 0;
}
