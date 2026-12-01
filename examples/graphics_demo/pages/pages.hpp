// 各页的内容构建函数声明；新增一页 = 加一个 .cpp + 在这里声明 + 在 scene.cpp 注册。

#pragma once

#include "scene.hpp"

namespace gdemo::pages
{
void build_shapes(PageContext& ctx);
void build_lines(PageContext& ctx);
void build_curves(PageContext& ctx);
void build_text(PageContext& ctx);
void build_batching(PageContext& ctx);
void build_sdf(PageContext& ctx);
void build_gpu_resources(PageContext& ctx);
void build_font_atlas(PageContext& ctx);
} // namespace gdemo::pages
