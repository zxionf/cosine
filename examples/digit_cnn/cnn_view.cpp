#include "cnn_view.hpp"

#include "graphics/shapes/box.hpp"
#include "graphics/shapes/line.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace xdigit
{
namespace
{
using xel::ui::srgb_hex;

const glm::vec4 kMuted = srgb_hex(0x98A3B3);
const glm::vec4 kText = srgb_hex(0xE7EAEF);
const glm::vec4 kTrack = srgb_hex(0x232A34);
const glm::vec4 kCardFill = srgb_hex(0x1D222A);
const glm::vec4 kCardBorder = srgb_hex(0x3D4654);

void draw_card(xel::ui::PaintContext& ctx, xel::ui::Rect bounds)
{
    const glm::vec4 rect{bounds.pos.x, bounds.pos.y, bounds.size.x, bounds.size.y};
    xel::graphics::append_rounded_rect(ctx.list, rect, 8.0f, kCardFill);
    xel::graphics::append_rounded_ring(ctx.list, rect, 8.0f, 1.0f, kCardBorder);
}
} // namespace

PredictionView::PredictionView(float height) : height_(height)
{
    set_preferred_size({0.0f, height_});
}

glm::vec2 PredictionView::measure(glm::vec2) { return {0.0f, height_}; }

void PredictionView::paint(xel::ui::PaintContext& ctx) const
{
    xel::graphics::DrawList& list = ctx.list;
    const auto& t = ctx.theme;
    const xel::ui::Rect bounds{bounds_.pos, bounds_.size};
    draw_card(ctx, bounds);
    if (ctx.atlas == nullptr) return;

    const float left_w = 96.0f;
    const float top = bounds.pos.y;
    const float x = bounds.pos.x;
    ctx.atlas->append_text(list, x + 14.0f, top + 12.0f, 12.0f, "预测结果", kMuted);

    const bool valid = output_ != nullptr && output_->valid;
    std::string big = valid ? std::to_string(output_->digit) : "?";
    const float big_size = 54.0f;
    const glm::vec2 big_measure = ctx.atlas->measure(big, big_size);
    const glm::vec4 big_color = valid ? t.accent_text : kMuted;
    ctx.atlas->append_text(list, x + (left_w - big_measure.x) * 0.5f,
                           top + 30.0f + (84.0f - big_measure.y) * 0.5f, big_size, big,
                           big_color);

    const float divider_x = x + left_w;
    xel::graphics::Line{divider_x, top + 14.0f, divider_x, top + bounds.size.y - 14.0f, 1.0f,
                        kCardBorder}
        .append_to(list);

    const float rx = divider_x + 16.0f;
    if (!valid) {
        ctx.atlas->append_text(list, rx, top + 42.0f, 14.0f, "等待输入", kText);
        ctx.atlas->append_text(list, rx, top + 66.0f, 12.0f, "书写数字或载入示例", kMuted);
        return;
    }

    char conf[64];
    std::snprintf(conf, sizeof(conf), "置信度 %.2f%%", static_cast<double>(output_->confidence * 100.0f));
    ctx.atlas->append_text(list, rx, top + 16.0f, 15.0f, conf, kText);

    int top3[3] = {0, 1, 2};
    std::sort(top3, top3 + 3, [&](int a, int b) {
        return output_->probabilities[static_cast<std::size_t>(a)] >
               output_->probabilities[static_cast<std::size_t>(b)];
    });
    float line_y = top + 46.0f;
    for (int rank = 0; rank < 3; ++rank) {
        char line[64];
        std::snprintf(line, sizeof(line), "Top-%d   %d   %5.2f%%", rank + 1, top3[rank],
                      static_cast<double>(
                          output_->probabilities[static_cast<std::size_t>(top3[rank])] * 100.0f));
        ctx.atlas->append_text(list, rx, line_y, 12.0f, line,
                               rank == 0 ? t.accent_text : kMuted);
        line_y += 19.0f;
    }
}

ProbabilityView::ProbabilityView(float height) : height_(height)
{
    set_preferred_size({0.0f, height_});
}

glm::vec2 ProbabilityView::measure(glm::vec2) { return {0.0f, height_}; }

void ProbabilityView::paint(xel::ui::PaintContext& ctx) const
{
    xel::graphics::DrawList& list = ctx.list;
    const auto& t = ctx.theme;
    if (ctx.atlas == nullptr) return;

    const float row_h = bounds_.size.y / static_cast<float>(kClasses);
    const float bar_h = std::min(12.0f, row_h - 4.0f);
    const float track_x = bounds_.pos.x + 26.0f;
    const float track_w = std::max(20.0f, bounds_.size.x - 26.0f - 54.0f);
    const int predicted = (output_ != nullptr && output_->valid) ? output_->digit : -1;
    for (int d = 0; d < kClasses; ++d) {
        const float row_y = bounds_.pos.y + static_cast<float>(d) * row_h;
        const float bar_y = row_y + (row_h - bar_h) * 0.5f;
        const bool active = d == predicted;
        const glm::vec4 digit_color = active ? t.accent_text : kText;
        const float glyph_h = ctx.atlas->measure("0", 13.0f).y;
        ctx.atlas->append_text(list, bounds_.pos.x + 2.0f, row_y + (row_h - glyph_h) * 0.5f,
                               13.0f, std::to_string(d), digit_color);
        xel::graphics::append_rounded_rect(list, {track_x, bar_y, track_w, bar_h},
                                           bar_h * 0.5f, kTrack);
        const float p = output_ != nullptr && output_->valid
                            ? output_->probabilities[static_cast<std::size_t>(d)]
                            : 0.0f;
        if (p > 0.001f) {
            const float fill_w = std::max(bar_h, track_w * std::clamp(p, 0.0f, 1.0f));
            xel::graphics::append_rounded_rect(
                list, {track_x, bar_y, std::min(fill_w, track_w), bar_h}, bar_h * 0.5f,
                active ? t.accent : glm::vec4{t.accent.r, t.accent.g, t.accent.b, 0.48f});
        }
        char percent[16];
        std::snprintf(percent, sizeof(percent), "%.1f", p * 100.0f);
        const glm::vec2 pm = ctx.atlas->measure(percent, 12.0f);
        ctx.atlas->append_text(list, bounds_.pos.x + bounds_.size.x - pm.x - 2.0f,
                               row_y + (row_h - pm.y) * 0.5f, 12.0f, percent,
                               active ? t.accent_text : kMuted);
    }
}
} // namespace xdigit
