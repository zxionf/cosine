#include "ui/widgets/composites/context_menu.hpp"

namespace xel::ui
{
ContextMenu::ContextMenu(UIRoot& root, UISystem& uisys) : root_{&root}, uisys_{&uisys}
{
    install_hooks();
}

ContextMenu* ContextMenu::attach(UIRoot& root, UISystem& uisys)
{
    auto menu = std::unique_ptr<ContextMenu>(new ContextMenu(root, uisys));
    ContextMenu* raw = menu.get();
    root.add(std::move(menu));
    return raw;
}

ContextMenu::~ContextMenu()
{
    // 先释放按键捕获：否则路由器会持有已销毁的捕获目标
    release_capture();
    stack_.remove_overlays();
}

void ContextMenu::install_hooks()
{
    if (hooks_installed_) return;
    hooks_installed_ = true;

    detail::MenuStack::Hooks hooks;
    hooks.root = [this]() -> UIRoot* { return find_root(); };
    // 光标锚定：栈用 place_popup_at 按 anchor 摆放顶层菜单
    hooks.top_anchor = [this](int) {
        return Rect{anchor_, {1.0f, 1.0f}};
    };
    hooks.cursor_anchored = true;
    hooks.dismiss = [this]() { close(); };
    hooks.close_all = [this]() { close(); };
    // 遮罩上右键：先关再向来源重新索取（拿不到就保持关闭）
    hooks.scrim_right_click = [this](glm::vec2 pos) {
        Factory factory = factory_;
        close();
        if (factory) factory(pos);
    };
    stack_.set_hooks(std::move(hooks));
}

void ContextMenu::acquire_capture()
{
    if (uisys_ != nullptr) uisys_->set_key_capture(this);
}

void ContextMenu::release_capture()
{
    if (uisys_ != nullptr && uisys_->key_capture() == this) uisys_->set_key_capture(nullptr);
}

bool ContextMenu::open(ContextMenuRequest request)
{
    // 空菜单没有意义 打开只会留下一个空浮层
    if (request.items.empty()) {
        close();
        return false;
    }

    // 模态期间只允许模态子树里的控件发起右键菜单 否则菜单会被 Modal 遮罩盖住却仍收键
    if (Node* modal = root_ != nullptr ? root_->modal_top() : nullptr) {
        const Node* source = request.source;
        bool inside = false;
        for (const Node* node = source; node != nullptr; node = node->parent()) {
            if (node == modal) {
                inside = true;
                break;
            }
        }
        if (source == nullptr || !inside) return false;
    }

    anchor_ = request.pos;
    source_ = request.source;
    // 先释放捕获再重开：否则下面 open() 重建浮层时 捕获会指向即将被移除的旧浮层
    release_capture();
    stack_.reset(std::move(request.items));
    if (!stack_.open()) return false;
    stack_.update_geometry();
    acquire_capture();
    return true;
}

void ContextMenu::close()
{
    stack_.remove_overlays();
    source_ = nullptr;
    release_capture();
}

bool ContextMenu::on_key_down(event::KeyCode key, event::Modifier)
{
    if (!stack_.is_open()) return false;

    switch (key) {
        case event::KeyCode::Escape:
            close();
            return true;
        case event::KeyCode::Down:
            stack_.move_highlight(1);
            return true;
        case event::KeyCode::Up:
            stack_.move_highlight(-1);
            return true;
        case event::KeyCode::Home:
            stack_.set_highlight_edge(false);
            return true;
        case event::KeyCode::End:
            stack_.set_highlight_edge(true);
            return true;
        case event::KeyCode::Right: {
            auto* active = stack_.active_popup();
            const int index = active != nullptr ? active->keyboard_highlight() : -1;
            if (active != nullptr && index >= 0 &&
                index < static_cast<int>(active->items().size()) &&
                active->items()[static_cast<std::size_t>(index)].has_submenu()) {
                stack_.move_into_submenu();
                return true;
            }
            return false;
        }
        case event::KeyCode::Left:
            return stack_.back_to_parent();
        case event::KeyCode::Enter:
        case event::KeyCode::Space:
            return stack_.activate_highlighted();
        default:
            return false;
    }
}
} // namespace xel::ui
