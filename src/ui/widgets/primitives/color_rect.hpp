#pragma once

#include "ui/node.hpp"
#include "graphics/shapes/rectangle.hpp"

namespace xel::ui
{
class ColorRect : public Node
{
public:
    ColorRect(glm::vec2 pos, glm::vec2 size, glm::vec4 color)
    {
        set_pos(pos);
        set_size(size);
        set_preferred_size(size);
        color_ = color;
    }

    ColorRect(float x, float y, float width, float height, glm::vec4 color)
    {
        set_pos(x, y);
        set_size(width, height);
        set_preferred_size({width, height});
        color_ = color;
    }

    void set_color(glm::vec4 color) { color_ = color; }
    glm::vec4 color() const { return color_; }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        graphics::Rectangle rectangle(x(), y(), width(), height(), color_);
        rectangle.append_to(list);
    }

private:
    glm::vec4 color_;
};
} // namespace xel::ui