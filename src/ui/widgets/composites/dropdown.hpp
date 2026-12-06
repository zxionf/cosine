#pragma once

#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/paint/painters.hpp"
#include "ui/node.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/primitives/scrim.hpp"
#include "ui/widgets/composites/popup_placement.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"
#include "graphics/shapes/triangle.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace xel::ui
{
class Dropdown;

namespace detail
{
// 下拉列表浮层：绘制选项、处理悬停与点击
class DropdownList : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::List; }
    DropdownList(Dropdown& owner, float width, float height) : owner_{&owner}
    {
        set_min_size({width, height});
        set_max_size({width, height});
        set_preferred_size({width, height});
    }

    glm::vec2 measure(glm::vec2) override { return clamp_size(preferred_size()); }
    void arrange(Rect slot) override;
    void set_extent(glm::vec2 size)
    {
        set_min_size(size);
        set_max_size(size);
        set_preferred_size(size);
    }
    void paint(PaintContext& ctx) const override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_mouse_move(glm::vec2 pos) override;
    void on_mouse_leave() override { hovered_ = -1; }
    bool on_click(glm::vec2 pos, int) override;
    bool hit_testable() const override { return true; }
    Layer layer() const override { return Layer::Floating; }
    float row_height() const;
    float scroll_offset() const { return scroll_offset_; }
    void ensure_visible(int index);

    int hovered() const { return hovered_; }

private:
    int index_at(glm::vec2 pos) const;
    float max_scroll() const;
    Dropdown* owner_ = nullptr;
    int hovered_ = -1;
    float scroll_offset_ = 0.0f;
};
} // namespace detail

// 下拉选择：点击展开 overlay 列表 支持方向键、Home/End、Enter 选择与 Esc 关闭
class Dropdown : public Node
{
public:
    explicit Dropdown(std::vector<std::string> options = {}, int selected = 0)
        : options_{std::move(options)}
    {
        if (!options_.empty()) {
            selected_ = std::clamp(selected, 0, static_cast<int>(options_.size()) - 1);
        }
    }

    ~Dropdown() override { close(); }


    void set_options(std::vector<std::string> options)
    {
        if (is_open()) close();
        options_ = std::move(options);
        selected_ = options_.empty() ? -1 : std::clamp(selected_, 0, static_cast<int>(options_.size()) - 1);
        if (!options_.empty() && selected_ < 0) selected_ = 0;
        mark_layout_dirty();
    }

    const std::vector<std::string>& options() const { return options_; }
    int selected() const { return selected_; }
    const std::string& selected_text() const
    {
        static const std::string empty;
        return (selected_ >= 0 && selected_ < static_cast<int>(options_.size()))
            ? options_[static_cast<std::size_t>(selected_)]
            : empty;
    }

    void set_selected(int index, bool notify = true)
    {
        if (options_.empty()) return;
        const int clamped = std::clamp(index, 0, static_cast<int>(options_.size()) - 1);
        if (clamped == selected_) return;
        selected_ = clamped;
        if (notify && on_change_) on_change_(selected_);
    }

    void set_on_change(std::function<void(int)> handler) { on_change_ = std::move(handler); }

    bool is_open() const { return popup_ != nullptr; }
    int highlight() const { return highlight_; }

    void open()
    {
        if (is_open() || options_.empty()) return;

        auto* root = find_root();
        if (!root) return;

        const auto& t = ui_theme();
        const float row = row_height();
        const float width = std::max(bounds_.size.x, min_width());
        // 上下各留一份 padding：否则行从顶部开始画 底部会多出空白、顶部贴边
        const float height = static_cast<float>(options_.size()) * row + t.padding * 2.0f;

        auto scrim = std::make_unique<ui::Scrim>(0.0f);
        scrim->set_layer(ui::Node::Layer::Floating);
        scrim->set_on_dismiss([this]() { close(); });
        scrim->set_pos(0.0f, 0.0f);
        scrim_ = scrim.get();

        auto popup = std::make_unique<detail::DropdownList>(*this, width, height);
        popup->set_pos(bounds_.pos.x, bounds_.pos.y + bounds_.size.y + 2.0f);
        popup_ = popup.get();

        root->add(std::move(scrim));
        root->add(std::move(popup));
        highlight_ = selected_;
        update_popup_geometry();
    }

    void close()
    {
        if (!popup_ && !scrim_) return;
        if (auto* root = find_root()) {
            root->remove(popup_);
            root->remove(scrim_);
        }
        popup_ = nullptr;
        scrim_ = nullptr;
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        (void)constraints;
        const auto& t = ui_theme();
        return {min_width(), t.control_height};
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        if (is_open()) update_popup_geometry();
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();
        const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        // 展开/hover 只影响底色 边框的强调只给「展开或聚焦」
        const bool active = is_hovered() || is_open();
        const bool emphasized = is_open() || is_focused();
        const BoxStyle style = visual_style(
            StyleRole::Control, Interaction{input.enabled, active, input.pressed}.state());
        const float radius = corner_radius(style.radius);

        paint::box(list, Rect{{bounds.x, bounds.y}, {bounds.z, bounds.w}}, style, radius);
        // 只有展开或聚焦才用 Input:Checked 的强调边框 普通/悬停各用各的边框色
        Interaction frame_input = input;
        frame_input.hovered = is_hovered() && !emphasized;
        const BoxStyle frame = visual_style(StyleRole::Input, frame_input.state(emphasized));
        if (t.border > 0.0f) {
            graphics::append_rounded_ring(list, bounds, radius, t.border, frame.border);
        }
        paint::focus_ring(list, Rect{{bounds.x, bounds.y}, {bounds.z, bounds.w}}, radius, t,
                          focus_visible());
        if (auto* atlas = font_atlas()) {
            const glm::vec2 text_size = atlas->measure(selected_text(), style.text_size);
            atlas->append_text(list,
                               bounds_.pos.x + t.padding,
                               bounds_.pos.y + (bounds_.size.y - text_size.y) * 0.5f,
                               style.text_size, selected_text(), style.text);
        }

        // 箭头只需单个平面三角形
        const float arrow_w = 10.0f;
        const float ax = bounds_.pos.x + bounds_.size.x - t.padding - arrow_w;
        const float ay = bounds_.pos.y + bounds_.size.y * 0.5f;
        graphics::Triangle arrow{ax, ay - 2.0f, ax + 10.0f, ay - 2.0f, ax + 5.0f, ay + 3.0f, style.text};
        arrow.append_to(list);
    }

    bool focusable() const override { return true; }
    bool hit_testable() const override { return true; }

    void on_mouse_leave() override { input.pressed = false; }
    bool on_mouse_down(glm::vec2, int button) override
    {
        if (!is_enabled() || button != 0) return false;
        input.pressed = true;
        if (is_open()) close();
        else open();
        return true;
    }
    bool on_mouse_up(glm::vec2, int) override
    {
        input.pressed = false;
        return true;
    }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (!is_enabled()) return false;
        if (!is_open()) {
            if (key == event::KeyCode::Space || key == event::KeyCode::Enter
                || key == event::KeyCode::KeypadEnter || key == event::KeyCode::Down) {
                open();
                return true;
            }
            return false;
        }

        switch (key) {
            case event::KeyCode::Up:
                set_highlight(std::max(0, highlight_ - 1));
                return true;
            case event::KeyCode::Down:
                set_highlight(std::min(static_cast<int>(options_.size()) - 1, highlight_ + 1));
                return true;
            case event::KeyCode::Home:
                set_highlight(0);
                return true;
            case event::KeyCode::End:
                set_highlight(static_cast<int>(options_.size()) - 1);
                return true;
            case event::KeyCode::Enter:
            case event::KeyCode::KeypadEnter:
            case event::KeyCode::Space:
                commit(highlight_);
                return true;
            case event::KeyCode::Tab:
                close();
                return false;
            case event::KeyCode::Escape:
                close();
                return true;
            default:
                return false;
        }
    }

    void on_focus_lost() override
    {
        // 必须先走基类：否则 focused_ 保持 true 边框会一直用强调色
        Node::on_focus_lost();
        close();
    }

    // 供列表浮层回调
    void commit(int index)
    {
        set_selected(index);
        close();
    }

    float row_height() const { return row_height_static(*this); }

    float list_width() const { return std::max(bounds_.size.x, min_width()); }

private:
    static float row_height_static(const Dropdown& d)
    {
        return d.ui_theme().control_height;
    }

    float min_width() const
    {
        const auto& t = ui_theme();
        float text_w = 0.0f;
        if (auto* atlas = font_atlas()) {
            for (const auto& option : options_) {
                text_w = std::max(text_w, atlas->measure(option, t.text_size).x);
            }
        } else {
            for (const auto& option : options_) {
                text_w = std::max(text_w, graphics::FontAtlas::estimate_text_width(option, t.text_size));
            }
        }
        // 列表至少 160px 避免选项较短时弹层过窄、与下层文本重叠
        return std::max(160.0f, text_w + t.padding * 4.0f + 24.0f);
    }

    UIRoot* find_root() const
    {
        for (Node* widget = const_cast<Dropdown*>(this); widget != nullptr; widget = widget->parent()) {
            if (auto* root = dynamic_cast<UIRoot*>(widget)) return root;
        }
        return nullptr;
    }

    void set_highlight(int index)
    {
        highlight_ = index;
        if (popup_ != nullptr) popup_->ensure_visible(index);
    }

    void update_popup_geometry()
    {
        if (popup_ == nullptr) return;
        auto* root = find_root();
        if (root == nullptr) return;

        const auto& t = ui_theme();
        const float width = std::max(bounds_.size.x, min_width());
        const float height = static_cast<float>(options_.size()) * row_height()
            + t.padding * 2.0f;
        const Rect rect = detail::place_popup(bounds_, {width, height},
                                              root->bounds().size, 2.0f, t.padding);
        popup_->set_extent(rect.size);
        popup_->arrange(rect);
        popup_->ensure_visible(highlight_);
    }

    std::vector<std::string> options_;
    int selected_ = -1;
    int highlight_ = 0;
    detail::DropdownList* popup_ = nullptr;
    ui::Scrim* scrim_ = nullptr;
    std::function<void(int)> on_change_;
};

namespace detail
{
inline float DropdownList::row_height() const
{
    return owner_ ? owner_->row_height() : ui_theme().control_height;
}

inline float DropdownList::max_scroll() const
{
    if (!owner_) return 0.0f;
    const float content = static_cast<float>(owner_->options().size()) * row_height()
        + ui_theme().padding * 2.0f;
    return std::max(0.0f, content - bounds_.size.y);
}

inline void DropdownList::arrange(Rect slot)
{
    set_geometry(slot);
    scroll_offset_ = std::clamp(scroll_offset_, 0.0f, max_scroll());
}

inline void DropdownList::ensure_visible(int index)
{
    if (!owner_ || index < 0) return;
    const auto& t = ui_theme();
    const float row = row_height();
    const float view = std::max(1.0f, bounds_.size.y - t.padding * 2.0f);
    const float top = static_cast<float>(index) * row;
    if (top < scroll_offset_) scroll_offset_ = top;
    else if (top + row > scroll_offset_ + view) scroll_offset_ = top + row - view;
    scroll_offset_ = std::clamp(scroll_offset_, 0.0f, max_scroll());
}

inline bool DropdownList::on_scroll(glm::vec2, glm::vec2 delta)
{
    if (max_scroll() <= 0.0f) return false;
    const float before = scroll_offset_;
    scroll_offset_ = std::clamp(scroll_offset_ - delta.y * row_height(), 0.0f, max_scroll());
    return std::abs(scroll_offset_ - before) > 0.001f;
}

inline int DropdownList::index_at(glm::vec2 pos) const
{
    if (!owner_) return -1;
    const float row = row_height();
    const float top = bounds_.pos.y + ui_theme().padding - scroll_offset_;
    if (pos.y < top) return -1;
    const int index = static_cast<int>((pos.y - top) / row);
    if (index < 0 || index >= static_cast<int>(owner_->options().size())) return -1;
    return index;
}

inline void DropdownList::paint(PaintContext& ctx) const
{
    if (!owner_) return;
    graphics::DrawList& list = ctx.list;
    const auto& t = ui_theme();
    const float row = row_height();
    const float width = bounds_.size.x;
    const BoxStyle surface = t.style(StyleRole::Surface, ControlState::Normal);
    const float radius = corner_radius(t.radius_medium);
    const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, width, bounds_.size.y};

    graphics::append_rounded_rect(list, bounds, radius, surface.fill);
    if (surface.border_width > 0.0f) {
        graphics::append_rounded_ring(list, bounds, radius, surface.border_width, surface.border);
    }

    list.push_clip(bounds);
    const auto& options = owner_->options();
    const float top = bounds_.pos.y + t.padding - scroll_offset_;
    for (std::size_t i = 0; i < options.size(); ++i) {
        const float y = top + static_cast<float>(i) * row;
        if (y + row < bounds_.pos.y || y > bounds_.pos.y + bounds_.size.y) continue;
        const bool highlighted = static_cast<int>(i) == hovered_
            || (hovered_ < 0 && static_cast<int>(i) == owner_->highlight());
        const bool current = static_cast<int>(i) == owner_->selected();

        if (highlighted || current) {
            const BoxStyle item = t.style(StyleRole::MenuItem,
                                          highlighted ? ControlState::Hovered : ControlState::Pressed);
            graphics::append_rounded_rect(list, {bounds_.pos.x + 2.0f, y, width - 4.0f, row},
                                          corner_radius(item.radius), item.fill);
        }

        if (auto* atlas = owner_->font_atlas()) {
            const glm::vec2 text_size = atlas->measure(options[i], t.text_size);
            atlas->append_text(list, bounds_.pos.x + t.padding,
                               y + (row - text_size.y) * 0.5f,
                               t.text_size, options[i], t.text);
        }
    }
    list.pop_clip();
}

inline bool DropdownList::on_mouse_move(glm::vec2 pos)
{
    const int index = index_at(pos);
    if (index != hovered_) {
        hovered_ = index;
        mark_layout_dirty();
    }
    return index >= 0;
}

inline bool DropdownList::on_click(glm::vec2 pos, int)
{
    if (!owner_) return false;
    const int index = index_at(pos);
    if (index < 0) return false;
    owner_->commit(index);
    return true;
}
} // namespace detail
} // namespace xel::ui
