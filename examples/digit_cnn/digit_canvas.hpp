#pragma once

#include "cnn_model.hpp"

#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/geom/rect.hpp"

#include <array>
#include <functional>
#include <vector>

namespace xdigit
{
class DigitCanvas final : public xel::ui::Node
{
public:
    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Custom; }
    bool hit_testable() const override { return true; }
    bool focusable() const override { return true; }

    void set_output(const CnnOutput* output) { output_ = output; }
    void set_brush_px(float pixels) { brush_px_ = pixels; }
    float brush_px() const { return brush_px_; }
    void set_show_features(bool show) { show_features_ = show; }
    bool show_features() const { return show_features_; }

    void clear();
    bool load_sample(const DigitSample& sample);
    bool has_ink() const;
    const std::array<float, kPixelCount>& input() const { return input_; }
    const std::array<float, kPixelCount>& preview_input() const { return preview_input_; }

    std::function<void()> on_commit;

    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;

    void paint(xel::ui::PaintContext& ctx) const override;

private:
    struct Stroke
    {
        std::vector<glm::vec2> points;
        float radius = 0.01f;
    };

    xel::ui::Rect board_rect() const;
    void begin_stroke(glm::vec2 pos);
    void append_point(glm::vec2 pos);
    void commit_stroke();
    void rebuild_input();
    void paint_board(xel::ui::PaintContext& ctx, xel::ui::Rect board) const;
    void paint_previews(xel::ui::PaintContext& ctx) const;

    std::vector<Stroke> strokes_;
    Stroke active_;
    bool drawing_ = false;
    float brush_px_ = 18.0f;
    std::array<float, kPixelCount> preview_input_{};
    std::array<float, kPixelCount> input_{};
    bool has_external_ = false;
    bool show_features_ = true;
    const CnnOutput* output_ = nullptr;
};
} // namespace xdigit
