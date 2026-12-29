#include "ui/node.hpp"

#include "graphics/text/font_atlas.hpp"
#include "ui/layout/measure_child.hpp"
#include "ui/paint/painters.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>
#include <iterator>

namespace xel::ui
{
namespace
{
// 布局阶段深度：>0 时 mark_layout_dirty 只失效缓存、不重新标记脏
int g_layout_pass_depth = 0;
// 布局轮次：每轮 UIRoot::layout() 推进一次
std::uint64_t g_layout_epoch = 1;
} // namespace

std::uint64_t layout_epoch()
{
    return g_layout_epoch;
}

void advance_layout_epoch()
{
    ++g_layout_epoch;
}

bool in_layout_pass()
{
    return g_layout_pass_depth > 0;
}

LayoutPassScope::LayoutPassScope()
{
    ++g_layout_pass_depth;
}

LayoutPassScope::~LayoutPassScope()
{
    --g_layout_pass_depth;
}

Node::Node() = default;

Node::~Node() = default;

const Theme& Node::ui_theme() const
{
    if (auto* ctx = context()) return ctx->theme();
    // 无 context（独立控件/构造期）：只读默认主题 没有进程级可变回退
    return theme();
}

graphics::FontAtlas* Node::font_atlas() const
{
    // 图集只经 UIContext 注入；没有 context 就不画文字
    if (auto* ctx = context()) return ctx->font_atlas;
    return nullptr;
}

// ── 事件：单一入口 默认转发到 17 个钩子 ──
bool Node::on_event(input::Event& event)
{
    switch (event.kind) {
        case input::Event::Kind::MouseMove:   return on_mouse_move(event.pos);
        case input::Event::Kind::MouseEnter:  on_mouse_enter(); return false;
        case input::Event::Kind::MouseLeave:  on_mouse_leave(); return false;
        case input::Event::Kind::Hover:       on_hover(event.pos); return false;
        case input::Event::Kind::MouseDown:   return on_mouse_down(event.pos, event.button);
        case input::Event::Kind::MouseUp:     return on_mouse_up(event.pos, event.button);
        case input::Event::Kind::Click:       return on_click(event.pos, event.button);
        case input::Event::Kind::RightClick:  return on_right_click(event.pos);
        case input::Event::Kind::DoubleClick: return on_double_click(event.pos, event.button);
        case input::Event::Kind::LongPress:   return on_long_press(event.pos, event.button);
        case input::Event::Kind::Scroll:      return on_scroll(event.pos, event.scroll);
        case input::Event::Kind::KeyDown:     return on_key_down(event.key, event.mods);
        case input::Event::Kind::KeyUp:       return on_key_up(event.key, event.mods);
        case input::Event::Kind::Char:        return on_char(event.codepoint);
        case input::Event::Kind::ImePreedit:  return false;
        case input::Event::Kind::ImeCommit:   return false;
        case input::Event::Kind::FocusGained: on_focus_gained(); return false;
        case input::Event::Kind::FocusLost:   on_focus_lost(); return false;
    }
    return false;
}

// ── 树：容纳子节点是 Node 的能力 ────────────────────────────────────
void Node::adopt(std::unique_ptr<Node> child)
{
    child->set_parent(this);
    child->attached_ = true;
    child->set_context(context());
    children_.push_back(std::move(child));
    bump_structure_version();
    mark_layout_dirty();
}

void Node::clear_children()
{
    if (Node* host = child_container(); host != this) {
        host->clear_children();
        return;
    }
    if (children_.empty()) return;
    for (auto& child : children_) child->attached_ = false;
    children_.clear();
    bump_structure_version();
    mark_layout_dirty();
}

std::unique_ptr<Node> Node::detach_child(std::size_t index)
{
    if (Node* host = child_container(); host != this) return host->detach_child(index);
    if (index >= children_.size()) return nullptr;
    auto owned = std::move(children_[index]);
    owned->attached_ = false;
    children_.erase(children_.begin() + static_cast<std::ptrdiff_t>(index));
    bump_structure_version();
    mark_layout_dirty();
    return owned;
}

void Node::replace_child(std::size_t index, std::unique_ptr<Node> child)
{
    if (Node* host = child_container(); host != this) {
        host->replace_child(index, std::move(child));
        return;
    }
    if (index >= children_.size() || !child) return;
    children_[index]->attached_ = false;
    child->set_parent(this);
    child->attached_ = true;
    child->set_context(context());
    children_[index] = std::move(child);
    bump_structure_version();
    mark_layout_dirty();
}

void Node::raise_child(Node* child)
{
    if (Node* host = child_container(); host != this) {
        host->raise_child(child);
        return;
    }
    if (!child) return;
    for (auto it = children_.begin(); it != children_.end(); ++it) {
        if (it->get() != child) continue;
        if (std::next(it) == children_.end()) return;
        auto owned = std::move(*it);
        children_.erase(it);
        children_.push_back(std::move(owned));
        bump_structure_version();
        mark_layout_dirty();
        return;
    }
}

void Node::bump_structure_version()
{
    for (Node* node = this; node != nullptr; node = node->parent()) {
        node->layout_state_.bump_structure_version();
    }
}

// 排序与命中（layer 升序 → z 升序；稳定）—— 实现细节 不进头文件
namespace
{
std::vector<Node*> sorted_paint_order(const std::vector<std::unique_ptr<Node>>& list)
{
    std::vector<Node*> order;
    order.reserve(list.size());
    for (const auto& item : list) order.push_back(item.get());
    if (std::any_of(order.begin(), order.end(), [](Node* n) { return n->z_index() != 0; })) {
        std::stable_sort(order.begin(), order.end(),
                         [](Node* a, Node* b) { return a->z_index() < b->z_index(); });
    }
    return order;
}
} // namespace

void Node::set_context(UIContext* context)
{
    context_ = context;
    for_each_child([context](Node& child) { child.set_context(context); });
}

// ── 可见性 ─────────────────────────────────────────────────────────
void Node::set_display(Display value)
{
    const Display next = value == Display::Hidden ? Display::Flow : value;
    const bool next_visible = value != Display::Hidden;
    if (next == display_ && next_visible == visible_) return;
    display_ = next;
    visible_ = next_visible;
    mark_layout_dirty();
}

// 绘制/命中顺序：paint_order 只按 z（同层子项用） layer_paint_order 再叠上 layer 优先级
std::vector<Node*> Node::paint_order() const
{
    return sorted_paint_order(children());
}

std::vector<Node*> Node::layer_paint_order() const
{
    std::vector<Node*> order;
    order.reserve(children_.size());
    for (const auto& child : children_) order.push_back(child.get());
    if (order.size() <= 1) return order;
    const Layer first_layer = order.front()->layer();
    const int first_z = order.front()->z_index();
    bool need_sort = false;
    for (Node* node : order) {
        if (node->layer() != first_layer || node->z_index() != first_z) {
            need_sort = true;
            break;
        }
    }
    if (!need_sort) return order;
    std::stable_sort(order.begin(), order.end(), [](Node* a, Node* b) {
        if (a->layer() != b->layer()) return a->layer() < b->layer();
        return a->z_index() < b->z_index();
    });
    return order;
}

// ── 语义投影：状态从 Interaction 现读 ────────────────────────────────
Semantics Node::semantics() const
{
    Semantics s;
    s.role = semantics_role();
    s.label = semantics_label();
    s.help = semantics_help();
    s.enabled = input.enabled;
    s.focused = input.focused;
    s.selected = input.selected;
    s.checkable = role_is_checkable(s.role);
    s.editable = role_is_editable(s.role);
    s.expanded = semantics_expanded();
    return s;
}

void Node::set_enabled(bool enabled)
{
    if (input.enabled == enabled) return;
    input.enabled = enabled;
    mark_layout_dirty();
}

// ── 布局意图：LayoutSpec 是唯一的快照形态 写入只经 set_layout_spec ─
// （实现已抽到 LayoutBox 这里只剩 set_absolute 的几何同步）
void Node::set_absolute(bool value)
{
    // 从当前位置开始（兼容旧行为）：仅当从“非 Positioned”切到 Positioned 时同步坐标
    const bool take_current = value && display() != Display::Positioned;
    if (take_current) layout_box_.set_absolute_pos(bounds_.pos);
    set_display(value ? Display::Positioned : Display::Flow);
}

bool Node::focus_visible() const
{
    if (!input.focused) return false;
    const UIContext* ctx = context();
    if (ctx == nullptr) return true;
    switch (ctx->theme().focus_policy) {
        case FocusPolicy::Always: return true;
        case FocusPolicy::Never: return false;
        case FocusPolicy::Keyboard: break;
    }
    return ctx->input_mode == InputMode::Keyboard;
}

// 实现在 paint/painters.hpp；这里是给「环心不是控件 bounds」的控件
// （Slider 手柄、表头、菜单项）保留的便捷入口
void Node::append_focus_ring(graphics::DrawList& list, glm::vec4 rect, float radius) const
{
    paint::focus_ring(list, Rect{{rect.x, rect.y}, {rect.z, rect.w}}, radius, ui_theme(),
                      focus_visible());
}

// 绘制阶段上下文：控件内部用（不需要把 theme/atlas/focus 拆成参数传）
PaintContext Node::paint_context(graphics::DrawList& list) const
{
    return PaintContext{list, ui_theme(), font_atlas(), focus_visible(), ui_theme().pixel_snap};
}

// 子项尺寸协商的唯一实现搬到 layout/measure_child.cpp；这里只保留转发（调用点不变）
glm::vec2 Node::measure_child(Node& child, glm::vec2 constraints)
{
    return layout::measure_child(child, constraints);
}

// ── 调试 ────────────────────────────────────────────────────────────
void Node::debug_recursive()
{
    debug();
    for_each_child([](Node& child) { child.debug_recursive(); });
}

void Node::append_debug_tree(graphics::DrawList& list) const
{
    if (is_debug()) debug_rect(list);
    for_each_child([&list](const Node& child) { child.append_debug_tree(list); });
}

void Node::debug_rect(graphics::DrawList& list) const
{
    paint::debug_box(list, bounds_, debug_);
}

// ── 样式过渡：数据与推进逻辑已抽到 StyleState 这里只转发 ─
BoxStyle Node::visual_style(StyleRole role, ControlState state) const
{
    return style_state_.visual_style(ui_theme(),
                                     context() != nullptr ? context()->theme_revision() : 0,
                                     role, state, transition_duration());
}

bool Node::transition_active() const
{
    return style_state_.transition_active();
}

float Node::transition_duration() const
{
    const float ms = ui_theme().transition_ms;
    return ms > 0.0f ? ms / 1000.0f : 0.0f;
}
} // namespace xel::ui
