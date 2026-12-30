#pragma once

#include "graphics/shapes.hpp"
#include "noise_params.hpp"

#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"

#include <cmath>
#include <cstdio>
#include <algorithm>

// 噪声画布控件：噪声本身由引擎在 3D 阶段按它的 bounds 画在下面
// 这个控件只吃交互（拖拽平移 / 滚轮缩放 / 双击重置）并叠一圈边框与提示文字
namespace xnoise
{
class NoiseCanvas final : public xel::ui::Node
{
public:
    explicit NoiseCanvas(NoiseParams& params) : params_{params} {}

    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Custom; }
    bool hit_testable() const override { return true; }
    bool focusable() const override { return true; }

    bool dragging() const { return dragging_; }
    glm::vec2 last_cursor() const { return anchor_; }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (button != 0) return false;
        dragging_ = true;
        anchor_ = pos;
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (!dragging_) return false;
        const glm::vec2 size = glm::max(bounds().size, glm::vec2{1.0f, 1.0f});
        const glm::vec2 delta = pos - anchor_;
        // 图像跟着指针走：uv 增量换算回格单位
        params_.offset -= (delta / size) * params_.scale;
        anchor_ = pos;
        return true;
    }

    bool on_mouse_up(glm::vec2 pos, int button) override
    {
        (void)pos;
        if (button != 0 || !dragging_) return false;
        dragging_ = false;
        return true;
    }

    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override
    {
        if (std::fabs(delta.y) < 1.0e-4f) return false;
        zoom_at(pos, std::pow(1.15f, delta.y));
        return true;
    }

    bool on_double_click(glm::vec2, int button) override
    {
        if (button != 0) return false;
        params_.reset_view();
        return true;
    }

    void zoom_at(glm::vec2 pos, float factor)
    {
        const glm::vec2 size = glm::max(bounds().size, glm::vec2{1.0f, 1.0f});
        const glm::vec2 uv = (pos - bounds().pos) / size;
        const float before = params_.scale;
        float after = std::clamp(before * factor, 0.5f, 64.0f);
        if (params_.tileable) after = std::max(1.0f, std::round(after));
        if (after == before) return;
        // 光标下的格点保持不动
        params_.offset += uv * (before - after);
        params_.scale = after;
    }

    void paint(xel::ui::PaintContext& ctx) const override
    {
        const auto& t = ctx.theme;
        const glm::vec4 area{bounds().pos.x, bounds().pos.y, bounds().size.x, bounds().size.y};
        if (area.z < 2.0f || area.w < 2.0f) return;

        // 画布描边：标出可交互区域
        xel::graphics::draw_frame(ctx.list, area, 0.0f, 1.0f, t.panel_border);
        if (ctx.atlas == nullptr || !ctx.atlas->valid()) return;
        const float size = 13.0f;
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "scale %.2f   offset %.2f, %.2f", params_.scale,
                      params_.offset.x, params_.offset.y);
        ctx.atlas->append_text(ctx.list, area.x + 12.0f, area.y + 10.0f, size, buffer, t.text_muted);
        ctx.atlas->append_text(ctx.list, area.x + 12.0f, area.y + area.w - size - 10.0f, size,
                               "drag pan   wheel zoom   double click reset", t.text_muted);
    }

private:
    NoiseParams& params_;
    bool dragging_ = false;
    glm::vec2 anchor_{0.0f, 0.0f};
};
} // namespace xnoise
