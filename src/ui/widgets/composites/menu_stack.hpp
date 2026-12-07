#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/node.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/composites/menu_popup.hpp"
#include "ui/widgets/composites/popup_placement.hpp"
#include "graphics/text/font_atlas.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace xel::ui
{
namespace detail
{
// 菜单层级状态机：一层 popup + 逐层展开的子菜单
//
// 从 MenuBar 抽出的原因：菜单栏与右键菜单的差别只有「锚点在哪、按键从哪来」
// 层级栈、子菜单展开、几何定位、键盘高亮是一套独立协议 必须只有一份实现
//
// 宿主通过 Hooks 注入差异点；浮层的所有权仍在 root 的 children（这里是裸指针）
class MenuStack
{
public:
    struct Hooks
    {
        std::function<UIRoot*()> root;
        // 第 0 层的锚点矩形（菜单栏标题 / 光标处）
        std::function<Rect(int index)> top_anchor;
        // 第 0 层定位：true 用光标锚定（右键菜单） false 贴锚点下方（菜单栏）
        bool cursor_anchored = false;
        // 左键点空白 / 滚轮时的关闭动作
        std::function<void()> dismiss;
        // 遮罩上移动鼠标：菜单栏用它做「悬停切换标题」
        std::function<void(glm::vec2)> scrim_hover;
        // 遮罩上右键：右键菜单用它「原地重新请求内容」（不传时退化为关闭）
        std::function<void(glm::vec2)> scrim_right_click;
        // 执行菜单项前先收起整个浮层（回调用 close 还是别的由宿主决定）
        std::function<void()> close_all;
        // 执行了某个菜单项
        std::function<void(const MenuItem&)> activated;
    };

    void set_hooks(Hooks hooks)
    {
        hooks_ = std::move(hooks);
        if (popup_ != nullptr) bind_viewport();
    }

    // 顶层内容：内容变化时复用同一个 popup widget（overlay 生命周期不变）
    void reset(std::vector<MenuItem> items)
    {
        items_ = std::move(items);
        if (popup_ == nullptr) return;
        popup_->set_items(items_);
        popup_->set_keyboard_highlight(first_actionable_of(popup_->items()));
        active_depth_ = 0;
        update_geometry();
    }

    // 打开：确保浮层存在并重置到单层
    bool open()
    {
        if (!ensure_overlay()) return false;
        // 先回到单层再换内容：否则旧子菜单的 widget 会成为孤儿留在 root 上
        close_deeper(1);
        reset(items_);
        return true;
    }

    void close()
    {
        remove_overlays();
        active_depth_ = 0;
    }

    // 析构路径：只摘浮层 不调宿主回调（此时宿主可能正在销毁）
    void remove_overlays()
    {
        if (auto* root = host_root()) {
            for (auto* popup : popups_) root->remove(popup);
            if (scrim_ != nullptr) root->remove(scrim_);
        }
        popups_.clear();
        sub_items_.clear();
        popup_ = nullptr;
        scrim_ = nullptr;
        active_depth_ = 0;
    }

    bool is_open() const { return !popups_.empty(); }
    int depth() const { return static_cast<int>(popups_.size()); }
    // 子菜单层数（0 = 只有顶层）
    int submenu_depth() const { return popups_.empty() ? 0 : depth() - 1; }
    MenuPopup* top() const { return popup_; }
    MenuPopup* active() const { return active_popup(); }
    detail::MenuPopup* active_popup() const
    {
        if (popups_.empty()) return nullptr;
        const int index = std::clamp(active_depth_, 0, static_cast<int>(popups_.size()) - 1);
        return popups_[static_cast<std::size_t>(index)];
    }
    int active_depth() const { return active_depth_; }

    // 宿主每帧/每次锚点变化时调用
    void update_geometry()
    {
        if (popups_.empty()) return;
        const glm::vec2 viewport = host_root() ? host_root()->bounds().size
                                               : glm::vec2{kUnbounded, kUnbounded};
        const float margin = 4.0f;

        MenuPopup* first = popups_[0];
        const Rect anchor = hooks_.top_anchor ? hooks_.top_anchor(0) : first->bounds();
        const glm::vec2 desired = {first->content_width(), first->content_height()};
        Rect top;
        if (hooks_.cursor_anchored) {
            // 光标锚定：右下优先 放不下翻到左上（带 hysteresis 防边界抖动）
            top = detail::place_popup_at(anchor.pos, desired, {{0.0f, 0.0f}, viewport},
                                         {0.0f, 0.0f}, margin, flip_x_, flip_y_);
        } else {
            top = detail::place_popup(anchor, desired, viewport, 2.0f, margin);
        }
        first->set_extent(top.size);
        first->arrange(top);
        first->ensure_visible(first->keyboard_highlight());

        for (std::size_t level = 1; level < popups_.size(); ++level) {
            auto* parent = popups_[level - 1];
            auto* sub = popups_[level];
            const int item = sub_items_[level];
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

    // ── 键盘 ──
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

    // Right：有子菜单就展开 否则沿用宿主的「下一个」行为
    void move_into_submenu()
    {
        auto* active = active_popup();
        if (!active) return;
        open_submenu_from(active, active->keyboard_highlight(), active_depth_);
        active_depth_ = std::min(active_depth_ + 1, depth() - 1);
        if (auto* sub = active_popup()) {
            sub->set_keyboard_highlight(first_actionable_of(sub->items()));
            sub->ensure_visible(sub->keyboard_highlight());
        }
    }

    // Left：子菜单里退回父层；已在顶层返回 false 交给宿主
    bool back_to_parent()
    {
        if (active_depth_ <= 0) return false;
        close_deeper(active_depth_);
        active_depth_--;
        return true;
    }

    // Enter/Space：执行当前高亮项
    bool activate_highlighted()
    {
        auto* active = active_popup();
        if (active == nullptr) return false;
        return activate(active, active->keyboard_highlight());
    }

    bool activate(detail::MenuPopup* popup, int index)
    {
        if (popup == nullptr || index < 0) return false;
        const auto& list = popup->items();
        if (index >= static_cast<int>(list.size())) return false;
        const auto& item = list[static_cast<std::size_t>(index)];
        if (item.separator || !item.enabled) return false;

        if (item.has_submenu()) {
            open_submenu_from(popup, index, popup_depth(popup));
            return true;
        }

        // 先关闭再执行回调：回调里可以安全地打开对话框或改菜单结构
        MenuItem fired = item;
        if (hooks_.close_all) hooks_.close_all();
        else close();
        if (hooks_.activated) hooks_.activated(fired);
        else if (fired.action) fired.action();
        return true;
    }

    // 悬停某层某项：有子菜单就展开 否则收掉更深层
    void on_popup_hover(detail::MenuPopup* popup, int index)
    {
        const int level = popup_depth(popup);
        if (level < 0) return;
        active_depth_ = level;

        const auto& list = popup->items();
        if (index >= 0 && index < static_cast<int>(list.size()) &&
            list[static_cast<std::size_t>(index)].has_submenu()) {
            open_submenu_from(popup, index, level);
        } else {
            close_deeper(level + 1);
        }
    }

    // 打开（或切换到）某一层里某项的子菜单
    void open_submenu_from(detail::MenuPopup* parent, int item_index, int level)
    {
        if (parent == nullptr) return;
        if (level < 0) level = popup_depth(parent);
        if (level < 0) return;

        const auto& list = parent->items();
        if (item_index < 0 || item_index >= static_cast<int>(list.size())) return;
        const auto& item = list[static_cast<std::size_t>(item_index)];
        if (!item.has_submenu()) {
            close_deeper(level + 1);
            return;
        }

        // 已经是同一项：只更新几何
        const std::size_t next = static_cast<std::size_t>(level + 1);
        if (next < popups_.size() && sub_items_[next] == item_index) {
            update_geometry();
            return;
        }

        close_deeper(level + 1);
        auto* root = host_root();
        if (root == nullptr) return;

        auto sub = std::make_unique<MenuPopup>(*this, 160.0f, 0.0f);
        auto* raw = sub.get();
        raw->set_items(item.children);
        root->add(std::move(sub));
        popups_.push_back(raw);
        sub_items_.push_back(item_index);
        update_geometry();
    }

    void close_deeper(int level)
    {
        if (level <= 0) return;
        auto* root = host_root();
        while (depth() > level) {
            auto* popup = popups_.back();
            if (root != nullptr) root->remove(popup);
            popups_.pop_back();
            sub_items_.pop_back();
        }
        if (active_depth_ >= depth()) active_depth_ = depth() - 1;
    }

    int popup_depth(detail::MenuPopup* popup) const
    {
        for (std::size_t i = 0; i < popups_.size(); ++i) {
            if (popups_[i] == popup) return static_cast<int>(i);
        }
        return -1;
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

private:
    friend class detail::MenuPopup;

    bool ensure_overlay()
    {
        auto* root = host_root();
        if (root == nullptr) return false;
        if (scrim_ == nullptr) {
            auto scrim = std::make_unique<detail::MenuScrim>(
                [this]() { if (hooks_.dismiss) hooks_.dismiss(); },
                [this](glm::vec2 pos) { if (hooks_.scrim_hover) hooks_.scrim_hover(pos); });
            scrim->set_on_right_click([this](glm::vec2 pos) {
                if (hooks_.scrim_right_click) hooks_.scrim_right_click(pos);
                else if (hooks_.dismiss) hooks_.dismiss();
            });
            scrim_ = scrim.get();
            root->add(std::move(scrim));
        }
        if (popup_ == nullptr) {
            auto popup = std::make_unique<detail::MenuPopup>(*this, 160.0f, 0.0f);
            popup_ = popup.get();
            root->add(std::move(popup));
            popups_ = {popup_};
            sub_items_ = {-1};
            popup_->set_items(items_);
            popup_->set_keyboard_highlight(first_actionable_of(popup_->items()));
        }
        return true;
    }

    UIRoot* host_root() const { return hooks_.root ? hooks_.root() : nullptr; }

    void bind_viewport()
    {
        if (popup_ != nullptr) update_geometry();
    }

    // 顶层内容（set_items 的拷贝源）
    std::vector<MenuItem> items_;
    detail::MenuPopup* popup_ = nullptr; // == popups_[0]
    detail::MenuScrim* scrim_ = nullptr;
    // 层级栈：popups_[0] 是顶层 之后是逐层打开的子菜单
    // 所有权在 root 的 children 这里只记裸指针
    std::vector<detail::MenuPopup*> popups_;
    // popups_[d] 的来源项索引（d >= 1）；与 popups_ 对齐
    std::vector<int> sub_items_;
    int active_depth_ = 0;
    bool flip_x_ = false;
    bool flip_y_ = false;
    Hooks hooks_;
};
} // namespace detail
} // namespace xel::ui
