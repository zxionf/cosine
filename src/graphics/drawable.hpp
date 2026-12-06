#pragma once

#include "vertex.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace xel::graphics
{
enum class TextureSlot : uint32_t
{
    White = 0,   // 1×1 白 纯色图元用它
    Texture = 1, // 字体图集（历史命名 保留以免改动调用点）
};

// 多纹理槽：
//   0        White（1×1 白）
//   1        字体图集
//   2..15    用户图片 最多 14 张同时在屏
// 槽号是绘制时的离散维度：同一槽 + 同一裁剪 → 同一批
constexpr uint32_t kMaxTextureSlots = 16;
constexpr uint32_t kFirstImageSlot = 2;
constexpr uint32_t kMaxImageSlots = kMaxTextureSlots - kFirstImageSlot;

constexpr uint32_t image_slot(uint32_t index)
{
    return kFirstImageSlot + (index < kMaxImageSlots ? index : kMaxImageSlots - 1);
}

constexpr bool is_image_slot(uint32_t slot)
{
    return slot >= kFirstImageSlot && slot < kMaxTextureSlots;
}

inline constexpr glm::vec2 kWhiteUv{0.5f, 0.5f};

struct DrawBatch
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    uint32_t vertex_offset = 0;
    uint32_t index_offset = 0;
    uint32_t texture_slot = static_cast<uint32_t>(TextureSlot::White);
    glm::vec4 scissor{0.0f, 0.0f, 0.0f, 0.0f};
    float opacity = 1.0f;

    void add_vertex(glm::vec2 pos, glm::vec4 color, glm::vec2 uv = {0.0f, 0.0f},
                    glm::vec2 sdf_half = {0.0f, 0.0f}, glm::vec2 sdf_extra = {0.0f, 0.0f},
                    uint32_t kind = 0)
    {
        if (opacity < 1.0f) {
            color = {color.r * opacity, color.g * opacity, color.b * opacity, color.a * opacity};
        }
        vertices.push_back(Vertex{pos, color, uv, sdf_half, sdf_extra, kind});
    }
};

class DrawList
{
public:
    void clear()
    {
        batches_.clear();
        clips_.clear();
        clips_.push_back(full_clip_);
        texture_slot_ = static_cast<uint32_t>(TextureSlot::White);
        opacity_ = 1.0f;
        opacity_stack_.clear();
        needs_new_batch_ = true;
    }

    void set_full_clip(glm::vec4 clip)
    {
        full_clip_ = clip;
        reset_clip();
    }

    void reset_clip()
    {
        clips_.clear();
        clips_.push_back(full_clip_);
        needs_new_batch_ = true;
    }

    void set_pixel_scale(float scale) { pixel_scale_ = scale > 0.0f ? scale : 1.0f; }
    float pixel_scale() const { return pixel_scale_; }

    void set_snap(bool enabled) { snap_enabled_ = enabled; }
    bool snap_enabled() const { return snap_enabled_; }

    float snap(float v) const
    {
        return snap_enabled_ ? std::round(v * pixel_scale_) / pixel_scale_ : v;
    }
    glm::vec2 snap(glm::vec2 v) const { return {snap(v.x), snap(v.y)}; }

    glm::vec4 snap_rect(glm::vec4 rect) const
    {
        const float x0 = snap(rect.x);
        const float y0 = snap(rect.y);
        const float x1 = snap(rect.x + rect.z);
        const float y1 = snap(rect.y + rect.w);
        return {x0, y0, x1 - x0, y1 - y0};
    }

    void set_clip(glm::vec4 clip)
    {
        clip = snap_rect(clip);
        if (clips_.empty()) clips_.push_back(clip);
        else clips_.back() = clip;
        needs_new_batch_ = true;
    }

    void push_clip(glm::vec4 clip)
    {
        clips_.push_back(intersect(current_clip(), snap_rect(clip)));
        needs_new_batch_ = true;
    }

    void pop_clip()
    {
        if (clips_.size() > 1) clips_.pop_back();
        needs_new_batch_ = true;
    }

    void push_opacity(float value)
    {
        opacity_stack_.push_back(opacity_);
        opacity_ *= std::clamp(value, 0.0f, 1.0f);
        needs_new_batch_ = true;
    }
    void pop_opacity()
    {
        if (opacity_stack_.empty()) return;
        opacity_ = opacity_stack_.back();
        opacity_stack_.pop_back();
        needs_new_batch_ = true;
    }
    float opacity() const { return opacity_; }

    glm::vec4 current_clip() const
    {
        return clips_.empty() ? full_clip_ : clips_.back();
    }

    void set_texture(TextureSlot slot) { set_texture_slot(static_cast<uint32_t>(slot)); }

    void set_texture_slot(uint32_t slot)
    {
        if (texture_slot_ != slot) {
            texture_slot_ = slot;
            needs_new_batch_ = true;
        }
    }

    uint32_t texture_slot() const { return texture_slot_; }

    DrawBatch& batch()
    {
        if (batches_.empty() || needs_new_batch_) {
            if (!batches_.empty() && batches_.back().vertices.empty()) {
                batches_.back().texture_slot = texture_slot_;
                batches_.back().scissor = current_clip();
                batches_.back().opacity = opacity_;
            } else {
                DrawBatch batch;
                batch.texture_slot = texture_slot_;
                batch.scissor = current_clip();
                batch.opacity = opacity_;
                batches_.push_back(std::move(batch));
            }
            needs_new_batch_ = false;
        }
        return batches_.back();
    }

    std::vector<DrawBatch>& batches() { return batches_; }
    const std::vector<DrawBatch>& batches() const { return batches_; }

private:
    static glm::vec4 intersect(glm::vec4 a, glm::vec4 b)
    {
        const float x0 = std::max(a.x, b.x);
        const float y0 = std::max(a.y, b.y);
        const float x1 = std::min(a.x + a.z, b.x + b.z);
        const float y1 = std::min(a.y + a.w, b.y + b.w);
        return {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
    }

    std::vector<DrawBatch> batches_;
    std::vector<glm::vec4> clips_;
    glm::vec4 full_clip_{0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t texture_slot_ = static_cast<uint32_t>(TextureSlot::White);
    bool needs_new_batch_ = true;
    float opacity_ = 1.0f;
    float pixel_scale_ = 1.0f;
    bool snap_enabled_ = true;
    std::vector<float> opacity_stack_;
};

class Drawable
{
public:
    virtual ~Drawable() = default;
    virtual void append_to(DrawList& list) const = 0;
    virtual TextureSlot texture_slot() const { return TextureSlot::White; }
};
} // namespace xel::graphics
