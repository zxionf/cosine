#include "ui/system/root.hpp"
#include "ui/input/hit_test.hpp"
#include "ui/widgets/primitives/scrim.hpp"

#include <algorithm>

namespace xel::ui
{
UIRoot::UIRoot(float x, float y, float width, float height)
{
    set_pos(x, y);
    set_size(width, height);
    set_context(&context_storage_);
    install_modal_hooks();
}

UIRoot::~UIRoot()
{
    destroying_ = true;
    // 先显式清空子树 子控件析构仍能访问 root 但 remove() 已变成 no-op
    clear_children();
    trash_.clear();
}

void UIRoot::install_modal_hooks()
{
    modal_.set_hooks(ModalStack::Hooks{
        .create_scrim = [this]() -> Node* {
            auto scrim = std::make_unique<Scrim>();
            Scrim* raw = scrim.get();
            add(std::move(scrim));
            mark_layout_dirty();
            return raw;
        },
        .remove_node = [this](Node* node) { remove(node); },
        .get_focus = [this]() -> Node* { return focus_getter_ ? focus_getter_() : nullptr; },
        .set_focus = [this](Node* node) { if (focus_setter_) focus_setter_(node); },
    });
}

void UIRoot::remove(Node* child)
{
    if (!child || destroying_) return;
    for (std::size_t i = 0; i < child_count(); ++i) {
        if (child_at(i) != child) continue;
        // 先移入 trash_ 延后销毁：事件回调里可能还在使用该控件
        if (auto owned = detach_child(i)) {
            trash_.push_back(std::move(owned));
            mark_layout_dirty();
        }
        return;
    }
}

void UIRoot::set_focus_hooks(FocusGetter getter, FocusSetter setter)
{
    focus_getter_ = std::move(getter);
    focus_setter_ = std::move(setter);
}

void UIRoot::clear_focus_hooks()
{
    focus_getter_ = {};
    focus_setter_ = {};
}

void UIRoot::purge_trash()
{
    // 析构期间控件可能继续 remove() 其它浮层 (MenuBar / Dropdown 析构)
    // 直接 clear() 会在析构回调里修改同一个 vector 所以先换出再清
    while (!trash_.empty()) {
        std::vector<std::unique_ptr<Node>> pending;
        pending.swap(trash_);
        pending.clear();
    }
}

void UIRoot::set_theme(const Theme& value)
{
    // 主题可变性的单一入口：set_theme 推进本 context 的 revision
    // 所有依赖主题的派生缓存（样式过渡）据此重建
    context_storage_.set_theme(value);
    set_context(&context_storage_);
    // 度量缓存也要递归失效 且所有节点标脏（局部布局早退依赖子树 dirty）
    invalidate_measure_recursive();
    mark_layout_dirty_recursive();
}

void UIRoot::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    // 主题级开关：关掉后所有图元保留浮点坐标（亚像素绘制 用于对照）
    list.set_snap(ctx.snap);
    // 统一按 layer 升序 → z 升序绘制；overlay 不再单独在 children 之上
    for (Node* widget : layer_paint_order()) {
        if (widget->visible()) widget->append_to(list);
    }
    if (is_debug()) append_debug_tree(list);
}

void UIRoot::layout_child(Node& child)
{
    // 隐藏子项完全不参与布局（仍保留已有几何 重新可见时会被重排）
    if (child.display() == Node::Display::Hidden) return;
    // 铺满父容器的控件（如模态遮罩）不做测量协商
    if (child.fills_parent()) {
        child.arrange({bounds_.pos, bounds_.size});
        return;
    }
    // 顶层 Fill 模式：同时声明 fill_x/fill_y 的子项（顶层 Vbox 外壳）直接铺满 root
    // 其余子项（窗口/弹层）保留原有坐标语义
    if (child.fill_x() && child.fill_y()) {
        child.arrange({bounds_.pos, bounds_.size});
        return;
    }
    const glm::vec2 child_size = Node::measure_child(child, bounds_.size);
    child.arrange({
        {bounds_.pos.x + child.x(), bounds_.pos.y + child.y()},
        child_size
    });
}

void UIRoot::layout()
{
    purge_trash();
    // 剔除悬空帧并归一化模态 z（窗口可能被父容器直接销毁 没走 pop_modal）
    modal_.tidy([this](const Node* node) { return input::contains(this, node); });

    const bool bounds_changed = !has_root_rect_ || bounds_.pos != last_root_rect_.pos ||
                               bounds_.size != last_root_rect_.size;
    // 整轮布局都在 LayoutPassScope 内：arrange 里的几何写入只失效缓存 不重新标记脏
    // 不再全局推进 layout epoch：标记脏时已沿祖先链失效测量缓存
    // 保留未改动子树/控件在跨帧布局间的缓存命中 避免局部标脏导致全树重测
    LayoutPassScope layout_pass;
    for (auto& child : children()) {
        if (!bounds_changed && !child->layout_dirty()) continue;
        layout_child(*child);
    }
    last_root_rect_ = bounds_;
    has_root_rect_ = true;
    // 收尾：清除整棵树的本轮脏标记（早退传播依赖它）
    clear_layout_dirty_recursive();
}

void UIRoot::push_modal(Node* window, bool with_scrim)
{
    modal_.push(window, with_scrim);
    mark_layout_dirty();
}

void UIRoot::pop_modal(Node* window)
{
    modal_.pop(window);
    mark_layout_dirty();
}

glm::vec2 UIRoot::measure(glm::vec2 constraints)
{
    (void)constraints;
    return bounds_.size;
}

void UIRoot::arrange(Rect slot)
{
    set_geometry(slot);
    layout();
}
} // namespace xel::ui
