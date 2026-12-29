#pragma once

#include "ui/layout/layout_params.hpp"
#include "ui/style/box_metrics.hpp"

#include <glm/glm.hpp>
#include <optional>

namespace xel::ui
{
// 布局部件：布局意图（LayoutParams）+ 盒模型（BoxMetrics）+ 尺寸边界
//
// 纯数据 + 访问器 不依赖树 也不负责「变了要标脏」——那由宿主（Node）在转发方法里做
// 一个控件把这一整块当作一个可替换的部件持有 而不是把字段散在 Node 里
//
// 布局意图的写入收敛到 set_layout_spec（快照回写 归一化只写一份）；absolute_pos 是
// 几何偏移、不进快照 单独写
class LayoutBox
{
public:
    // ── 对齐 ──
    Align align_self() const { return layout_.align_self; }
    bool has_align() const { return layout_.has_align; }
    void set_align(Align a)
    {
        LayoutSpec spec = layout_spec();
        spec.align = a;
        set_layout_spec(spec);
    }

    // ── 尺寸边界与自然尺寸 ──
    glm::vec2 min_size() const { return layout_.min_size; }
    glm::vec2 max_size() const { return layout_.max_size; }
    void set_min_size(glm::vec2 size)
    {
        LayoutSpec spec = layout_spec();
        spec.min_size = size;
        set_layout_spec(spec);
    }
    void set_max_size(glm::vec2 size)
    {
        LayoutSpec spec = layout_spec();
        spec.max_size = size;
        set_layout_spec(spec);
    }
    glm::vec2 clamp_size(glm::vec2 size) const
    {
        return glm::clamp(size, layout_.min_size, layout_.max_size);
    }
    glm::vec2 preferred_size() const { return layout_.preferred; }
    void set_preferred_size(glm::vec2 size)
    {
        LayoutSpec spec = layout_spec();
        spec.preferred = size;
        set_layout_spec(spec);
    }

    // ── 填充 ──
    bool fill_x() const { return layout_.fill_x; }
    bool fill_y() const { return layout_.fill_y; }
    void set_fill(bool x, bool y)
    {
        LayoutSpec spec = layout_spec();
        spec.fill_x = x;
        spec.fill_y = y;
        set_layout_spec(spec);
    }

    // ── 百分比 ──
    glm::vec2 size_percent() const { return layout_.size_percent; }
    void set_size_percent(glm::vec2 pct)
    {
        LayoutSpec spec = layout_spec();
        spec.size_percent = pct;
        set_layout_spec(spec);
    }

    // ── 宽高比 ──
    float aspect_ratio() const { return layout_.aspect_ratio; }
    void set_aspect_ratio(float ratio)
    {
        LayoutSpec spec = layout_spec();
        spec.aspect_ratio = ratio;
        set_layout_spec(spec);
    }

    // ── flex ──
    float flex_grow() const { return layout_.flex_grow; }
    void set_flex_grow(float grow)
    {
        LayoutSpec spec = layout_spec();
        spec.flex_grow = grow;
        set_layout_spec(spec);
    }

    // ── 绝对定位（几何偏移 不进 LayoutSpec）──
    glm::vec2 absolute_pos() const { return layout_.absolute_pos; }
    void set_absolute_pos(glm::vec2 pos) { layout_.absolute_pos = pos; }

    // ── 快照与回写（布局意图的唯一写入点 + 归一化）──
    LayoutSpec layout_spec() const
    {
        return {layout_.has_align ? std::optional<Align>(layout_.align_self) : std::nullopt,
                layout_.flex_grow, layout_.size_percent, layout_.aspect_ratio,
                layout_.fill_x, layout_.fill_y, layout_.min_size, layout_.max_size,
                layout_.preferred};
    }
    void set_layout_spec(const LayoutSpec& spec)
    {
        layout_.align_self = spec.align.value_or(Align::top_left());
        layout_.has_align = spec.align.has_value();
        layout_.flex_grow = spec.flex_grow < 0.0f ? 0.0f : spec.flex_grow;
        layout_.size_percent = spec.size_percent;
        layout_.aspect_ratio = spec.aspect_ratio > 0.0f ? spec.aspect_ratio : 0.0f;
        layout_.fill_x = spec.fill_x;
        layout_.fill_y = spec.fill_y;
        layout_.min_size = spec.min_size;
        layout_.max_size = spec.max_size;
        layout_.preferred = spec.preferred;
    }

    // ── 内边距 ──
    void set_padding(Edges edges) { box_.padding = edges; box_.padding_override = true; }
    void set_padding(float all) { set_padding(Edges{all, all, all, all}); }
    Edges padding() const { return box_.padding; }
    bool padding_override() const { return box_.padding_override; }
    // 主题套用：只在未显式锁定时生效
    void apply_theme_padding(float all)
    {
        if (box_.padding_override) return;
        box_.padding = {all, all, all, all};
    }
    // 构造期结构性默认内边距：不锁主题
    void set_default_padding(float all) { box_.padding = {all, all, all, all}; }

    // ── 外边距 ──
    void set_margin(Edges edges) { box_.margin = edges; }
    void set_margin(float all) { set_margin(Edges{all, all, all, all}); }
    Edges margin() const { return box_.margin; }

    // ── 四边便捷访问 ──
    float padding_left()   const { return box_.padding.left; }
    float padding_right()  const { return box_.padding.right; }
    float padding_top()    const { return box_.padding.top; }
    float padding_bottom() const { return box_.padding.bottom; }
    float margin_left()    const { return box_.margin.left; }
    float margin_right()   const { return box_.margin.right; }
    float margin_top()     const { return box_.margin.top; }
    float margin_bottom()  const { return box_.margin.bottom; }

private:
    LayoutParams layout_;
    BoxMetrics box_;
};
} // namespace xel::ui
