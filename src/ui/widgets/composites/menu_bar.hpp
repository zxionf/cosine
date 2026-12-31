#pragma once

#include "graphics/shapes.hpp"

#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/composites/menu_popup.hpp"
#include "ui/widgets/composites/menu_stack.hpp"
#include "ui/system/root.hpp"
#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/node.hpp"
#include "graphics/text/font_atlas.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>
#include <cstddef>

namespace xel::ui
{
// 菜单栏：点击标题展开 overlay 菜单；打开后可用方向键在菜单间移动
//
// 菜单层级（子菜单栈 / 几何 / 键盘高亮）在 MenuStack 里 与右键菜单共用；
// 本类只负责标题条的测距、绘制与「标题 ↔ 菜单」的切换语义
class MenuBar : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Menu; }
    MenuBar() = default;
    ~MenuBar() override
    {
        // 析构只摘浮层 不调宿主回调（此时父链可能正在销毁）
        stack_.remove_overlays();
    }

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
    Rect title_rect(int index) const
    {
        if (index < 0 || index >= menu_count()) return {};
        const auto& t = ui_theme();
        float x = bounds_.pos.x;
        for (int i = 0; i < index; ++i) {
            x += title_width(titles_[static_cast<std::size_t>(i)]) + t.spacing;
        }
        return {{x, bounds_.pos.y},
                {title_width(titles_[static_cast<std::size_t>(index)]), bounds_.size.y}};
    }
    // 当前打开的子菜单层数（0 = 只有顶层菜单）
    int submenu_depth() const { return stack_.submenu_depth(); }

    void open(int index)
    {
        if (index < 0 || index >= menu_count()) return;
        // open_ 必须先落：top_anchor hook 靠它算标题矩形
        open_ = index;
        ensure_hooks();
        stack_.reset(menus_[static_cast<std::size_t>(index)]);
        if (!stack_.open()) {
            open_ = -1;
            return;
        }
        mark_layout_dirty();
    }

    void close()
    {
        stack_.remove_overlays();
        open_ = -1;
        mark_layout_dirty();
    }

    void toggle(int index)
    {
        if (is_open() && open_ == index) close();
        else open(index);
    }

    // 由遮罩转发：鼠标在菜单栏区域内移动时切换菜单（经典菜单栏行为）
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
        for (const auto& item : titles_) width += title_width(item) + t.spacing;
        if (!titles_.empty()) width -= t.spacing;
        return {width, t.control_height};
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        if (is_open()) stack_.update_geometry();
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
                const glm::vec4 fill = active ? with_alpha(t.button_pressed, 0.75f)
                                              : with_alpha(t.button_hover, 0.65f);
                graphics::draw_rounded_rect(list, {x + 1.0f, bounds_.pos.y + 2.0f,
                                                   width - 2.0f, bounds_.size.y - 4.0f},
                                              corner_radius(t.radius_small), fill);
            }
            if (active) {
                graphics::draw_rect(list, {x + 3.0f, bounds_.pos.y + bounds_.size.y - 2.0f,
                                           width - 6.0f, 2.0f}, t.accent);
            }

            if (auto* atlas = font_atlas()) {
                const glm::vec2 size = atlas->measure(titles_[i], t.text_size);
                atlas->append_text(list, x + (width - size.x) * 0.5f,
                                   bounds_.pos.y + (bounds_.size.y - size.y) * 0.5f,
                                   t.text_size, titles_[i], active ? t.text : t.text_muted);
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
                // 子菜单里 Left 退回父层；顶层时切换到上一个菜单
                if (stack_.back_to_parent()) return true;
                current_ = (open_ - 1 + menu_count()) % menu_count();
                open(current_);
                return true;
            }
            case event::KeyCode::Right: {
                auto* active = stack_.active_popup();
                const int highlight = active != nullptr ? active->keyboard_highlight() : -1;
                if (active != nullptr && highlight >= 0 &&
                    highlight < static_cast<int>(active->items().size()) &&
                    active->items()[static_cast<std::size_t>(highlight)].has_submenu()) {
                    stack_.move_into_submenu();
                    return true;
                }
                if (stack_.active_depth() == 0) {
                    current_ = (open_ + 1) % menu_count();
                    open(current_);
                    return true;
                }
                return false;
            }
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
            case event::KeyCode::Enter:
            case event::KeyCode::Space:
                return stack_.activate_highlighted();
            default:
                return false;
        }
    }

    void on_focus_lost() override
    {
        Node::on_focus_lost();
        hovered_ = -1;
        // 失焦时收起菜单：键盘 Tab 离开菜单栏不应该留下悬空的弹层
        if (is_open()) close();
    }

private:
    friend class detail::MenuPopup;

    // 注入一次即可：hook 都是 [this] 转发 菜单栏对象移动不影响
    void ensure_hooks()
    {
        if (hooks_installed_) return;
        hooks_installed_ = true;
        detail::MenuStack::Hooks hooks;
        // 菜单栏的顶层内容随标题切换 内容由 open() 写入 stack_
        hooks.root = [this]() -> UIRoot* { return find_root(); };
        hooks.top_anchor = [this](int) {
            return Rect{{title_left(open_), bounds_.pos.y},
                        {title_width(titles_[static_cast<std::size_t>(open_)]), bounds_.size.y}};
        };
        hooks.dismiss = [this]() { close(); };
        hooks.scrim_hover = [this](glm::vec2 pos) { hover_titles(pos); };
        hooks.close_all = [this]() { close(); };
        stack_.set_hooks(std::move(hooks));
    }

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

    std::vector<std::string> titles_;
    std::vector<std::vector<MenuItem>> menus_;
    int open_ = -1;
    int hovered_ = -1;
    int current_ = 0;
    bool hooks_installed_ = false;
    detail::MenuStack stack_;
};
} // namespace xel::ui
