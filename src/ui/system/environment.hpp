#pragma once

#include "graphics/text/font_atlas.hpp"
#include "ui/style/theme.hpp"

namespace xel::ui
{
// 环境：没有 UIContext 时的唯一回退来源（单元测试、离屏工具、构造期探针）。
//
// 为什么需要它：控件在 measure/paint 里要主题与字体图集，而这两样都由 context 提供；
// 但测试经常只 new 一个控件、不给 root。以前有**两个独立的全局**（ui 的静态主题 +
// graphics 里的 active_font_atlas 指针）各自回退，谁在什么时候设的都不清楚。
// 现在收敛成一个显式的 Environment：graphics 不再藏全局，回退只有一个入口。
//
// 生命周期：不拥有任何资源。调用方负责在 atlas 消失前清掉（传 nullptr）。
struct Environment
{
    const Theme* theme = nullptr;                // nullptr → Theme::dark()
    graphics::FontAtlas* font_atlas = nullptr;   // nullptr → 文本不画（与旧行为一致）
};

Environment& environment();

// 设置默认字体图集，返回旧值（便于 RAII 恢复）。
graphics::FontAtlas* set_default_font_atlas(graphics::FontAtlas* atlas);
} // namespace xel::ui
