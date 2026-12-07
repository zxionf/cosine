#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/node.hpp"
#include "ui/style/theme.hpp"
#include "ui/widgets/composites/menu_item.hpp"

#include <algorithm>
#include <functional>
#include <string_view>
#include <vector>

namespace xel::ui
{
namespace detail
{
class MenuStack;

// 全屏遮罩：点击空白关闭菜单；
// 鼠标移动到菜单栏区域时切换当前菜单
class MenuScrim : public Node
{
public:
    explicit MenuScrim(std::function<void()> dismiss, std::function<void(glm::vec2)> hover_bar)
        : dismiss_{std::move(dismiss)}, hover_bar_{std::move(hover_bar)}
    {}

    // 右键点在遮罩上：右键菜单用它自己关掉自己（点别处 = 关闭）
    void set_on_right_click(std::function<void(glm::vec2)> handler)
    {
        right_click_ = std::move(handler);
    }

    glm::vec2 measure(glm::vec2 size) override { return size; }
    void arrange(Rect slot) override { set_geometry(slot); }
    void paint(PaintContext& ctx) const override;
    bool hit_testable() const override { return true; }
    Layer layer() const override { return Layer::Floating; }
    bool on_mouse_down(glm::vec2, int) override;
    bool on_click(glm::vec2, int) override { return true; }
    bool on_right_click(glm::vec2 pos) override;
    bool on_scroll(glm::vec2, glm::vec2) override;
    bool on_mouse_move(glm::vec2 pos) override;

private:
    std::function<void()> dismiss_;
    std::function<void(glm::vec2)> hover_bar_;
    std::function<void(glm::vec2)> right_click_;
};

// 菜单浮层：绘制菜单项、处理悬停与点击；可持有任意层子菜单的内容
//
// 宿主是 MenuStack（而不是某个具体控件） 菜单栏与右键菜单共用同一份绘制
class MenuPopup : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Menu; }
    MenuPopup(MenuStack& owner, float width, float height);

    glm::vec2 measure(glm::vec2) override { return clamp_size(preferred_size()); }
    // 宿主布局时每帧都会重新定位弹层：只写几何、不标脏
    void arrange(Rect slot) override
    {
        set_geometry(slot);
        // 可见范围变化后重夹（滚动实现统一在 ScrollState）
        scroll_.set_steps(row_height(), row_height());
        scroll_.set_range(bounds_.size.y, content_height());
    }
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
    float scroll_offset() const { return scroll_.offset(); }
    float max_scroll() const { return scroll_.max_offset(); }
    void ensure_visible(int index);

    // 内容源：顶层菜单或某层子菜单的拷贝（菜单项数量少 拷贝换来地址稳定）
    const std::vector<MenuItem>& items() const { return items_; }
    void set_items(std::vector<MenuItem> items);

    int hovered() const { return hovered_; }
    void set_hovered(int index)
    {
        hovered_ = index;
        if (index >= 0) keyboard_highlight_ = -1;
    }
    int keyboard_highlight() const { return keyboard_highlight_; }
    void set_keyboard_highlight(int index)
    {
        keyboard_highlight_ = index;
        if (index >= 0) hovered_ = -1;
    }
    // 绘制用：鼠标优先 其次键盘
    int highlighted() const { return hovered_ >= 0 ? hovered_ : keyboard_highlight_; }

    float row_height() const;
    float separator_height() const;
    // 某一项的顶部 y（global） 供子菜单定位
    float item_top(int index) const;
    float content_width() const;
    float content_height() const;
private:
    int index_at(glm::vec2 pos) const;
    // 文本宽度：有图集就真实测量 否则估算（与绘制同一口径）
    glm::vec2 measure_text(std::string_view text) const;
    MenuStack* owner_ = nullptr;
    std::vector<MenuItem> items_;
    int hovered_ = -1;
    int keyboard_highlight_ = -1;
    // 单轴滚动（clamp / 步长 / 像素对齐）与列表、下拉共用 ScrollState
    ScrollState scroll_{};
};
} // namespace detail
} // namespace xel::ui
