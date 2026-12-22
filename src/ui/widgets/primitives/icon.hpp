#pragma once

#include "graphics/shapes.hpp"

#include "graphics/text/sdf_atlas.hpp"
#include "ui/node.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>

namespace xel::ui
{
// 图标：MTSDF 图集里的一个 cell 按目标尺寸任意缩放
//
// 和 ui::Image 的区别：Image 走位图纹理槽 按像素拉伸会糊；
// 图标走 kind=3 的 SDF 采样 —— 同一份 96px cell 在 16~64px 都清晰
// 因为覆盖率和缩放由 fragment 里的距离场决定 与图集分辨率无关
//
// 图集无效 / 槽未上传 / 名字找不到时退化为描边方块 不会画黑块也不会崩
class Icon final : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Image; }

    Icon(const graphics::SdfAtlas* atlas, graphics::TextureHandle texture, std::string icon_name,
         float size = 20.0f)
    : atlas_{atlas}, texture_{texture}, name_{std::move(icon_name)}, size_{size}
    {
        set_preferred_size({size_, size_});
        set_size(size_, size_);
        index_ = atlas_ != nullptr ? atlas_->icon_index(name_) : -1;
    }

    void set_icon(std::string icon_name)
    {
        name_ = std::move(icon_name);
        index_ = atlas_ != nullptr ? atlas_->icon_index(name_) : -1;
        mark_layout_dirty();
    }
    const std::string& icon_name() const { return name_; }
    // 图集里是否能找到该图标（false 时画占位方块）
    bool resolved() const { return index_ >= 0; }

    // 目标边长（正方形） 图集 cell 尺寸与它无关：SDF 负责无损缩放
    void set_icon_size(float size)
    {
        size_ = std::max(size, 0.0f);
        set_preferred_size({size_, size_});
        mark_layout_dirty();
    }
    float icon_size() const { return size_; }

    void set_color(glm::vec4 color)
    {
        color_ = color;
        mark_layout_dirty();
    }
    glm::vec4 color() const { return color_; }

    // 描边：形状向外扩 N 像素（走 MTSDF 的 A 通道真 SDF）
    // 上限受图集 px_range 限制：A 通道只有 ±px_range/2 的有效距离
    // 超出这个范围会饱和成“整个 quad 都是描边”（见到方形光晕）
    // 这里在两端都夹一下：既避免调用方写错 也让 set_outline 后必然可渲染
    void set_outline(float px)
    {
        const float limit = atlas_ != nullptr && atlas_->valid()
                                ? atlas_->px_range() * 0.5f - 0.5f
                                : px;
        outline_px_ = std::clamp(px, 0.0f, limit > 0.0f ? limit : 0.0f);
        mark_layout_dirty();
    }
    float outline_px() const { return outline_px_; }
    // 描边颜色（仅 outline_px > 0 时使用）；alpha 为 0 表示用填充色
    void set_outline_color(glm::vec4 color)
    {
        outline_color_ = color;
        mark_layout_dirty();
    }
    glm::vec4 outline_color() const { return outline_color_; }

    glm::vec2 measure(glm::vec2 /*constraints*/) override { return {size_, size_}; }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        // 保持正方形：非等比拉伸会把尖角拉歪 所以取短边居中
        const float side = std::max(0.0f, std::min(bounds_.size.x, bounds_.size.y));
        if (side <= 0.0f) return;
        const float x = bounds_.pos.x + (bounds_.size.x - side) * 0.5f;
        const float y = bounds_.pos.y + (bounds_.size.y - side) * 0.5f;

        glm::vec4 uv{0.0f};
        if (atlas_ == nullptr || !atlas_->valid() ||
            !graphics::is_valid_texture_handle(texture_) || index_ < 0 ||
            !atlas_->icon_uv(index_, uv)) {
            append_placeholder(list, {x, y, side, side});
            return;
        }
        const glm::vec4 rect{x, y, side, side};
        // 两种描边语义（都由 MTSDF 的 A 通道实现）：
        //   双色（给了 outline_color）→ 先画外扩后的描边色 再画本体；
        //   单色（没给）→ 本体直接向外扩 等于加粗
        const bool two_tone = outline_px_ > 0.0f && outline_color_.a > 0.0f;
        graphics::IconPrimitive icon;
        icon.texture = texture_;
        icon.rect = rect;
        icon.uv = uv;
        icon.px_range = atlas_->px_range();
        if (two_tone) {
            icon.outline_px = outline_px_;
            icon.color = outline_color_;
            graphics::draw_icon(list, icon);
        }
        const float body_outline = outline_px_ > 0.0f && !two_tone ? outline_px_ : 0.0f;
        icon.color = color_;
        icon.outline_px = body_outline;
        graphics::draw_icon(list, icon);
    }

    // 图标是装饰性叶子 本身不参与点击/焦点命中（交给宿主按钮）
    bool hit_testable() const override { return false; }

private:
    void append_placeholder(graphics::DrawList& list, glm::vec4 rect) const
    {
        graphics::draw_frame(list, rect, rect.z * 0.22f, 1.0f,
                              {color_.r, color_.g, color_.b, color_.a * 0.6f});
        // 对角交叉线 明确表示「这里本该有个图标」
        const float inset = rect.z * 0.28f;
        graphics::draw_rounded_rect(list, {rect.x + inset, rect.y + rect.w * 0.5f - 0.5f,
                                             rect.z - inset * 2.0f, 1.0f},
                                      0.0f, {color_.r, color_.g, color_.b, color_.a * 0.4f});
    }

    const graphics::SdfAtlas* atlas_ = nullptr;
    graphics::TextureHandle texture_ = graphics::kNoTexture;
    std::string name_;
    float size_ = 20.0f;
    glm::vec4 color_{1.0f, 1.0f, 1.0f, 1.0f};
    float outline_px_ = 0.0f;
    glm::vec4 outline_color_{0.0f};
    int index_ = -1;
};
} // namespace xel::ui
