#include "ui/system/environment.hpp"

namespace xel::ui
{
Environment& environment()
{
    static Environment value;
    return value;
}

graphics::FontAtlas* set_default_font_atlas(graphics::FontAtlas* atlas)
{
    graphics::FontAtlas* previous = environment().font_atlas;
    environment().font_atlas = atlas;
    return previous;
}
} // namespace xel::ui
