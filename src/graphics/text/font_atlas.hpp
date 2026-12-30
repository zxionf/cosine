#pragma once

#include "graphics/drawable.hpp"
#include "core/utf8.hpp"

#include <cstdint>
#include <functional>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <algorithm>
#include <cstddef>
#include <utility>

namespace xel::graphics
{
struct TextClip
{
    float left = -1.0e9f;
    float top = -1.0e9f;
    float right = 1.0e9f;
    float bottom = 1.0e9f;
};

// 文字原点对齐策略：Physical 强制物理像素 None 保留亚像素 FollowList 沿用 DrawList 开关
enum class TextSnapMode
{
    FollowList,
    Physical,
    None,
};

class FontAtlas
{
public:
    struct Glyph
    {
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 0.0f;
        float v1 = 0.0f;
        float advance_ratio = 0.5f;
        float width_ratio = 0.0f;
        float height_ratio = 0.0f;
        float bearing_x_ratio = 0.0f;
        float bearing_y_ratio = 0.0f;
    };

    struct Metrics
    {
        float ascent_ratio = 1.0f;
        float descent_ratio = 0.0f;
        float line_height_ratio = 1.0f;
    };

    using GlyphLoader = std::function<bool(FontAtlas&, char32_t, int pixel_size)>;

    static Metrics normalize_metrics(Metrics metrics);

    void load(int tex_width, int tex_height, const unsigned char* rgba);
    void begin_generated(int tex_size, Metrics metrics, bool smooth, int base_pixel_size = 16);

    bool add_glyph(char32_t codepoint,
                   const unsigned char* bitmap, int width, int height, int pitch,
                   float advance_ratio, float bearing_x_ratio, float bearing_y_ratio,
                   float pixel_size);
    void add_empty_glyph(char32_t codepoint, float advance_ratio, float pixel_size = 16.0f);

    void set_glyph_loader(GlyphLoader loader)
    {
        glyph_loaders_.clear();
        if (loader) glyph_loaders_.push_back(std::move(loader));
        missing_.clear();
    }
    // 字体回退链：按注册顺序尝试 只在前一个字体缺字时落到下一个
    void add_glyph_loader(GlyphLoader loader)
    {
        if (!loader) return;
        glyph_loaders_.push_back(std::move(loader));
        missing_.clear();
    }
    std::size_t glyph_loader_count() const { return glyph_loaders_.size(); }

    static int quantize_size(float size);

    bool ensure_glyph(char32_t codepoint, int pixel_size);
    bool ensure_glyph(char32_t codepoint) { return ensure_glyph(codepoint, base_pixel_size_); }
    int base_pixel_size() const { return base_pixel_size_; }

    void set_pixel_ratio(float ratio) { pixel_ratio_ = ratio > 0.0f ? ratio : 1.0f; }
    float pixel_ratio() const { return pixel_ratio_; }

    // 动态字号：开 → 每个字号档单独栅格化（任意字号最清晰 但图集随缩放增长）；
    // 关 → 所有字号都用基准字形 大字号靠放大（调用方用就近采样） 图集大小与字号无关
    void set_dynamic_sizes(bool enabled) { dynamic_sizes_ = enabled; }
    bool dynamic_sizes() const { return dynamic_sizes_; }

    // 当前字号要查（/要栅格化）的像素尺寸；关掉动态字号时恒为基准字号
    int glyph_pixel_size(float size) const
    {
        return dynamic_sizes_ ? quantize_size(size * pixel_ratio_) : base_pixel_size_;
    }

    bool valid() const { return tex_width_ > 0 && tex_height_ > 0; }
    int width() const { return tex_width_; }
    int height() const { return tex_height_; }
    int cell_px() const { return cell_px_; }
    bool smooth() const { return smooth_; }
    const Metrics& metrics() const { return metrics_; }
    const std::vector<unsigned char>& pixels() const { return pixels_; }
    glm::vec2 white_uv() const { return white_uv_; }
    uint64_t revision() const { return revision_; }

    float used_ratio() const;
    // 已入图集的字形数（含各种量化字号）；missing = 请求过但上游字体没有的码位
    std::size_t glyph_count() const { return glyphs_.size(); }
    std::size_t missing_count() const { return missing_.size(); }
    bool last_add_out_of_space() const { return last_add_out_of_space_; }

    bool take_dirty_rect(int& x, int& y, int& w, int& h);

    float line_height(float size) const { return metrics_.line_height_ratio * size; }

    float centered_text_y(float size, float top, float box_height) const
    {
        return top + std::max(0.0f, (box_height - line_height(size)) * 0.5f);
    }
    static float estimate_text_width(std::string_view text, float size)
    {
        return static_cast<float>(utf8_codepoint_count(text)) * size * 0.5f;
    }
    float line_step(float size, float line_spacing) const { return line_height(size) + line_spacing; }

    bool has_glyph(char32_t codepoint, int pixel_size) const;
    bool has_glyph(char32_t codepoint) const { return has_glyph(codepoint, base_pixel_size_); }
    const Glyph* glyph(char32_t codepoint, int pixel_size) const;
    const Glyph* glyph(char32_t codepoint) const { return glyph(codepoint, base_pixel_size_); }

    glm::vec2 measure(std::string_view text, float size, float line_spacing = 0.0f);
    float measure_width(std::string_view text, float size);
    glm::vec2 measure_wrapped(std::string_view text, float size, float max_width,
                              float line_spacing = 0.0f);

    void append_text(DrawList& list, float x, float y, float size,
                     std::string_view text, glm::vec4 color,
                     const TextClip& clip = {}, float line_spacing = 0.0f,
                     TextSnapMode snap = TextSnapMode::FollowList);

    void append_text_wrapped(DrawList& list, float x, float y, float size,
                             std::string_view text, glm::vec4 color,
                             float max_width, int max_lines = 0, bool ellipsis = false,
                             const TextClip& clip = {}, float line_spacing = 0.0f,
                             TextSnapMode snap = TextSnapMode::FollowList);

private:
    const Glyph* glyph_or_fallback(char32_t codepoint, int pixel_size) const;
    static uint64_t glyph_key(char32_t codepoint, int pixel_size);
    void append_glyph(DrawBatch& batch, float& pen_x, float& pen_y, float size,
                      char32_t codepoint, glm::vec4 color, const TextClip& clip) const;
    void mark_revision() { ++revision_; }

    int tex_width_ = 0;
    int tex_height_ = 0;
    int cell_px_ = 8;
    bool smooth_ = false;
    glm::vec2 white_uv_{0.0f, 0.0f};
    Metrics metrics_{};
    std::vector<unsigned char> pixels_;
    std::unordered_map<uint64_t, Glyph> glyphs_;
    std::unordered_set<uint64_t> missing_;
    int base_pixel_size_ = 16;
    float pixel_ratio_ = 1.0f;
    bool dynamic_sizes_ = true;
    std::vector<GlyphLoader> glyph_loaders_;
    uint64_t revision_ = 0;
    bool last_add_out_of_space_ = false;
    int dirty_min_x_ = std::numeric_limits<int>::max();
    int dirty_min_y_ = std::numeric_limits<int>::max();
    int dirty_max_x_ = -1;
    int dirty_max_y_ = -1;

    int pack_x_ = 1;
    int pack_y_ = 1;
    int pack_row_height_ = 0;
};
} // namespace xel::graphics
