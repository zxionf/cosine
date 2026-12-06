#pragma once

#include "ui/node.hpp"
#include "ui/style/style.hpp"

#include "graphics/shapes/box.hpp"

#include <algorithm>
#include <optional>

namespace xel::ui
{
// 状态点：只画一个圆点 颜色在 paint 时按当前主题解析
class ToneDot : public Node
{
public:
    explicit ToneDot(float size = 8.0f)
        : size_(std::max(4.0f, size))
    {
        set_visible(false);
        set_preferred_size({size_, size_});
    }

    void set_tone(std::optional<Tone> tone)
    {
        tone_ = tone;
        set_visible(tone.has_value());
    }
    std::optional<Tone> tone() const { return tone_; }

    glm::vec2 measure(glm::vec2) override { return {size_, size_}; }
    bool hit_testable() const override { return false; }

    void paint(PaintContext& ctx) const override
    {
        if (!tone_) return;
        const BoxStyle style = ctx.theme.tone_style(*tone_, ToneEmphasis::Solid,
                                                    ControlState::Normal);
        const float radius = size_ * 0.5f;
        graphics::append_rounded_rect(ctx.list,
                                      {bounds_.pos.x, bounds_.pos.y, size_, size_},
                                      radius, style.fill);
    }

private:
    float size_ = 8.0f;
    std::optional<Tone> tone_;
};
} // namespace xel::ui
