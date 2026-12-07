#include "events/key_code.hpp"
#include "ui/node.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/context_menu.hpp"
#include "ui/widgets/composites/menu_popup.hpp"
#include "ui/widgets/containers/vbox.hpp"

#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>

// Release（NDEBUG）下 assert 会被裁掉；带副作用的调用不能直接写进 assert
#define CHECK(expr)                \
    do {                           \
        const bool ok__ = (expr);  \
        (void)ok__;                \
        assert(ok__);              \
    } while (false)

namespace
{
using namespace xel;

std::vector<ui::Node*> floating(const ui::UIRoot& root)
{
    std::vector<ui::Node*> out;
    for (const auto& child : root.children()) {
        if (child->layer() != ui::Node::Layer::Content) out.push_back(child.get());
    }
    return out;
}

using xel::event::InputEvent;
using xel::event::KeyCode;

InputEvent mouse(InputEvent::Type type, glm::vec2 pos, int button = 0)
{
    InputEvent event;
    event.type = type;
    event.mouse_pos = pos;
    event.mouse_button = button;
    return event;
}

InputEvent key(KeyCode code)
{
    InputEvent event;
    event.type = InputEvent::Type::KeyDown;
    event.key = code;
    return event;
}

// 右键目标：记录收到的右键次数并把位置转发给回调
class RightTarget : public ui::Node
{
public:
    RightTarget()
    {
        set_size(600.0f, 400.0f);
        set_preferred_size({600.0f, 400.0f});
    }
    bool on_right_click(glm::vec2 pos) override
    {
        ++right_clicks;
        last = pos;
        if (handler) handler(pos);
        return true;
    }
    bool focusable() const override { return true; }
    int right_clicks = 0;
    glm::vec2 last{0.0f, 0.0f};
    std::function<void(glm::vec2)> handler;
};

struct Fixture
{
    ui::UIRoot* root = nullptr;
    ui::UISystem* ui = nullptr;
    ui::ContextMenu* menu = nullptr;
    RightTarget* target = nullptr;

    int undo = 0;
    int redo = 0;
    int delete_calls = 0;
    int sub_calls = 0;

    Fixture()
    {
        auto owned = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 800.0f, 600.0f);
        root = owned.get();
        auto* sys = new ui::UISystem(std::move(owned));
        ui = sys;

        auto node = std::make_unique<RightTarget>();
        target = node.get();
        root->add(std::move(node));

        // 所有权交给 root 这里只取裸指针（与编辑器一致）
        menu = ui::ContextMenu::attach(*root, *ui);
        target->handler = [this](glm::vec2 pos) { open_at(pos); };
        // 遮罩上右键：重新向目标索取菜单（模拟编辑器的 provider）
        menu->set_factory([this](glm::vec2 pos) { return open_at(pos); });

        ui->tick();
    }

    std::vector<ui::MenuItem> items()
    {
        std::vector<ui::MenuItem> list;
        list.push_back(ui::MenuItem::make("Undo", [this] { ++undo; }, "Ctrl+Z"));
        list.push_back(ui::MenuItem::make("Redo", [this] { ++redo; }, "Ctrl+Y"));
        list.push_back(ui::MenuItem::separator_item());
        list.push_back(ui::MenuItem::make("Delete", [this] { ++delete_calls; }, "Delete"));
        list.push_back(ui::MenuItem::submenu("More", {
            ui::MenuItem::make("Nested", [this] { ++sub_calls; }),
        }));
        return list;
    }

    bool open_at(glm::vec2 pos)
    {
        ui::ContextMenuRequest request;
        request.items = items();
        request.pos = pos;
        request.source = target;
        return menu->open(std::move(request));
    }

    void right_click(glm::vec2 pos)
    {
        ui->dispatch(mouse(InputEvent::Type::MouseButtonDown, pos, 1));
        ui->dispatch(mouse(InputEvent::Type::MouseButtonUp, pos, 1));
    }

    ui::detail::MenuPopup* popup_at(std::size_t index) const
    {
        const auto list = floating(*root);
        if (index >= list.size()) return nullptr;
        return dynamic_cast<ui::detail::MenuPopup*>(list[index]);
    }

    // 顶层菜单弹层（scrim 之后那个）
    ui::detail::MenuPopup* top_popup() const
    {
        for (ui::Node* node : floating(*root)) {
            if (auto* popup = dynamic_cast<ui::detail::MenuPopup*>(node)) return popup;
        }
        return nullptr;
    }
};

void test_open_on_right_click()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();

    assert(f.target->right_clicks == 1);
    assert(f.menu->is_open());
    assert(f.menu->source() == f.target);

    // scrim + 顶层弹层
    assert(floating(*f.root).size() == 2);
    auto* popup = f.top_popup();
    assert(popup != nullptr);
    // 锚定在光标处（右下方向 且夹在视口内）
    assert(popup->bounds().pos.x >= 200.0f - 4.0f);
    assert(popup->bounds().pos.y >= 300.0f);
}

void test_right_drag_does_not_open()
{
    Fixture f;
    // 按下后移动超过 slop 再抬起：属于拖拽 不应弹菜单
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonDown, {200.0f, 300.0f}, 1));
    f.ui->dispatch(mouse(InputEvent::Type::MouseMove, {260.0f, 340.0f}));
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonUp, {260.0f, 340.0f}, 1));
    f.ui->tick();

    assert(f.target->right_clicks == 0);
    assert(!f.menu->is_open());
    assert(floating(*f.root).empty());
}

void test_click_item_runs_action_and_closes()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();

    auto* popup = f.top_popup();
    assert(popup != nullptr);
    const auto bounds = popup->bounds();
    // 第一项 Undo
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonDown,
                         {bounds.pos.x + 20.0f, popup->item_top(0) + 6.0f}));
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonUp,
                         {bounds.pos.x + 20.0f, popup->item_top(0) + 6.0f}));
    f.ui->tick();

    assert(f.undo == 1);
    assert(!f.menu->is_open());
    assert(floating(*f.root).empty());
}

void test_click_outside_closes()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();
    assert(f.menu->is_open());

    // 点遮罩空白处：关闭且不产生动作
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonDown, {700.0f, 60.0f}));
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonUp, {700.0f, 60.0f}));
    f.ui->tick();

    assert(!f.menu->is_open());
    assert(f.undo == 0);
    assert(floating(*f.root).empty());
}

void test_keyboard_navigation_via_capture()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();
    assert(f.menu->is_open());
    // 右键菜单不抢焦点
    assert(f.ui->focused() == nullptr);
    assert(f.ui->key_capture() == f.menu);

    auto* popup = f.top_popup();
    assert(popup->keyboard_highlight() == 0);
    f.ui->dispatch(key(KeyCode::Down));
    assert(popup->keyboard_highlight() == 1);

    // End 跳到最后一个可执行项（More）
    f.ui->dispatch(key(KeyCode::End));
    assert(popup->keyboard_highlight() == 4);

    // Esc 关闭并释放捕获
    f.ui->dispatch(key(KeyCode::Escape));
    f.ui->tick();
    assert(!f.menu->is_open());
    assert(f.ui->key_capture() == nullptr);
    assert(f.undo == 0);
}

void test_keyboard_enter_activates()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();
    f.ui->dispatch(key(KeyCode::Down));
    f.ui->dispatch(key(KeyCode::Enter));
    f.ui->tick();

    assert(f.redo == 1);
    assert(!f.menu->is_open());
    assert(f.ui->key_capture() == nullptr);
}

void test_submenu_hover_and_nested_action()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();

    auto* top = f.top_popup();
    assert(top != nullptr);
    top->on_mouse_move({top->bounds().pos.x + 10.0f, top->item_top(4) + 6.0f});
    assert(f.menu->is_open());
    // scrim + 顶层 + 子菜单
    assert(floating(*f.root).size() == 3);

    auto* sub = f.popup_at(2);
    assert(sub != nullptr);
    sub->on_mouse_move({sub->bounds().pos.x + 10.0f, sub->item_top(0) + 6.0f});
    CHECK(sub->on_click({sub->bounds().pos.x + 10.0f, sub->item_top(0) + 6.0f}, 0));
    f.ui->tick();

    assert(f.sub_calls == 1);
    assert(!f.menu->is_open());
    assert(floating(*f.root).empty());
}

void test_disabled_item_ignored()
{
    Fixture f;
    ui::ContextMenuRequest request;
    request.items = {
        ui::MenuItem::make("Disabled", [&f] { ++f.undo; }, "", false),
    };
    request.pos = {200.0f, 300.0f};
    request.source = f.target;
    CHECK(f.menu->open(std::move(request)));
    f.ui->tick();

    auto* popup = f.top_popup();
    assert(popup != nullptr);
    CHECK(popup->on_click({popup->bounds().pos.x + 10.0f, popup->item_top(0) + 6.0f}, 0));
    f.ui->tick();
    assert(f.undo == 0);
    assert(f.menu->is_open()); // 无效项不关闭
    f.menu->close();
}

void test_reopen_at_new_position()
{
    Fixture f;
    f.right_click({200.0f, 300.0f});
    f.ui->tick();
    auto* first = f.top_popup();
    const glm::vec2 before = first->bounds().pos;

    f.right_click({520.0f, 120.0f});
    f.ui->tick();
    assert(f.menu->is_open());
    // 关闭重开后仍是「一份遮罩 + 一份顶层菜单」 位置跟着光标走
    assert(floating(*f.root).size() == 2);
    auto* second = f.top_popup();
    assert(second != nullptr);
    assert(second->bounds().pos != before);
    assert(second->bounds().pos.x >= 520.0f - 4.0f);
    f.menu->close();
}

void test_empty_menu_does_not_open()
{
    Fixture f;
    ui::ContextMenuRequest request;
    request.pos = {200.0f, 300.0f};
    CHECK(!f.menu->open(std::move(request)));
    assert(!f.menu->is_open());
    assert(floating(*f.root).empty());
}

void test_focus_is_preserved()
{
    Fixture f;
    f.ui->set_focus(f.target);
    f.right_click({200.0f, 300.0f});
    f.ui->tick();

    assert(f.menu->is_open());
    // 右键菜单不改变焦点
    assert(f.ui->focused() == f.target);
    f.menu->close();
    assert(f.ui->focused() == f.target);
}

// demo 里的右键区被包在容器里：确认容器内节点也能收到右键
void test_nested_region_right_click()
{
    Fixture f;
    auto box = std::make_unique<ui::Vbox>(0.0f, 0.0f, 400.0f, 200.0f);
    auto* box_ptr = box.get();
    auto region = std::make_unique<RightTarget>();
    auto* region_ptr = region.get();
    region->set_size(400.0f, 96.0f);
    region->set_preferred_size({400.0f, 96.0f});
    box_ptr->add(std::move(region));
    f.root->add(std::move(box));
    f.ui->tick();

    const auto bounds = region_ptr->bounds();
    assert(bounds.size.y > 0.0f);
    const glm::vec2 pos{bounds.pos.x + 10.0f, bounds.pos.y + 10.0f};
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonDown, pos, 1));
    f.ui->dispatch(mouse(InputEvent::Type::MouseButtonUp, pos, 1));
    f.ui->tick();
    assert(region_ptr->right_clicks == 1);
}

void test_modal_blocks_foreign_menu()
{
    Fixture f;
    // 一个模态窗口（用普通 Node 冒充 只要有 Modal 层即可）
    auto modal_owner = std::make_unique<ui::Node>();
    auto* modal = modal_owner.get();
    modal->set_size(200.0f, 100.0f);
    modal->set_preferred_size({200.0f, 100.0f});
    f.root->add(std::move(modal_owner));
    f.root->push_modal(modal);
    f.ui->tick();

    // 来源在模态子树之外：拒绝
    ui::ContextMenuRequest request;
    request.items = f.items();
    request.pos = {10.0f, 10.0f};
    request.source = f.target;
    CHECK(!f.menu->open(std::move(request)));
    assert(!f.menu->is_open());

    // 来源在模态子树之内：允许
    request.items = f.items();
    request.source = modal;
    CHECK(f.menu->open(std::move(request)));
    assert(f.menu->is_open());
    f.menu->close();
    f.root->pop_modal(modal);
}

} // namespace

int main()
{
    test_open_on_right_click();
    test_right_drag_does_not_open();
    test_click_item_runs_action_and_closes();
    test_click_outside_closes();
    test_keyboard_navigation_via_capture();
    test_keyboard_enter_activates();
    test_submenu_hover_and_nested_action();
    test_disabled_item_ignored();
    test_reopen_at_new_position();
    test_empty_menu_does_not_open();
    test_focus_is_preserved();
    test_nested_region_right_click();
    test_modal_blocks_foreign_menu();
    std::printf("context menu tests passed\n");
    return 0;
}
