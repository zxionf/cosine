#include "scene.hpp"

#include "pages/pages.hpp"
#include "util.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace gdemo
{
namespace
{
const std::vector<Page>& registry()
{
    static const std::vector<Page> kPages{
        {.id = "shapes", .title = "基本图元", .build = &pages::build_shapes},
        {.id = "lines", .title = "线段与描边", .build = &pages::build_lines},
        {.id = "curves", .title = "曲线与细分", .build = &pages::build_curves},
        {.id = "text", .title = "文字", .build = &pages::build_text},
        {.id = "batching", .title = "批处理与裁剪", .hint = "[ ] 密度 4..24",
         .build = &pages::build_batching},
        {.id = "sdf", .title = "SDF 对照", .build = &pages::build_sdf},
        {.id = "gpu", .title = "GPU 图像资源", .hint = "滚轮可放大图集预览",
         .build = &pages::build_gpu_resources},
        {.id = "font", .title = "字体图集", .hint = "滚轮放大看覆盖率 · D 切换动态字号",
         .build = &pages::build_font_atlas},
    };
    return kPages;
}

void draw_guides(Canvas& c, const SceneOptions& options, glm::vec2 content)
{
    const glm::vec2 half = content * 0.5f;
    if (options.grid) {
        c.grid({-half.x, -half.y}, half, 100.0f, {0.32f, 0.36f, 0.44f, 0.22f});
        c.grid({-half.x, -half.y}, half, 500.0f, {0.44f, 0.50f, 0.60f, 0.34f});
    }
    if (options.axes) {
        c.line({-half.x, 0.0f}, {half.x, 0.0f}, 1.0f, {0.55f, 0.60f, 0.70f, 0.75f});
        c.line({0.0f, -half.y}, {0.0f, half.y}, 1.0f, {0.55f, 0.60f, 0.70f, 0.75f});
    }
}
} // namespace

const std::vector<Page>& page_list()
{
    return registry();
}

int page_index(std::string_view id)
{
    const auto& list = registry();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

const Page& page_at(int index)
{
    const auto& list = registry();
    const int clamped = std::clamp(index, 0, static_cast<int>(list.size()) - 1);
    return list[static_cast<std::size_t>(clamped)];
}

void draw_scene(PageContext& ctx)
{
    Canvas& canvas = ctx.canvas;
    const Page& page = page_at(ctx.options.page);

    canvas.screen_rect({0.0f, 0.0f}, canvas.viewport(), {0.07f, 0.08f, 0.10f, 1.0f});
    draw_guides(canvas, ctx.options, page.content);

    // 一帧只构建当前页，别的页既不构建也不进 DrawList。
    if (page.build != nullptr) page.build(ctx);
}

void draw_scene(Canvas& canvas, const SceneOptions& options, float time)
{
    PageContext ctx{canvas, options, {}, nullptr, time};
    draw_scene(ctx);
}

void draw_hud(Canvas& canvas, const SceneOptions& options, const HudInfo& info)
{
    const glm::vec2 vp = canvas.viewport();
    if (vp.x < 200.0f || vp.y < 120.0f) return;

    const auto& list = page_list();
    const Page& page = page_at(options.page);
    const int index = std::clamp(options.page, 0, static_cast<int>(list.size()) - 1);

    const std::string title = "graphics demo · " + std::to_string(index + 1) + "/" +
                              std::to_string(list.size()) + " · " + std::string{page.title};
    std::string controls = "1-" + std::to_string(list.size()) +
                           " / ← → 切页 · 滚轮缩放 · 左键拖动平移 · 0 适配 · +/- 缩放 · "
                           "G 网格 · H HUD · Esc 退出";
    if (!page.hint.empty()) {
        controls += " · ";
        controls += page.hint;
    }

    canvas.screen_rect({0.0f, 0.0f}, {vp.x, 58.0f}, {0.05f, 0.06f, 0.08f, 0.86f});
    canvas.screen_text({16.0f, 9.0f}, 18.0f, title, kInk);
    canvas.screen_text({16.0f, 33.0f}, 12.0f, controls, kMuted);

    char zoom_text[96];
    std::snprintf(zoom_text, sizeof(zoom_text), "zoom %.3fx",
                  static_cast<double>(canvas.camera().zoom));
    const float zoom_x = vp.x - 16.0f - canvas.text_width(zoom_text, 13.0f);
    canvas.screen_text({std::max(16.0f, zoom_x), 12.0f}, 13.0f, zoom_text, kYellow);

    char pan_text[96];
    std::snprintf(pan_text, sizeof(pan_text), "pan (%.0f, %.0f)",
                  static_cast<double>(canvas.camera().pan.x),
                  static_cast<double>(canvas.camera().pan.y));
    canvas.screen_text({std::max(16.0f, zoom_x), 32.0f}, 12.0f, pan_text, kMuted);

    canvas.screen_rect({0.0f, vp.y - 26.0f}, {vp.x, 26.0f}, {0.05f, 0.06f, 0.08f, 0.86f});
    char status[512];
    std::snprintf(status, sizeof(status),
                  "fps %.0f   frame %.2f ms   draw %u   verts %u   batches %u   ui_scale %.2f   "
                  "grid %s",
                  info.fps, info.frame_ms, info.draw_calls, info.vertices,
                  static_cast<unsigned>(canvas.batch_count()),
                  static_cast<double>(info.ui_scale), options.grid ? "on" : "off");
    canvas.screen_text({16.0f, vp.y - 21.0f}, 12.0f, status, kMuted);
}
} // namespace gdemo
