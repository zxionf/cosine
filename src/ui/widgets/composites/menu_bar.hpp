#pragma once

#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/composites/menu_popup.hpp"
#include "ui/widgets/composites/popup_placement.hpp"
#include "ui/system/root.hpp"
#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/node.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/line.hpp"
#include "graphics/shapes/rectangle.hpp"
#include "graphics/shapes/triangle.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace xel::ui
{
// 菜单项与浮层在 menu_item.hpp / menu_popup.hpp；本文件只留 MenuBar 的状态机与交互。


// 菜单栏：点击标题展开 overlay 菜单；打开后可用方向键在菜单间移动。
class MenuBar : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Menu; }
    MenuBar() = default;
    ~MenuBar() override { remove_overlays(); }

    int add_menu(std::string title, std::vector<MenuItem> items)
    {
        titles_.push_back(std::move(title));
        menus_.push_back(std::move(items));
        mark_layout_dirty();
        return static_cast<int>(titles_.size()) - 1;
    }

    int menu_count() const { return static_cast<int>(titles_.size()); }
    const std::string& title(int index) const
    {
        static const std::string empty;
        return (index >= 0 && index < menu_count()) ? titles_[static_cast<std::size_t>(index)] : empty;
    }
    const std::vector<MenuItem>& items(int index) const
    {
        static const std::vector<MenuItem> empty;
        return (index >= 0 && index < menu_count()) ? menus_[static_cast<std::size_t>(index)] : empty;
    }
    const std::vector<std::string>& titles() const { return titles_; }
    std::vector<std::vector<MenuItem>>& menus() { return menus_; }

    bool is_open() const { return open_ >= 0; }
    int open_menu() const { return open_; }
    // 当前打开的子菜单层数（0 = 只有顶层菜单）。
    int submenu_depth() const
    {
        return popups_.empty() ? 0 : static_cast<int>(popups_.size()) - 1;
    }

    void open(int index)
    {
        if (index < 0 || index >= menu_count()) return;
        if (!ensure_overlay()) return;
        open_ = index;
        active_depth_ = 0;
        // 切换菜单时复用同一个 popup widget，只换内容（overlay 生命周期保持不变）。
        close_deeper(1);
        popups_[0]->set_items(menus_[static_cast<std::size_t>(index)]);
        popups_[0]->set_keyboard_highlight(first_actionable_of(popups_[0]->items()));
        update_popup_geometry();
        mark_layout_dirty();
    }

    void close()
    {
        remove_overlays();
        open_ = -1;
        active_depth_ = 0;
        mark_layout_dirty();
    }

    void toggle(int index)
    {
        if (is_open() && open_ == index) close();
        else open(index);
    }

    // 由遮罩转发：鼠标在菜单栏区域内移动时切换菜单（经典菜单栏行为）。
    void hover_titles(glm::vec2 pos)
    {
        if (!is_open()) return;
        const int index = title_index_at(pos);
        if (index >= 0 && index != open_) open(index);
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        (void)constraints;
        const auto& t = ui_theme();
        float width = 0.0f;
        for (const auto& title : titles_) width += title_width(title) + t.spacing;
        if (!titles_.empty()) width -= t.spacing;
        return {width, t.control_height};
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
        float x = bounds_.pos.x;
        for (std::size_t i = 0; i < titles_.size(); ++i) {
            const float width = title_width(titles_[i]);
            const bool active = static_cast<int>(i) == open_;
            const bool hovered = static_cast<int>(i) == hovered_ && !active;

            if (active || hovered) {
                const BoxStyle style = t.style(StyleRole::MenuItem,
                                               active ? ControlState::Pressed : ControlState::Hovered);
                graphics::append_rounded_rect(list, {x, bounds_.pos.y, width, bounds_.size.y},
                                              corner_radius(style.radius), style.fill);
            }

            if (auto* atlas = font_atlas()) {
                const glm::vec2 size = atlas->measure(titles_[i], t.text_size);
                atlas->append_text(list, x + (width - size.x) * 0.5f,
                                   bounds_.pos.y + (bounds_.size.y - size.y) * 0.5f,
                                   t.text_size, titles_[i], t.text);
            }
            x += width + t.spacing;
        }

        append_focus_ring(list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y}, t.radius_small);
    }

    bool focusable() const override { return true; }
    bool hit_testable() const override { return true; }

    void on_mouse_enter() override { hovered_ = -1; }
    void on_mouse_leave() override { hovered_ = -1; }
    void on_hover(glm::vec2 pos) override
    {
        hovered_ = title_index_at(pos);
        if (is_open() && hovered_ >= 0 && hovered_ != open_) open(hovered_);
    }

    bool on_click(glm::vec2 pos, int) override
    {
        const int index = title_index_at(pos);
        if (index < 0) return false;
        current_ = index;
        toggle(index);
        return true;
    }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (menu_count() == 0) return false;

        if (!is_open()) {
            switch (key) {
                case event::KeyCode::Down:
                case event::KeyCode::Enter:
                case event::KeyCode::Space:
                    current_ = std::clamp(current_, 0, menu_count() - 1);
                    open(current_);
                    return true;
                case event::KeyCode::Left:
                    current_ = (current_ - 1 + menu_count()) % menu_count();
                    return true;
                case event::KeyCode::Right:
                    current_ = (current_ + 1) % menu_count();
                    return true;
                default:
                    return false;
            }
        }

        switch (key) {
            case event::KeyCode::Escape:
                close();
                return true;
            case event::KeyCode::Left: {
                // 子菜单里 Left 退回父层；顶层时切换到上一个菜单。
                if (active_depth_ > 0) {
                    close_deeper(active_depth_);
                    active_depth_--;
                    return true;
                }
                current_ = (open_ - 1 + menu_count()) % menu_count();
                open(current_);
                return true;
            }
            case event::KeyCode::Right: {
                auto* active = active_popup();
                const int highlight = active ? active->keyboard_highlight() : -1;
                if (active && highlight >= 0 &&
                    highlight < static_cast<int>(active->items().size()) &&
                    active->items()[static_cast<std::size_t>(highlight)].has_submenu()) {
                    open_submenu_from(active, highlight, active_depth_);
                    active_depth_ = std::min(active_depth_ + 1, static_cast<int>(popups_.size()) - 1);
                    if (auto* sub = active_popup()) {
                        sub->set_keyboard_highlight(first_actionable_of(sub->items()));
                        sub->ensure_visible(sub->keyboard_highlight());
                    }
                    return true;
                }
                if (active_depth_ == 0) {
                    current_ = (open_ + 1) % menu_count();
                    open(current_);
                    return true;
                }
                return false;
            }
            case event::KeyCode::Down:
                move_highlight(1);
                return true;
            case event::KeyCode::Up:
                move_highlight(-1);
                return true;
            case event::KeyCode::Home:
                set_highlight_edge(false);
                return true;
            case event::KeyCode::End:
                set_highlight_edge(true);
                return true;
            case event::KeyCode::Enter:
            case event::KeyCode::Space: {
                auto* active = active_popup();
                if (!active) return false;
                activate(active, active->keyboard_highlight());
                return true;
            }
            default:
                return false;
        }
    }

    void on_focus_lost() override
    {
        Node::on_focus_lost();
        hovered_ = -1;
        // 失焦时收起菜单：键盘 Tab 离开菜单栏不应该留下悬空的弹层。
        if (is_open()) close();
    }

private:
    friend class detail::MenuPopup;
    friend const std::vector<MenuItem>& detail::menu_items(const MenuBar& bar, int index);

    UIRoot* find_root() const
    {
        for (Node* widget = const_cast<MenuBar*>(this); widget != nullptr; widget = widget->parent()) {
            if (auto* root = dynamic_cast<UIRoot*>(widget)) return root;
        }
        return nullptr;
    }

    float text_width(const std::string& text) const
    {
        const auto& t = ui_theme();
        if (auto* atlas = font_atlas()) return atlas->measure(text, t.text_size).x;
        return graphics::FontAtlas::estimate_text_width(text, t.text_size);
    }

    float title_width(const std::string& title) const
    {
        return text_width(title) + ui_theme().padding * 2.0f;
    }

    int title_index_at(glm::vec2 pos) const
    {
        if (pos.y < bounds_.pos.y || pos.y > bounds_.pos.y + bounds_.size.y) return -1;
        const auto& t = ui_theme();
        float x = bounds_.pos.x;
        for (std::size_t i = 0; i < titles_.size(); ++i) {
            const float width = title_width(titles_[i]);
            if (pos.x >= x && pos.x <= x + width) return static_cast<int>(i);
            x += width + t.spacing;
        }
        return -1;
    }

    float title_left(int index) const
    {
        const auto& t = ui_theme();
        float x = bounds_.pos.x;
        for (int i = 0; i < index && i < menu_count(); ++i) {
            x += title_width(titles_[static_cast<std::size_t>(i)]) + t.spacing;
        }
        return x;
    }

    float popup_width(int index) const
    {
        const auto& t = ui_theme();
        float width = 160.0f;
        for (const auto& item : menus_[static_cast<std::size_t>(index)]) {
            if (item.separator) continue;
            const float shortcut_w = item.shortcut.empty()
                ? 0.0f : text_width(item.shortcut) + t.padding * 2.0f;
            width = std::max(width, text_width(item.label) + shortcut_w + t.padding * 4.0f);
        }
        return width;
    }

    float popup_height(int index) const
    {
        const auto& t = ui_theme();
        // 上下都要留 padding，否则第一行上方有空隙、最后一行贴底。
        float height = t.padding * 2.0f;
        for (const auto& item : menus_[static_cast<std::size_t>(index)]) {
            height += item.separator ? 9.0f : t.control_height;
        }
        return height;
    }

    bool ensure_overlay()
    {
        auto* root = find_root();
        if (!root) return false;
        if (popup_ && scrim_) return true;

        close_all_popups();

        if (!scrim_) {
            auto scrim = std::make_unique<detail::MenuScrim>(
                [this]() { close(); },
                [this](glm::vec2 pos) { hover_titles(pos); });
            scrim_ = scrim.get();
            root->add(std::move(scrim));
        }

        auto popup = std::make_unique<detail::MenuPopup>(*this, 160.0f, 0.0f);
        auto* raw = popup.get();
        root->add(std::move(popup));

        popups_ = {raw};
        sub_items_ = {-1};
        popup_ = raw;
        return true;
    }

    void update_popup_geometry()
    {
        if (popups_.empty() || open_ < 0) return;
        auto* root = find_root();
        const glm::vec2 viewport = root ? root->bounds().size
                                        : glm::vec2{kUnbounded, kUnbounded};
        const float margin = 4.0f;

        const Rect anchor{{title_left(open_), bounds_.pos.y},
                          {title_width(titles_[static_cast<std::size_t>(open_)]), bounds_.size.y}};
        const glm::vec2 desired = {popups_[0]->content_width(), popups_[0]->content_height()};
        Rect top = detail::place_popup(anchor, desired, viewport, 2.0f, margin);
        popups_[0]->set_extent(top.size);
        popups_[0]->arrange(top);
        popups_[0]->ensure_visible(popups_[0]->keyboard_highlight());

        for (std::size_t depth = 1; depth < popups_.size(); ++depth) {
            auto* parent = popups_[depth - 1];
            auto* sub = popups_[depth];
            const int item = sub_items_[depth];
            if (item < 0 || item >= static_cast<int>(parent->items().size())) break;

            const auto parent_bounds = parent->bounds();
            glm::vec2 size = {sub->content_width(), sub->content_height()};
            const float max_w = std::max(1.0f, viewport.x - margin * 2.0f);
            float sub_x = parent_bounds.pos.x + parent_bounds.size.x - 4.0f;
            if (sub_x + size.x > viewport.x - margin) {
                sub_x = parent_bounds.pos.x - size.x + 4.0f;
            }
            sub_x = std::clamp(sub_x, margin, std::max(margin, viewport.x - margin - size.x));
            float sub_y = parent->item_top(item);
            if (sub_y + size.y > viewport.y - margin) {
                sub_y = std::max(margin, viewport.y - margin - size.y);
            }
            sub_y = std::clamp(sub_y, margin, std::max(margin, viewport.y - margin - 1.0f));
            size.x = std::min(size.x, max_w);
            size.y = std::min(size.y, std::max(1.0f, viewport.y - margin - sub_y));
            sub->set_extent(size);
            sub->arrange({{sub_x, sub_y}, size});
            sub->ensure_visible(sub->keyboard_highlight());
        }
    }

    static int first_actionable_of(const std::vector<MenuItem>& list)
    {
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (!list[i].separator && list[i].enabled) return static_cast<int>(i);
        }
        return -1;
    }

    static int last_actionable_of(const std::vector<MenuItem>& list)
    {
        for (int i = static_cast<int>(list.size()) - 1; i >= 0; --i) {
            const auto& item = list[static_cast<std::size_t>(i)];
            if (!item.separator && item.enabled) return i;
        }
        return -1;
    }

    int popup_depth(detail::MenuPopup* popup) const
    {
        for (std::size_t i = 0; i < popups_.size(); ++i) {
            if (popups_[i] == popup) return static_cast<int>(i);
        }
        return -1;
    }

    detail::MenuPopup* active_popup() const
    {
        if (popups_.empty()) return nullptr;
        const int depth = std::clamp(active_depth_, 0, static_cast<int>(popups_.size()) - 1);
        return popups_[static_cast<std::size_t>(depth)];
    }

    void close_deeper(int depth)
    {
        if (depth <= 0) return;
        auto* root = find_root();
        while (static_cast<int>(popups_.size()) > depth) {
            auto* popup = popups_.back();
            if (root) root->remove(popup);
            popups_.pop_back();
            sub_items_.pop_back();
        }
        if (active_depth_ >= static_cast<int>(popups_.size())) {
            active_depth_ = static_cast<int>(popups_.size()) - 1;
        }
    }

    void close_all_popups()
    {
        auto* root = find_root();
        for (auto* popup : popups_) {
            if (root) root->remove(popup);
        }
        popups_.clear();
        sub_items_.clear();
        popup_ = nullptr;
        active_depth_ = 0;
    }

    // 析构只摘浮层 不碰本控件的布局状态 此时父链可能正在销毁
    void remove_overlays()
    {
        if (auto* root = find_root(); root) {
            for (auto* popup : popups_) root->remove(popup);
            if (scrim_ != nullptr) root->remove(scrim_);
        }
        popups_.clear();
        sub_items_.clear();
        popup_ = nullptr;
        scrim_ = nullptr;
    }

    // 打开（或切换到）某一层菜单项的子菜单。
    void open_submenu_from(detail::MenuPopup* parent, int item_index, int depth)
    {
        if (!parent) return;
        if (depth < 0) depth = popup_depth(parent);
        if (depth < 0) return;

        const auto& list = parent->items();
        if (item_index < 0 || item_index >= static_cast<int>(list.size())) return;
        const auto& item = list[static_cast<std::size_t>(item_index)];
        if (!item.has_submenu()) {
            close_deeper(depth + 1);
            return;
        }

        // 已经是同一项：只更新几何。
        const std::size_t next = static_cast<std::size_t>(depth + 1);
        if (next < popups_.size() && sub_items_[next] == item_index) {
            update_popup_geometry();
            return;
        }

        close_deeper(depth + 1);
        auto* root = find_root();
        if (!root) return;

        auto sub = std::make_unique<detail::MenuPopup>(*this, 160.0f, 0.0f);
        auto* raw = sub.get();
        raw->set_items(item.children);
        root->add(std::move(sub));
        popups_.push_back(raw);
        sub_items_.push_back(item_index);
        update_popup_geometry();
    }

    // 鼠标悬停到某一层时调用：有子菜单就展开，否则收掉更深层。
    void on_popup_hover(detail::MenuPopup* popup, int index)
    {
        const int depth = popup_depth(popup);
        if (depth < 0) return;
        active_depth_ = depth;

        const auto& list = popup->items();
        if (index >= 0 && index < static_cast<int>(list.size()) &&
            list[static_cast<std::size_t>(index)].has_submenu()) {
            open_submenu_from(popup, index, depth);
        } else {
            close_deeper(depth + 1);
        }
    }

    void move_highlight(int delta)
    {
        auto* active = active_popup();
        if (!active) return;
        const auto& list = active->items();
        if (list.empty()) return;

        const int count = static_cast<int>(list.size());
        int index = active->keyboard_highlight();
        for (int step = 0; step < count; ++step) {
            index += delta;
            if (index < 0) index = count - 1;
            if (index >= count) index = 0;
            const auto& item = list[static_cast<std::size_t>(index)];
            if (!item.separator && item.enabled) {
                active->set_keyboard_highlight(index);
                active->ensure_visible(index);
                return;
            }
        }
    }

    void set_highlight_edge(bool last)
    {
        auto* active = active_popup();
        if (!active) return;
        const int index = last ? last_actionable_of(active->items())
                               : first_actionable_of(active->items());
        active->set_keyboard_highlight(index);
        active->ensure_visible(index);
    }

    void activate(detail::MenuPopup* popup, int index)
    {
        if (!popup || index < 0) return;
        const auto& list = popup->items();
        if (index >= static_cast<int>(list.size())) return;
        const auto& item = list[static_cast<std::size_t>(index)];
        if (item.separator || !item.enabled) return;

        if (item.has_submenu()) {
            open_submenu_from(popup, index, popup_depth(popup));
            return;
        }

        // 先关闭再执行回调：回调里可以安全地打开对话框或修改菜单结构。
        auto action = item.action;
        close();
        if (action) action();
    }

    std::vector<std::string> titles_;
    std::vector<std::vector<MenuItem>> menus_;
    int open_ = -1;
    int highlight_ = -1;
    int hovered_ = -1;
    int current_ = 0;
    int active_depth_ = 0;
    detail::MenuPopup* popup_ = nullptr; // == popups_[0]
    detail::MenuScrim* scrim_ = nullptr;
    // 层级栈：popups_[0] 是顶层菜单，之后是逐层打开的子菜单。
    // 所有权在 root 的 overlay 列表，这里只记裸指针。
    std::vector<detail::MenuPopup*> popups_;
    // popups_[d] 的来源项索引（d >= 1）；与 popups_ 对齐。
    std::vector<int> sub_items_;
};






} // namespace xel::ui
