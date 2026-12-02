// 场景层：页注册表、当前页绘制、屏幕空间 HUD。
//
// 扩展一个页只需要三步：
//   1. 在 pages/ 下实现 build_xxx(PageContext&)；
//   2. 在 pages/pages.hpp 里声明它；
//   3. 在 scene.cpp 的 registry() 里加一条 Page。
// 界面外壳（demo.cpp）、画布、相机都不用改。

#pragma once

#include "canvas.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/texture_resource.hpp"

#include <span>
#include <string_view>
#include <vector>

namespace gdemo
{
// 一页的世界内容包围盒（以原点为中心），相机 fit 与网格都用它。
inline constexpr glm::vec2 kContentSize{1680.0f, 1040.0f};

struct SceneOptions
{
    int page = 0;
    int density = 8; // batching 页的网格边长，4..24
    bool grid = true;
    bool axes = true;
};

// HUD 显示的运行时信息，全部来自渲染器 / 应用，不由场景自算。
struct HudInfo
{
    double fps = 0.0;
    double frame_ms = 0.0;
    unsigned draw_calls = 0;
    unsigned vertices = 0;
    float ui_scale = 1.0f;
};

// 一帧里页能读到的东西：画布 + 开关 + 后端当前持有的图像资源 + 字体图集 + 时间。
struct PageContext
{
    Canvas& canvas;
    const SceneOptions& options;
    std::span<const graphics::TextureResource> textures{};
    const graphics::FontAtlas* atlas = nullptr;
    float time = 0.0f;
};

using PageBuildFn = void (*)(PageContext& ctx);

struct Page
{
    std::string_view id;
    std::string_view title;
    std::string_view hint;            // 该页专属操作提示，可为空
    glm::vec2 content = kContentSize; // 世界内容包围盒
    PageBuildFn build = nullptr;
};

const std::vector<Page>& page_list();

// 按 id 查页下标；找不到返回 -1。
int page_index(std::string_view id);

// 取当前页，下标越界时夹到边界（场景永远有一页可画）。
const Page& page_at(int index);

// 一帧只提交当前页：背景 + 网格/坐标轴 + 选中页内容。
void draw_scene(PageContext& ctx);
// 没有后端资源可读时的便捷入口（测试 / 离屏工具）。
void draw_scene(Canvas& canvas, const SceneOptions& options, float time);

void draw_hud(Canvas& canvas, const SceneOptions& options, const HudInfo& info);
} // namespace gdemo
