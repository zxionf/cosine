#include "digit_canvas.hpp"

#include "graphics/shapes/box.hpp"
#include "graphics/shapes/line.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace xdigit
{
namespace
{
using xel::graphics::TextureSlot;
using xel::ui::srgb_hex;

const glm::vec4 kBoardFill = srgb_hex(0x0A0D12);
const glm::vec4 kBoardBorder = srgb_hex(0x303845);
const glm::vec4 kGridColor = srgb_hex(0x232B36);
const glm::vec4 kInkColor = srgb_hex(0xEFF5FF);
const glm::vec4 kInkGlow = srgb_hex(0x5A9CFF, 0.28f);
const glm::vec4 kMuted = srgb_hex(0x98A3B3);
const glm::vec4 kText = srgb_hex(0xE7EAEF);

glm::vec4 heat_color(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    const glm::vec4 a = srgb_hex(0x131822);
    const glm::vec4 b = srgb_hex(0x1E5D8A);
    const glm::vec4 c = srgb_hex(0x42B6C9);
    const glm::vec4 d = srgb_hex(0xF5E68C);
    if (t < 0.34f) return glm::mix(a, b, t / 0.34f);
    if (t < 0.68f) return glm::mix(b, c, (t - 0.34f) / 0.34f);
    return glm::mix(c, d, (t - 0.68f) / 0.32f);
}

void append_ribbon(xel::graphics::DrawList& list, const std::vector<glm::vec2>& points,
                   float width, glm::vec4 color)
{
    if (points.size() < 2) return;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const auto base = static_cast<std::uint32_t>(batch.vertices.size());
    const float half = width * 0.5f;
    const glm::vec4 premultiplied = xel::graphics::premultiply_color(color);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const glm::vec2 prev = points[i == 0 ? 0 : i - 1];
        const glm::vec2 next = points[i + 1 < points.size() ? i + 1 : points.size() - 1];
        glm::vec2 tangent = next - prev;
        const float length = glm::length(tangent);
        tangent = length > 1.0e-6f ? tangent / length : glm::vec2{1.0f, 0.0f};
        const glm::vec2 normal{-tangent.y, tangent.x};
        batch.add_vertex(points[i] + normal * half, premultiplied, xel::graphics::kWhiteUv);
        batch.add_vertex(points[i] - normal * half, premultiplied, xel::graphics::kWhiteUv);
    }
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const auto a = static_cast<std::uint32_t>(base + i * 2);
        batch.indices.insert(batch.indices.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
    }
}

float point_segment_distance(glm::vec2 p, glm::vec2 a, glm::vec2 b)
{
    const glm::vec2 ab = b - a;
    const float denom = glm::dot(ab, ab);
    if (denom <= 1.0e-8f) return glm::length(p - a);
    const float t = std::clamp(glm::dot(p - a, ab) / denom, 0.0f, 1.0f);
    return glm::length(p - (a + ab * t));
}
} // namespace

xel::ui::Rect DigitCanvas::board_rect() const
{
    const float pad_x = 28.0f;
    const float top = 54.0f;
    const float preview_band = 214.0f;
    const float side = std::max(120.0f, std::min({480.0f, bounds_.size.x - pad_x * 2.0f,
                                                  bounds_.size.y - top - preview_band}));
    const float x = bounds_.pos.x + (bounds_.size.x - side) * 0.5f;
    const float y = bounds_.pos.y + top;
    return {{x, y}, {side, side}};
}

void DigitCanvas::clear()
{
    strokes_.clear();
    active_ = Stroke{};
    drawing_ = false;
    has_external_ = false;
    preview_input_.fill(0.0f);
    input_.fill(0.0f);
    if (on_commit) on_commit();
}

bool DigitCanvas::load_sample(const DigitSample& sample)
{
    strokes_.clear();
    active_ = Stroke{};
    drawing_ = false;
    has_external_ = false;
    preview_input_.fill(0.0f);
    input_.fill(0.0f);
    for (int i = 0; i < kPixelCount; ++i) {
        const float v = static_cast<float>(sample.pixels[static_cast<std::size_t>(i)]) / 255.0f;
        preview_input_[static_cast<std::size_t>(i)] = v;
        input_[static_cast<std::size_t>(i)] = v;
    }
    has_external_ = true;
    drawing_ = false;
    if (on_commit) on_commit();
    return true;
}

bool DigitCanvas::has_ink() const
{
    for (float v : input_) {
        if (v > 0.02f) return true;
    }
    return false;
}

bool DigitCanvas::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;
    if (!board_rect().contains(pos)) return false;
    has_external_ = false;
    preview_input_.fill(0.0f);
    drawing_ = true;
    active_ = Stroke{};
    const float side = std::max(1.0f, board_rect().size.x);
    active_.radius = std::max(0.5f, brush_px_ * 0.5f) / side;
    begin_stroke(pos);
    return true;
}

bool DigitCanvas::on_mouse_move(glm::vec2 pos)
{
    if (!drawing_) return false;
    append_point(pos);
    return true;
}

bool DigitCanvas::on_mouse_up(glm::vec2 pos, int button)
{
    if (button != 0 || !drawing_) return false;
    append_point(pos);
    drawing_ = false;
    commit_stroke();
    return true;
}

void DigitCanvas::begin_stroke(glm::vec2 pos)
{
    const xel::ui::Rect board = board_rect();
    const glm::vec2 p = glm::clamp((pos - board.pos) / glm::max(board.size, glm::vec2{1.0f, 1.0f}),
                                   glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 1.0f});
    active_.points.push_back(p);
}

void DigitCanvas::append_point(glm::vec2 pos)
{
    if (active_.points.empty()) return;
    const xel::ui::Rect board = board_rect();
    const glm::vec2 p = glm::clamp((pos - board.pos) / glm::max(board.size, glm::vec2{1.0f, 1.0f}),
                                   glm::vec2{0.0f, 0.0f}, glm::vec2{1.0f, 1.0f});
    if (glm::distance(p, active_.points.back()) < 0.0025f) return;
    active_.points.push_back(p);
}

void DigitCanvas::commit_stroke()
{
    if (active_.points.empty()) return;
    strokes_.push_back(std::move(active_));
    active_ = Stroke{};
    rebuild_input();
    if (on_commit) on_commit();
}

void DigitCanvas::rebuild_input()
{
    preview_input_.fill(0.0f);
    input_.fill(0.0f);
    if (strokes_.empty()) return;

    glm::vec2 lo{1.0f, 1.0f};
    glm::vec2 hi{0.0f, 0.0f};
    for (const Stroke& stroke : strokes_) {
        for (const glm::vec2& p : stroke.points) {
            lo = glm::min(lo, p - glm::vec2{stroke.radius});
            hi = glm::max(hi, p + glm::vec2{stroke.radius});
        }
    }
    lo = glm::clamp(lo, glm::vec2{0.0f}, glm::vec2{1.0f});
    hi = glm::clamp(hi, glm::vec2{0.0f}, glm::vec2{1.0f});
    const glm::vec2 extent = glm::max(hi - lo, glm::vec2{1.0e-4f});
    const float scale = 20.0f / std::max(extent.x, extent.y);
    const glm::vec2 mapped = extent * scale;
    const glm::vec2 origin{(28.0f - mapped.x) * 0.5f, (28.0f - mapped.y) * 0.5f};

    constexpr int kSuper = 4;
    constexpr int kHigh = 28 * kSuper;
    std::array<unsigned char, kHigh * kHigh> mask{};
    auto to_input = [&](glm::vec2 p) {
        return (glm::vec2{(p.x - lo.x) * scale, (p.y - lo.y) * scale} + origin) *
               static_cast<float>(kSuper);
    };

    for (const Stroke& stroke : strokes_) {
        const float radius_px = std::max(0.6f, stroke.radius * scale * static_cast<float>(kSuper));
        const auto draw_capsule = [&](glm::vec2 a, glm::vec2 b) {
            const int min_x = std::clamp(static_cast<int>(std::floor(std::min(a.x, b.x) - radius_px)),
                                         0, kHigh - 1);
            const int max_x = std::clamp(static_cast<int>(std::ceil(std::max(a.x, b.x) + radius_px)),
                                         0, kHigh - 1);
            const int min_y = std::clamp(static_cast<int>(std::floor(std::min(a.y, b.y) - radius_px)),
                                         0, kHigh - 1);
            const int max_y = std::clamp(static_cast<int>(std::ceil(std::max(a.y, b.y) + radius_px)),
                                         0, kHigh - 1);
            for (int y = min_y; y <= max_y; ++y) {
                for (int x = min_x; x <= max_x; ++x) {
                    const glm::vec2 p{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
                    if (point_segment_distance(p, a, b) <= radius_px) mask[y * kHigh + x] = 1;
                }
            }
        };
        if (stroke.points.size() == 1) {
            const glm::vec2 p = to_input(stroke.points.front());
            draw_capsule(p, p);
        } else {
            for (std::size_t i = 0; i + 1 < stroke.points.size(); ++i) {
                draw_capsule(to_input(stroke.points[i]), to_input(stroke.points[i + 1]));
            }
        }
    }

    for (int y = 0; y < 28; ++y) {
        for (int x = 0; x < 28; ++x) {
            int sum = 0;
            for (int sy = 0; sy < kSuper; ++sy) {
                for (int sx = 0; sx < kSuper; ++sx) {
                    sum += mask[(y * kSuper + sy) * kHigh + x * kSuper + sx];
                }
            }
            const float value = static_cast<float>(sum) / static_cast<float>(kSuper * kSuper);
            preview_input_[static_cast<std::size_t>(y * 28 + x)] = value;
            input_[static_cast<std::size_t>(y * 28 + x)] = value;
        }
    }
}

void DigitCanvas::paint(xel::ui::PaintContext& ctx) const
{
    xel::graphics::DrawList& list = ctx.list;
    const auto& t = ctx.theme;
    const xel::ui::Rect board = board_rect();

    if (ctx.atlas != nullptr) {
        ctx.atlas->append_text(list, bounds_.pos.x + 28.0f, bounds_.pos.y + 16.0f, 18.0f,
                               "手写数字 CNN", kText);
        const std::string hint = drawing_ ? "继续书写 松手识别" : "左键在画板书写 松手自动识别";
        ctx.atlas->append_text(list, bounds_.pos.x + 28.0f + 162.0f, bounds_.pos.y + 21.0f, 12.0f,
                               hint, kMuted);
    }
    paint_board(ctx, board);
    paint_previews(ctx);
    (void)t;
}

void DigitCanvas::paint_board(xel::ui::PaintContext& ctx, xel::ui::Rect board) const
{
    xel::graphics::DrawList& list = ctx.list;
    const glm::vec4 rect{board.pos.x, board.pos.y, board.size.x, board.size.y};
    xel::graphics::append_rounded_rect(list, rect, 10.0f, kBoardFill);
    xel::graphics::append_rounded_ring(list, rect, 10.0f, 1.0f, kBoardBorder);

    for (int i = 1; i < 4; ++i) {
        const float frac = static_cast<float>(i) * 0.25f;
        const float gx = board.pos.x + board.size.x * frac;
        const float gy = board.pos.y + board.size.y * frac;
        xel::graphics::Line{gx, board.pos.y + 1.0f, gx, board.pos.y + board.size.y - 1.0f, 1.0f,
                            glm::vec4{kGridColor.r, kGridColor.g, kGridColor.b, 0.55f}}
            .append_to(list);
        xel::graphics::Line{board.pos.x + 1.0f, gy, board.pos.x + board.size.x - 1.0f, gy, 1.0f,
                            glm::vec4{kGridColor.r, kGridColor.g, kGridColor.b, 0.55f}}
            .append_to(list);
    }

    if (has_external_) {
        const float cell = board.size.x * 0.76f / 28.0f;
        const float start_x = board.pos.x + (board.size.x - cell * 28.0f) * 0.5f;
        const float start_y = board.pos.y + (board.size.y - cell * 28.0f) * 0.5f;
        for (int y = 0; y < 28; ++y) {
            for (int x = 0; x < 28; ++x) {
                const float v = preview_input_[static_cast<std::size_t>(y * 28 + x)];
                if (v <= 0.01f) continue;
                const glm::vec4 color = glm::mix(kBoardFill, kInkColor, v);
                xel::graphics::append_sdf_rect(
                    list, {start_x + static_cast<float>(x) * cell,
                           start_y + static_cast<float>(y) * cell, cell + 0.2f, cell + 0.2f},
                    0.0f, color);
            }
        }
        return;
    }

    const auto append_stroke = [&](const Stroke& stroke) {
        if (stroke.points.empty()) return;
        std::vector<glm::vec2> pts;
        pts.reserve(stroke.points.size());
        for (const glm::vec2& p : stroke.points) {
            pts.push_back(board.pos + p * board.size);
        }
        const float width = std::max(2.0f, stroke.radius * 2.0f * board.size.x);
        if (pts.size() == 1) {
            const float r = width * 0.5f;
            xel::graphics::append_sdf_rect(list, {pts[0].x - r, pts[0].y - r, r * 2.0f, r * 2.0f},
                                           r, kInkColor);
            return;
        }
        append_ribbon(list, pts, width + 6.0f, kInkGlow);
        append_ribbon(list, pts, width, kInkColor);
        for (const glm::vec2& p : {pts.front(), pts.back()}) {
            const float r = width * 0.5f;
            xel::graphics::append_sdf_rect(list, {p.x - r, p.y - r, r * 2.0f, r * 2.0f}, r,
                                           kInkColor);
        }
    };
    for (const Stroke& stroke : strokes_) append_stroke(stroke);
    if (drawing_) append_stroke(active_);
}

void DigitCanvas::paint_previews(xel::ui::PaintContext& ctx) const
{
    xel::graphics::DrawList& list = ctx.list;
    const xel::ui::Rect board = board_rect();
    const float y0 = board.pos.y + board.size.y + 16.0f;
    const float avail_h = bounds_.pos.y + bounds_.size.y - y0 - 14.0f;
    if (avail_h < 60.0f || ctx.atlas == nullptr) return;

    const float total_w = show_features_ ? 568.0f : 120.0f;
    const float scale = std::min(1.0f, (bounds_.size.x - 48.0f) / 568.0f);
    const float side = 120.0f * scale;
    const float tile = 44.0f * scale;
    const float gap = 8.0f * scale;
    const float start_x = bounds_.pos.x + (bounds_.size.x - total_w * scale) * 0.5f;
    const float label_y = y0;
    const float grid_y = y0 + 20.0f;

    ctx.atlas->append_text(list, start_x, label_y, 12.0f, "输入 28x28", kMuted);
    const glm::vec4 input_rect{start_x, grid_y, side, side};
    xel::graphics::append_rounded_rect(list, input_rect, 6.0f, kBoardFill);
    xel::graphics::append_rounded_ring(list, input_rect, 6.0f, 1.0f, kBoardBorder);
    const float cell = side / 28.0f;
    for (int y = 0; y < 28; ++y) {
        for (int x = 0; x < 28; ++x) {
            const float v = preview_input_[static_cast<std::size_t>(y * 28 + x)];
            if (v <= 0.01f) continue;
            const glm::vec4 color = glm::mix(kBoardFill, kInkColor, v);
            xel::graphics::append_sdf_rect(
                list, {start_x + static_cast<float>(x) * cell, grid_y + static_cast<float>(y) * cell,
                       cell + 0.1f, cell + 0.1f},
                0.0f, color);
        }
    }

    if (!show_features_) return;

    const float pool1_x = start_x + side + 24.0f * scale;
    ctx.atlas->append_text(list, pool1_x, label_y, 12.0f, "Conv1+Pool1  8x14x14", kMuted);
    if (output_ != nullptr && output_->valid) {
        for (int co = 0; co < kConv1Out; ++co) {
            float max_value = 1.0e-6f;
            for (int i = 0; i < kPool1Size * kPool1Size; ++i) {
                max_value = std::max(max_value, output_->pool1[static_cast<std::size_t>(co) * 196 + i]);
            }
            const int col = co % 4;
            const int row = co / 4;
            const float tile_x = pool1_x + static_cast<float>(col) * (tile + gap);
            const float tile_y = grid_y + static_cast<float>(row) * (tile + gap);
            const glm::vec4 tile_rect{tile_x, tile_y, tile, tile};
            xel::graphics::append_rounded_rect(list, tile_rect, 3.0f, kBoardFill);
            const float pcell = tile / static_cast<float>(kPool1Size);
            for (int py = 0; py < kPool1Size; ++py) {
                for (int px = 0; px < kPool1Size; ++px) {
                    const float value =
                        output_->pool1[static_cast<std::size_t>(co) * 196 + py * 14 + px];
                    xel::graphics::append_sdf_rect(
                        list, {tile_x + static_cast<float>(px) * pcell,
                               tile_y + static_cast<float>(py) * pcell, pcell + 0.1f, pcell + 0.1f},
                        0.0f, heat_color(value / max_value));
                }
            }
        }
    } else {
        for (int co = 0; co < kConv1Out; ++co) {
            const int col = co % 4;
            const int row = co / 4;
            const glm::vec4 tile_rect{pool1_x + static_cast<float>(col) * (tile + gap),
                                      grid_y + static_cast<float>(row) * (tile + gap), tile, tile};
            xel::graphics::append_rounded_rect(list, tile_rect, 3.0f, kBoardFill);
            xel::graphics::append_rounded_ring(list, tile_rect, 3.0f, 1.0f, kBoardBorder);
        }
    }

    const float pool2_x = pool1_x + 4.0f * tile + 3.0f * gap + 24.0f * scale;
    ctx.atlas->append_text(list, pool2_x, label_y, 12.0f, "Conv2+Pool2  8x7x7", kMuted);
    if (output_ != nullptr && output_->valid) {
        for (int co = 0; co < kConv1Out; ++co) {
            float max_value = 1.0e-6f;
            for (int i = 0; i < kPool2Size * kPool2Size; ++i) {
                max_value =
                    std::max(max_value, output_->pool2[static_cast<std::size_t>(co) * 49 + i]);
            }
            const int col = co % 4;
            const int row = co / 4;
            const float tile_x = pool2_x + static_cast<float>(col) * (tile + gap);
            const float tile_y = grid_y + static_cast<float>(row) * (tile + gap);
            const glm::vec4 tile_rect{tile_x, tile_y, tile, tile};
            xel::graphics::append_rounded_rect(list, tile_rect, 3.0f, kBoardFill);
            const float pcell = tile / static_cast<float>(kPool2Size);
            for (int py = 0; py < kPool2Size; ++py) {
                for (int px = 0; px < kPool2Size; ++px) {
                    const float value =
                        output_->pool2[static_cast<std::size_t>(co) * 49 + py * 7 + px];
                    xel::graphics::append_sdf_rect(
                        list, {tile_x + static_cast<float>(px) * pcell,
                               tile_y + static_cast<float>(py) * pcell, pcell + 0.1f, pcell + 0.1f},
                        0.0f, heat_color(value / max_value));
                }
            }
        }
    } else {
        for (int co = 0; co < kConv1Out; ++co) {
            const int col = co % 4;
            const int row = co / 4;
            const glm::vec4 tile_rect{pool2_x + static_cast<float>(col) * (tile + gap),
                                      grid_y + static_cast<float>(row) * (tile + gap), tile, tile};
            xel::graphics::append_rounded_rect(list, tile_rect, 3.0f, kBoardFill);
            xel::graphics::append_rounded_ring(list, tile_rect, 3.0f, 1.0f, kBoardBorder);
        }
    }
}
} // namespace xdigit
