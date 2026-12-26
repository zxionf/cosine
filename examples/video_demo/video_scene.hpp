#pragma once

#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>

namespace xvideo
{
// 确定性动画测试卡：所有状态只由显式 dt / time / frame 推进
class DemoScene final : public xel::graphics::Drawable
{
public:
    void set_viewport(glm::vec2 size);
    glm::vec2 viewport() const { return viewport_; }

    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }

    void advance(float dt);
    void set_time(float seconds, std::uint32_t frame);

    float time() const { return time_; }
    std::uint32_t frame() const { return frame_; }

    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureHandle texture() const override;

private:
    glm::vec2 viewport_{1280.0f, 720.0f};
    xel::graphics::FontAtlas* atlas_ = nullptr;
    float time_ = 0.0f;
    std::uint32_t frame_ = 0;
};
} // namespace xvideo
