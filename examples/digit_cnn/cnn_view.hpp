#pragma once

#include "cnn_model.hpp"

#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"

namespace xdigit
{
class PredictionView final : public xel::ui::Node
{
public:
    explicit PredictionView(float height = 122.0f);
    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Custom; }
    void set_output(const CnnOutput* output) { output_ = output; }
    glm::vec2 measure(glm::vec2 constraints) override;
    void paint(xel::ui::PaintContext& ctx) const override;

private:
    const CnnOutput* output_ = nullptr;
    float height_ = 122.0f;
};

class ProbabilityView final : public xel::ui::Node
{
public:
    explicit ProbabilityView(float height = 184.0f);
    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Custom; }
    void set_output(const CnnOutput* output) { output_ = output; }
    glm::vec2 measure(glm::vec2 constraints) override;
    void paint(xel::ui::PaintContext& ctx) const override;

private:
    const CnnOutput* output_ = nullptr;
    float height_ = 184.0f;
};
} // namespace xdigit
