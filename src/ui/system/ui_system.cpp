#include "ui/system/ui_system.hpp"

namespace xel::ui
{
UISystem::UISystem(std::unique_ptr<UIRoot> root) : root_{std::move(root)}
{
    if (root_) {
        root_->mark_layout_dirty();
        install_focus_hooks();
    }
    router_.set_root(root_.get());
    router_.set_context(context());
}

void UISystem::set_viewport(glm::vec2 framebuffer_size)
{
    if (framebuffer_size.x <= 0.0f || framebuffer_size.y <= 0.0f) return;
    if (framebuffer_size == viewport_ && !scale_dirty_) return;
    viewport_ = framebuffer_size;
    viewport_dirty_ = true;
    redraw_requested_ = true;
}

void UISystem::install_focus_hooks()
{
    if (!root_) return;
    root_->set_focus_hooks([this]() -> Node* { return router_.focused(); },
                           [this](Node* widget) { router_.set_focus(widget); });
}

UISystem::~UISystem()
{
    if (root_) root_->clear_focus_hooks();
}

void UISystem::prune_stale_targets()
{
    router_.prune();
}

bool UISystem::tick()
{
    return tick(1.0f / 60.0f);
}

void UISystem::tick_at_size(glm::vec2 logical_size, float dt)
{
    if (logical_size.x <= 0.0f || logical_size.y <= 0.0f) return;
    prune_stale_targets();
    elapsed_ += dt;
    router_.set_elapsed(elapsed_);
    router_.update();
    if (!root_) return;
    root_->set_pos(0.0f, 0.0f);
    root_->set_size(logical_size);
    root_->mark_layout_dirty();
    root_->layout();
    root_->clear_layout_dirty();
    update_tree(root_.get(), dt);
    redraw_requested_ = false;
}

bool UISystem::tick(float dt)
{
    // 先清理悬垂目标 再触发 layout（layout 会销毁已移除的 overlay）
    bool activity = redraw_requested_;
    redraw_requested_ = false;
    prune_stale_targets();

    // 指针手势的时间基准：用自身 dt 累加 不依赖系统时钟
    elapsed_ += dt;
    router_.set_elapsed(elapsed_);
    router_.update();

    bool resized = false;
    if (viewport_dirty_ || scale_dirty_) {
        // 物理 extent → 逻辑尺寸；投影与输入按同一比例换算
        // 尺寸变化只在 tick 里落地：dispatch 回调里改 root 会在事件派发中途重排
        viewport_dirty_ = false;
        scale_dirty_ = false;
        activity = true;
        if (viewport_.x > 0.0f && viewport_.y > 0.0f) {
            root_->set_pos(0, 0);
            root_->set_size(viewport_ / ui_scale_);
            root_->mark_layout_dirty();
            resized = true;
        }
    }

    if (resized || root_->layout_dirty()) {
        activity = true;
        root_->layout();
        root_->clear_layout_dirty();
    }

    // 布局完成后再推进动画：过渡只改颜色 不会触发重排
    activity = update_tree(root_.get(), dt) || activity;
    return activity;
}

bool UISystem::update_tree(Node* widget, float dt)
{
    if (!widget || !widget->visible()) return false;
    bool activity = widget->update(dt);
    const auto& children = widget->children();
    if (children.size() < 2) {
        if (!children.empty()) {
            activity = update_tree(children.front().get(), dt) || activity;
        }
        return activity;
    }
    const Node::Layer first_layer = children.front()->layer();
    const int first_z = children.front()->z_index();
    bool uniform = true;
    for (const auto& child : children) {
        if (child->layer() != first_layer || child->z_index() != first_z) {
            uniform = false;
            break;
        }
    }
    if (uniform) {
        for (const auto& child : children) {
            activity = update_tree(child.get(), dt) || activity;
        }
        return activity;
    }
    for (xel::ui::Node* child : widget->layer_paint_order()) {
        activity = update_tree(child, dt) || activity;
    }
    return activity;
}

void UISystem::dispatch(const event::InputEvent& event)
{
    redraw_requested_ = true;
    // 全局快捷键优先：宿主吃掉后不再进控件树（返回 true 表示已处理）
    if (event.type == event::InputEvent::Type::KeyDown && global_key_ && global_key_(event)) return;
    router_.dispatch(event);
}

void UISystem::set_focus(Node* widget)
{
    redraw_requested_ = true;
    router_.set_focus(widget);
}

void UISystem::focus_next(bool backwards)
{
    redraw_requested_ = true;
    router_.focus_next(backwards);
}

void UISystem::set_double_click_ms(float ms) { router_.set_thresholds({ms, router_.thresholds().long_press_ms, router_.thresholds().double_click_slop}); }
void UISystem::set_long_press_ms(float ms) { router_.set_thresholds({router_.thresholds().double_click_ms, ms, router_.thresholds().double_click_slop}); }
void UISystem::set_double_click_slop(float slop) { router_.set_thresholds({router_.thresholds().double_click_ms, router_.thresholds().long_press_ms, slop}); }
} // namespace xel::ui
