#pragma once

#include "graphics/shapes.hpp"

#include "graphics/text/font_atlas.hpp"
#include "graphics/text/sdf_atlas.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/style.hpp"
#include "ui/style/theme.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace xel::editor
{
// 工具条按钮：可选 MTSDF 图标 + 文字
// 图标缺失（图集未加载 / 名字不存在）时只画文字 不退化画占位方块
class ToolButton final : public ui::Node
{
public:
    ToolButton(const graphics::SdfAtlas* atlas, graphics::TextureHandle slot, std::string icon,
               std::string label,
               std::function<void()> onClick)
        : atlas_(atlas), slot_(slot), icon_(std::move(icon)), label_(std::move(label)),
          on_click_(std::move(onClick))
    {
        index_ = atlas_ != nullptr ? atlas_->icon_index(icon_) : -1;
    }

    ui::NodeRole semantics_role() const override { return ui::NodeRole::Button; }
    std::string_view semantics_label() const override { return label_; }

    void set_label(std::string label)
    {
        if (label_ == label) return;
        label_ = std::move(label);
        mark_layout_dirty();
    }
    const std::string& label() const { return label_; }

    glm::vec2 measure(glm::vec2) override
    {
        const auto& t = ui_theme();
        float text = graphics::FontAtlas::estimate_text_width(label_, t.text_size);
        if (auto* atlas = font_atlas(); atlas != nullptr) text = atlas->measure(label_, t.text_size).x;
        const float icon = has_icon() ? kIconSize + t.spacing : 0.0f;
        return {icon + text + t.padding * 2.0f, t.control_height};
    }

    void paint(ui::PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ctx.theme;
        const auto state = input.state();

        if (state != ui::ControlState::Normal) {
            const ui::BoxStyle style = visual_style(ui::StyleRole::Control, state);
            graphics::draw_rounded_rect(
                list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y},
                corner_radius(t.radius_small), style.fill);
        }

        const float h = bounds_.size.y;
        float x = bounds_.pos.x + t.padding;
        if (has_icon()) {
            glm::vec4 uv{0.0f};
            if (atlas_ != nullptr && atlas_->icon_uv(index_, uv)) {
                graphics::IconPrimitive icon;
                icon.texture = slot_;
                icon.rect = {x, bounds_.pos.y + (h - kIconSize) * 0.5f, kIconSize, kIconSize};
                icon.uv = uv;
                icon.color = t.text;
                icon.px_range = atlas_->px_range();
                graphics::draw_icon(list, icon);
            }
            x += kIconSize + t.spacing;
        }

        if (auto* atlas = ctx.atlas; atlas != nullptr && !label_.empty()) {
            const float ty = atlas->centered_text_y(t.text_size, bounds_.pos.y, h);
            atlas->append_text(list, x, ty, t.text_size, label_, t.text);
        }
    }

    bool focusable() const override { return false; }

    bool on_mouse_down(glm::vec2, int) override
    {
        if (!is_enabled()) return false;
        input.pressed = true;
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        input.pressed = false;
        return true;
    }

    bool on_click(glm::vec2, int) override
    {
        if (!is_enabled()) return false;
        if (on_click_) on_click_();
        return true;
    }

private:
    bool has_icon() const
    {
        return atlas_ != nullptr && atlas_->valid() && graphics::is_valid_texture_handle(slot_) &&
               index_ >= 0;
    }

    static constexpr float kIconSize = 16.0f;

    const graphics::SdfAtlas* atlas_ = nullptr;
    graphics::TextureHandle slot_ = graphics::kNoTexture;
    std::string icon_;
    std::string label_;
    int index_ = -1;
    std::function<void()> on_click_;
};
} // namespace xel::editor
