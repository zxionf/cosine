#include "video_scene.hpp"

#include "graphics/shapes.hpp"
#include "ui/geom/rect.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace xvideo
{
namespace
{
using xel::graphics::DrawList;
using xel::graphics::ShapeStyle;
using xel::graphics::StrokeAlign;
using xel::ui::srgb_hex;

constexpr float kPi = 3.14159265358979323846f;

struct Palette
{
    glm::vec4 background = srgb_hex(0x101318);
    glm::vec4 panel = srgb_hex(0x171B22);
    glm::vec4 grid = srgb_hex(0x1C222C);
    glm::vec4 border = srgb_hex(0x343E4D);
    glm::vec4 text = srgb_hex(0xE7EBF2);
    glm::vec4 muted = srgb_hex(0x7C8696);
    glm::vec4 accent = srgb_hex(0xD98B32);
    glm::vec4 blue = srgb_hex(0x6FA8FF);
    glm::vec4 green = srgb_hex(0x7ECB8D);
    glm::vec4 red = srgb_hex(0xE06C75);
    glm::vec4 purple = srgb_hex(0xB48EAD);
    glm::vec4 track = srgb_hex(0x252C38);
};

Palette palette()
{
    return Palette{};
}

void fill_rect(DrawList& list, xel::ui::Rect rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    xel::graphics::draw_rect(list, {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y}, color);
}

void stroke_rect(DrawList& list, xel::ui::Rect rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    ShapeStyle style = xel::graphics::pixel_style();
    style.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke = color;
    style.stroke_width = 1.0f;
    style.stroke_align = StrokeAlign::Inside;
    xel::graphics::draw_frame(list, {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y}, 0.0f,
                              style);
}

float clamp01(float value)
{
    return std::clamp(value, 0.0f, 1.0f);
}

float fract(float value)
{
    return value - std::floor(value);
}
} // namespace

void DemoScene::set_viewport(glm::vec2 size)
{
    viewport_.x = std::max(1.0f, size.x);
    viewport_.y = std::max(1.0f, size.y);
}

void DemoScene::advance(float dt)
{
    if (!(dt > 0.0f)) return;
    time_ += dt;
    ++frame_;
}

void DemoScene::set_time(float seconds, std::uint32_t frame)
{
    time_ = seconds;
    frame_ = frame;
}

xel::graphics::TextureHandle DemoScene::texture() const
{
    return xel::graphics::kFontTexture;
}

void DemoScene::append_to(DrawList& list) const
{
    const Palette p = palette();
    const float w = viewport_.x;
    const float h = viewport_.y;
    const float margin = std::max(12.0f, std::min(w, h) * 0.04f);
    const float header_h = std::max(44.0f, h * 0.09f);
    const float footer_h = std::max(34.0f, h * 0.065f);
    const float body_top = header_h;
    const float body_bottom = h - footer_h;

    // 背景与网格：全部直角矩形
    fill_rect(list, {{0.0f, 0.0f}, {w, h}}, p.background);

    const float grid_step = std::max(24.0f, std::min(w, h) * 0.075f);
    for (float x = margin; x <= w - margin + 0.5f; x += grid_step) {
        fill_rect(list, {{x, body_top}, {1.0f, std::max(0.0f, body_bottom - body_top)}}, p.grid);
    }
    for (float y = body_top; y <= body_bottom + 0.5f; y += grid_step) {
        fill_rect(list, {{0.0f, y}, {w, 1.0f}}, p.grid);
    }

    // 顶栏
    fill_rect(list, {{0.0f, 0.0f}, {w, header_h}}, p.panel);
    fill_rect(list, {{0.0f, header_h - 1.0f}, {w, 1.0f}}, p.border);
    const xel::ui::Rect badge{{margin, header_h * 0.5f - 4.0f}, {8.0f, 8.0f}};
    fill_rect(list, badge, p.accent);

    const float title_size = std::max(14.0f, header_h * 0.36f);
    const float title_y = (header_h - title_size * 1.25f) * 0.5f;
    if (atlas_ != nullptr) {
        const xel::graphics::TextClip clip{0.0f, 0.0f, w, h};
        atlas_->append_text(list, badge.right() + 10.0f, title_y, title_size,
                            "VIDEO EXPORT TEST / cosine", p.text, clip);
        const std::string info =
            std::format("frame {:04d}   t={:.3f}s", frame_, time_);
        const float info_w = atlas_->measure(info, std::max(11.0f, title_size * 0.72f)).x;
        atlas_->append_text(list, w - margin - info_w, title_y + title_size * 0.12f,
                            std::max(11.0f, title_size * 0.72f), info, p.muted, clip);
        const std::string res = std::format("{}x{}", static_cast<int>(w), static_cast<int>(h));
        const float res_w = atlas_->measure(res, std::max(10.0f, title_size * 0.55f)).x;
        atlas_->append_text(list, w - margin - res_w, header_h - title_size * 0.56f,
                            std::max(10.0f, title_size * 0.55f), res, p.muted, clip);
    }

    // 中央旋转指针 + 轨道
    const float center_x = w * 0.5f;
    const float center_y = body_top + (body_bottom - body_top) * 0.48f;
    const float ring_radius = std::max(24.0f, std::min(w, h) * 0.15f);
    ShapeStyle ring_style = xel::graphics::smooth_style();
    ring_style.snap_physical = true;
    ring_style.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    ring_style.stroke = p.blue;
    ring_style.stroke_width = 2.0f;
    ring_style.stroke_align = StrokeAlign::Inside;
    xel::graphics::draw_ring(list, {center_x, center_y}, ring_radius, ring_style);

    const float angle = time_ * 1.35f - kPi * 0.5f;
    const float pointer_len = ring_radius * 0.82f;
    const glm::vec2 pointer_end{center_x + std::cos(angle) * pointer_len,
                                center_y + std::sin(angle) * pointer_len};
    ShapeStyle pointer_style = xel::graphics::pixel_style();
    pointer_style.stroke = p.accent;
    pointer_style.stroke_width = 4.0f;
    pointer_style.stroke_align = StrokeAlign::Center;
    xel::graphics::draw_line(list, {center_x, center_y}, pointer_end, pointer_style);

    fill_rect(list, {{center_x - 5.0f, center_y - 5.0f}, {10.0f, 10.0f}}, p.accent);
    const std::string seconds =
        std::format("{:.2f}s", time_);
    if (atlas_ != nullptr) {
        const xel::graphics::TextClip clip{0.0f, 0.0f, w, h};
        const float sec_size = std::max(12.0f, h * 0.035f);
        const float sec_w = atlas_->measure(seconds, sec_size).x;
        atlas_->append_text(list, center_x - sec_w * 0.5f, center_y + ring_radius + 10.0f,
                            sec_size, seconds, p.muted, clip);
    }

    // 移动方块：每帧位置连续变化 用来验证帧顺序与动画时间
    const std::array<glm::vec4, 5> colors = {p.accent, p.blue, p.green, p.red, p.purple};
    const float block = std::max(12.0f, std::min(w, h) * 0.052f);
    const float tracks_left = margin;
    const float tracks_right = w - margin - block;
    const float tracks_top = body_top + std::max(18.0f, h * 0.035f);
    const float track_gap = std::max(block * 1.5f, h * 0.065f);
    for (int i = 0; i < 5; ++i) {
        const float phase = time_ * (0.7f + static_cast<float>(i) * 0.17f) +
                            static_cast<float>(i) * 0.9f;
        const float t = 0.5f + 0.5f * std::sin(phase);
        const float x = tracks_left + (tracks_right - tracks_left) * t;
        const float y = tracks_top + static_cast<float>(i) * track_gap;
        fill_rect(list, {{tracks_left, y + block * 0.5f - 1.0f},
                         {tracks_right - tracks_left + block, 2.0f}},
                  p.track);
        const xel::ui::Rect box{{x, y}, {block, block}};
        fill_rect(list, box, colors[static_cast<std::size_t>(i)]);
        stroke_rect(list, box, p.border);
    }

    // 频谱柱：底部一排跳动矩形
    const float bars_bottom = body_bottom - std::max(14.0f, h * 0.025f);
    const float bars_max_h = std::max(16.0f, (body_bottom - body_top) * 0.18f);
    const float bars_width = w - margin * 2.0f;
    const int bar_count = 28;
    const float bar_gap = 3.0f;
    const float bar_w = std::max(2.0f, (bars_width - bar_gap * float(bar_count - 1)) /
                                           float(bar_count));
    for (int i = 0; i < bar_count; ++i) {
        const float phase = time_ * 3.2f + static_cast<float>(i) * 0.42f;
        const float wave = 0.15f + 0.85f * std::fabs(std::sin(phase));
        const float bar_h = 4.0f + bars_max_h * wave;
        const float x = margin + static_cast<float>(i) * (bar_w + bar_gap);
        const glm::vec4 color = (i % 2 == 0) ? p.accent : p.blue;
        fill_rect(list, {{x, bars_bottom - bar_h}, {bar_w, bar_h}}, color);
    }

    // 摆动进度条
    const float progress = clamp01(0.5f + 0.5f * std::sin(time_ * 2.2f));
    const float bar_y = body_bottom - bars_max_h - std::max(14.0f, h * 0.03f);
    const float bar_h = 8.0f;
    const xel::ui::Rect progress_rect{{margin, bar_y}, {w - margin * 2.0f, bar_h}};
    fill_rect(list, progress_rect, p.track);
    fill_rect(list, {{margin, bar_y}, {progress_rect.size.x * progress, bar_h}}, p.accent);
    stroke_rect(list, progress_rect, p.border);

    if (atlas_ != nullptr) {
        const xel::graphics::TextClip clip{0.0f, 0.0f, w, h};
        const float label_size = std::max(10.0f, h * 0.025f);
        const std::string pct = std::format("{:.0f}%", progress * 100.0f);
        atlas_->append_text(list, margin, bar_y - label_size * 1.5f, label_size,
                            "animate progress", p.muted, clip);
        const float pct_w = atlas_->measure(pct, label_size).x;
        atlas_->append_text(list, w - margin - pct_w, bar_y - label_size * 1.5f, label_size,
                            pct, p.accent, clip);
    }

    // 底栏与循环进度
    fill_rect(list, {{0.0f, h - footer_h}, {w, footer_h}}, p.panel);
    fill_rect(list, {{0.0f, h - footer_h}, {w, 1.0f}}, p.border);
    const float loop_t = fract(time_ / 6.0f);
    const xel::ui::Rect footer_bar{{margin, h - footer_h * 0.5f - 3.0f},
                                   {w - margin * 2.0f, 6.0f}};
    fill_rect(list, footer_bar, p.track);
    fill_rect(list, {{footer_bar.pos.x, footer_bar.pos.y}, {footer_bar.size.x * loop_t, 6.0f}},
              p.green);
    stroke_rect(list, footer_bar, p.border);
    if (atlas_ != nullptr) {
        const xel::graphics::TextClip clip{0.0f, 0.0f, w, h};
        const float foot_size = std::max(9.0f, footer_h * 0.32f);
        atlas_->append_text(list, margin, h - footer_h * 0.34f, foot_size,
                            "deterministic time / fixed dt / async frame sink / ffmpeg pipe",
                            p.muted, clip);
        const std::string loop_text = std::format("loop {:.0f}%", loop_t * 100.0f);
        const float loop_w = atlas_->measure(loop_text, foot_size).x;
        atlas_->append_text(list, w - margin - loop_w, h - footer_h * 0.34f, foot_size,
                            loop_text, p.muted, clip);
    }
    stroke_rect(list, {{0.0f, 0.0f}, {w, h}}, p.border);
}
} // namespace xvideo
