// 字体图集页：把后端真正采样的那张字形贴图摊开看。
//
// 图集随用随长（按整数像素字号栅格化后追加），所以这页的数字是实时的。

#include "pages.hpp"

#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"
#include "core/utf8.hpp"
#include "util.hpp"

#include <cstdio>
#include <string>
#include <string_view>

namespace gdemo::pages
{
namespace
{
constexpr uint32_t kAtlasSlot = static_cast<uint32_t>(graphics::TextureSlot::Texture);

void card(Canvas& c, glm::vec2 origin, glm::vec2 size, std::string_view title,
          std::string_view note)
{
    c.rect(origin, size, {0.09f, 0.10f, 0.13f, 1.0f});
    c.outline(origin, size, 1.0f, {0.22f, 0.24f, 0.30f, 1.0f});
    c.text({origin.x + 14.0f, origin.y + 10.0f}, 14.0f, title, kInk);
    if (!note.empty()) c.text({origin.x + 14.0f, origin.y + 30.0f}, 13.0f, note, kMuted);
}

// 一帧内共用一份快照，否则页内新栅格的字形会让同一页的数字对不上。
struct AtlasStats
{
    int glyphs = 0;
    int missing = 0;
    int used_percent = 0;
    uint64_t revision = 0;

    static AtlasStats of(const graphics::FontAtlas& atlas)
    {
        return AtlasStats{static_cast<int>(atlas.glyph_count()),
                          static_cast<int>(atlas.missing_count()),
                          static_cast<int>(atlas.used_ratio() * 100.0f + 0.5f), atlas.revision()};
    }
};

void info_row(Canvas& c, float& y, const char* label, const std::string& value, glm::vec4 color)
{
    c.text({-780.0f, y}, 13.0f, label, kMuted);
    c.text({-560.0f, y}, 14.0f, value, color);
    y += 28.0f;
}

void draw_info(Canvas& c, const graphics::FontAtlas& atlas, const AtlasStats& stats, float& y)
{
    const auto& metrics = atlas.metrics();
    info_row(c, y, "图集尺寸",
             std::to_string(atlas.width()) + " × " + std::to_string(atlas.height()) + " · " +
                 format_bytes(static_cast<uint64_t>(atlas.width()) * atlas.height() * 4),
             kInk);
    info_row(c, y, "基准字号",
             std::to_string(atlas.base_pixel_size()) +
                 (atlas.dynamic_sizes() ? " px（每档字号分别栅格化）"
                                        : " px（所有字号都用它，放大时就近采样）"),
             kInk);
    info_row(c, y, "动态字号",
             atlas.dynamic_sizes() ? "开 · D 键关闭后图集不再增长"
                                   : "关 · D 键开启后重新按字号栅格化",
             atlas.dynamic_sizes() ? kGreen : kOrange);
    info_row(c, y, "字形数 / 缺字",
             std::to_string(stats.glyphs) + " 个 · 缺 " + std::to_string(stats.missing), kInk);
    info_row(c, y, "已用高度", std::to_string(stats.used_percent) + "%（新字形只往下方追加）",
             kCyan);
    info_row(c, y, "采样",
             std::string{atlas.smooth() ? "线性" : "最近邻"} + " · RGB = A = 覆盖率（预乘）",
             kInk);
    info_row(c, y, "pixel_ratio",
             format_ratio(atlas.pixel_ratio()) + "（栅格化 = 字号 × 该比例）", kInk);
    info_row(c, y, "ascent / descent",
             format_ratio(metrics.ascent_ratio) + " / " + format_ratio(metrics.descent_ratio) +
                 " em",
             kInk);
    info_row(c, y, "line height", format_ratio(metrics.line_height_ratio) + " em", kInk);
    info_row(c, y, "revision", std::to_string(stats.revision) + "（每追加一个字形 +1）", kMuted);
}

// 行框 = line height，黄线 = 基线。
void draw_metrics_diagram(Canvas& c, const graphics::FontAtlas& atlas, glm::vec2 origin,
                          float size)
{
    const auto& metrics = atlas.metrics();
    const float ascent = metrics.ascent_ratio * size;
    const float descent = metrics.descent_ratio * size;
    const float line = std::max(metrics.line_height_ratio * size, 1.0f);
    const float width = 420.0f;

    // 上半（ascent）与下半（descent）用不同底色，行框边界就是布局给的高度。
    c.rect(origin, {width, line}, {0.10f, 0.11f, 0.14f, 1.0f});
    const float baseline = origin.y + ascent;
    if (descent < 0.0f) {
        c.rect({origin.x, baseline}, {width, origin.y + line - baseline},
               {0.36f, 0.62f, 1.0f, 0.14f});
    }
    c.outline(origin, {width, line}, 1.0f, kMuted);
    c.line({origin.x, baseline}, {origin.x + width, baseline}, 1.0f, kYellow);

    // 按布局的方式画文本：pen 在行框左上角，基线由 ascent 推出来。
    c.text({origin.x + 10.0f, origin.y}, size, "XEL 字体图集 Ag", kInk);

    c.text({origin.x + width + 12.0f, origin.y}, 12.0f,
           "ascent " + format_ratio(metrics.ascent_ratio) + " em", kGreen);
    c.text({origin.x + width + 12.0f, origin.y + 22.0f}, 12.0f, "基线（baseline）", kYellow);
    c.text({origin.x + width + 12.0f, origin.y + 44.0f}, 12.0f,
           "descent " + format_ratio(-metrics.descent_ratio) + " em", kBlue);

    c.text({origin.x, origin.y + line + 12.0f}, 13.0f,
           "字号 " + std::to_string(static_cast<int>(size)) + "px → 行框 " + format_ratio(line) +
               "px，基线在顶部往下 " + format_ratio(ascent) + "px",
           kMuted);
    c.text({origin.x, origin.y + line + 34.0f}, 13.0f,
           "两者都来自字体度量，布局用它给行高，不靠魔法数字", kMuted);
}

void draw_atlas_card(Canvas& c, const graphics::FontAtlas& atlas, const AtlasStats& stats,
                     glm::vec2 origin)
{
    const glm::vec2 size{400.0f, 400.0f};
    card(c, origin, size, "整张图集（纹理槽 1）",
         std::to_string(atlas.width()) + "×" + std::to_string(atlas.height()) + " · 线性采样");

    const glm::vec2 box{origin.x + 50.0f, origin.y + 56.0f};
    const glm::vec2 box_size{300.0f, 300.0f};
    c.rect(box, box_size, kBackdrop);
    c.image(box, box_size, kAtlasSlot);
    c.outline(box, box_size, 1.0f, kMuted);

    const float ratio = static_cast<float>(stats.used_percent) / 100.0f;
    c.rect({origin.x + 20.0f, origin.y + 364.0f}, {360.0f, 12.0f}, {0.16f, 0.17f, 0.21f, 1.0f});
    c.rect({origin.x + 20.0f, origin.y + 364.0f}, {360.0f * ratio, 12.0f}, kCyan);
    c.text({origin.x + 20.0f, origin.y + 380.0f}, 12.0f,
           "已用 " + std::to_string(stats.used_percent) +
               "%：字形按行追加，满了才会放弃（表现为缺字）",
           kMuted);
}

// 左上角 64×64 texel：白色 texel + 前几个 ASCII 字形。
void draw_crop_card(Canvas& c, const graphics::FontAtlas& atlas, glm::vec2 origin)
{
    card(c, origin, {400.0f, 400.0f}, "左上角 64 × 64 texel（放大 4.5×）",
         "第一格是纯白 texel，之后从 (1,1) 开始排字形");

    if (!atlas.valid()) {
        c.text({origin.x + 24.0f, origin.y + 70.0f}, 14.0f, "图集未加载", kMuted);
        return;
    }

    const float crop = 64.0f;
    const glm::vec2 uv1{crop / static_cast<float>(atlas.width()),
                        crop / static_cast<float>(atlas.height())};
    const glm::vec2 box{origin.x + 56.0f, origin.y + 56.0f};
    const glm::vec2 box_size{288.0f, 288.0f};
    c.rect(box, box_size, kBackdrop);
    c.image(box, box_size, kAtlasSlot, {0.0f, 0.0f}, uv1);
    c.outline(box, box_size, 1.0f, kMuted);

    c.text({origin.x + 20.0f, origin.y + 352.0f}, 12.0f,
           "同一张纹理、只改 UV：字形 quad 就是把对应 texel 矩形贴到屏幕上", kMuted);
    c.text({origin.x + 20.0f, origin.y + 372.0f}, 12.0f,
           "放大看你就能看到灰度覆盖率（不是几何抗锯齿）", kMuted);
}

std::string glyph_line(char32_t codepoint, const graphics::FontAtlas::Glyph& glyph)
{
    return graphics::utf8_encode(codepoint) + " · adv " + format_ratio(glyph.advance_ratio);
}

// 单个字形放大：UV 直接来自 FontAtlas::glyph()。
void draw_glyph_card(Canvas& c, const graphics::FontAtlas& atlas, glm::vec2 origin)
{
    card(c, origin, {400.0f, 310.0f}, "单个字形（UV 直接取自图集记录）",
         "quad 顶点色 × 覆盖率 = 最终像素；所以同一份数据可以染成任意颜色");

    const char32_t sample[3] = {U'X', U'字', U'0'};
    const glm::vec4 tints[3] = {kInk, kYellow, kCyan};
    for (int i = 0; i < 3; ++i) {
        const glm::vec2 box{origin.x + 26.0f + static_cast<float>(i) * 122.0f, origin.y + 58.0f};
        const glm::vec2 box_size{106.0f, 106.0f};
        c.rect(box, box_size, kBackdrop);
        c.outline(box, box_size, 1.0f, kMuted);

        const auto* glyph = atlas.glyph(sample[i]);
        if (glyph == nullptr) {
            c.text({box.x + 10.0f, box.y + 40.0f}, 12.0f, "缺字", kMuted);
            continue;
        }
        c.image(box, box_size, kAtlasSlot, {glyph->u0, glyph->v0}, {glyph->u1, glyph->v1},
                tints[i]);
        c.text({box.x, box.y + 114.0f}, 12.0f, glyph_line(sample[i], *glyph), kMuted);
        c.text({box.x, box.y + 132.0f}, 12.0f,
               format_ratio(glyph->width_ratio) + "×" + format_ratio(glyph->height_ratio) + " em",
               kMuted);
    }

    c.text({origin.x + 20.0f, origin.y + 226.0f}, 12.0f,
           "bearing 把字形从 pen 位置推开，advance 决定下一个字的 pen；", kMuted);
    c.text({origin.x + 20.0f, origin.y + 246.0f}, 12.0f,
           "所以 X 的 UV 矩形与 字 的 UV 矩形大小不同，quad 也就不同。", kMuted);
    c.text({origin.x + 20.0f, origin.y + 274.0f}, 12.0f,
           "三个字形都用同一张纹理，不需要额外绑定。", kCyan);
}

void draw_takeaways(Canvas& c, const AtlasStats& stats)
{
    const glm::vec2 origin{-780.0f, 316.0f};
    card(c, origin, {1580.0f, 196.0f}, "几个要点", "");

    const std::string lines[4]{
        "字形只有一种：带 UV 的四边形。图集存的是覆盖率（RGB = A），颜色来自顶点色，所以同一字形能染任意色。",
        "字号变化 = 换一份栅格：glyph_pixel_size(size) = round(size × pixel_ratio)，不同像素尺寸是图集里不同的记录。",
        "图集只增不减：新字形从下一个空位往下追加；满了就变成缺字，不会换一张纹理。",
        "预览与文字同槽（纹理槽 1），所以这整页的文字、放大图、裁切图仍合成在同一批里，不增加 draw call。",
    };

    float y = origin.y + 44.0f;
    for (const auto& line : lines) {
        c.text({origin.x + 16.0f, y}, 14.0f, line, kMuted);
        y += 32.0f;
    }

    c.text({origin.x + 16.0f, origin.y + 172.0f}, 13.0f,
           "当前：字形 " + std::to_string(stats.glyphs) + " 个 · 缺字 " +
               std::to_string(stats.missing) + " · 已用高度 " +
               std::to_string(stats.used_percent) + "% · revision " +
               std::to_string(stats.revision),
           kCyan);
}

void draw_texel_card(Canvas& c, const graphics::FontAtlas& atlas, const AtlasStats& stats,
                     glm::vec2 origin)
{
    card(c, origin, {400.0f, 310.0f}, "白色 texel 与它的邻居",
         "左上角 10×10 texel：黄框是那个纯白像素，右边紧挨着第一个字形");

    const glm::vec2 box{origin.x + 26.0f, origin.y + 60.0f};
    const glm::vec2 box_size{120.0f, 120.0f};
    const float texels = 10.0f;
    c.rect(box, box_size, kBackdrop);
    if (atlas.valid()) {
        c.image(box, box_size, kAtlasSlot, {0.0f, 0.0f},
                {texels / static_cast<float>(atlas.width()),
                 texels / static_cast<float>(atlas.height())});
        const float cell = box_size.x / texels;
        c.outline(box, {cell, cell}, 1.0f, kYellow);
    }
    c.outline(box, box_size, 1.0f, kMuted);

    char uv_text[96];
    std::snprintf(uv_text, sizeof(uv_text), "white_uv = (%.4f, %.4f)",
                  static_cast<double>(atlas.white_uv().x),
                  static_cast<double>(atlas.white_uv().y));
    c.text({box.x + box_size.x + 16.0f, box.y + 2.0f}, 12.0f, uv_text, kMuted);
    c.text({box.x + box_size.x + 16.0f, box.y + 24.0f}, 12.0f, "它落在第 1 个 texel 的", kMuted);
    c.text({box.x + box_size.x + 16.0f, box.y + 44.0f}, 12.0f, "中心，而不是边界：", kMuted);
    c.text({box.x + box_size.x + 16.0f, box.y + 64.0f}, 12.0f, "双线性会把邻居渗进来。", kMuted);

    c.text({origin.x + 20.0f, origin.y + 190.0f}, 12.0f,
           "但纯色图元实际绑的是槽 0 的 1×1 白，不用这张图集：", kMuted);
    c.text({origin.x + 20.0f, origin.y + 210.0f}, 12.0f,
           "Canvas::rect 传的 uv 恒为 white_uv，颜色全来自顶点色。", kMuted);
    c.text({origin.x + 20.0f, origin.y + 240.0f}, 12.0f,
           "字形数 " + std::to_string(stats.glyphs) + " · 缺字 " +
               std::to_string(stats.missing) + " · 已用 " +
               std::to_string(stats.used_percent) + "%",
           kCyan);
    c.text({origin.x + 20.0f, origin.y + 268.0f}, 12.0f,
           "图集里的白像素只留给字形自己的合成使用。", kMuted);
}

void draw_sample(Canvas& c, const graphics::FontAtlas& atlas, float y)
{
    const char* const text = "XEL 字体图集 Ag0123";
    const float size = 30.0f;
    const float width = c.text_width(text, size);
    const float height = atlas.valid() ? atlas.line_height(size) : size;

    c.rect({-780.0f, y}, {width, height}, {0.11f, 0.13f, 0.18f, 1.0f});
    c.outline({-780.0f, y}, {width, height}, 1.0f, kBlue);
    c.text({-780.0f, y}, size, text, kInk);

    c.text({-780.0f, y + height + 8.0f}, 13.0f,
           "measure() = " + format_ratio(width) + " × " + format_ratio(height) +
               "px（行高来自 metrics，宽度是 advance 累加）",
           kMuted);
}

// 同一段文字的三个字号：图集里是三份记录。
void draw_size_ladder(Canvas& c, const graphics::FontAtlas& atlas, float y)
{
    c.text({-780.0f, y}, 14.0f, "同一段文字的不同字号 = 图集里的不同记录（按量化像素尺寸缓存）", kMuted);
    y += 26.0f;

    const char* const text = "Ag 字体 0123";
    const float sizes[3] = {16.0f, 24.0f, 34.0f};
    for (const float size : sizes) {
        const float width = c.text_width(text, size);
        c.text({-780.0f, y}, size, text, kInk);
        const int pixel_size = atlas.glyph_pixel_size(size);
        c.text({-764.0f + width + 16.0f, y + size * 0.25f}, 12.0f,
               "字号 " + std::to_string(static_cast<int>(size)) + " → 栅格 " +
                   std::to_string(pixel_size) + "px · 宽 " + format_ratio(width) + "px",
               kMuted);
        y += atlas.valid() ? atlas.line_height(size) + 6.0f : size + 10.0f;
    }
}
} // namespace

void build_font_atlas(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    c.text({-780.0f, -500.0f}, 22.0f, "字体图集：这张贴图就是全部文字的来源", kInk);
    c.text({-780.0f, -462.0f}, 14.0f,
           "字形按需栅格化进同一张图集，文字 quad 只是带 UV 的四边形；下面是它的实时状态与内容",
           kMuted);

    const graphics::FontAtlas* atlas = ctx.atlas;
    if (atlas == nullptr) {
        card(c, {-780.0f, -420.0f}, {1560.0f, 240.0f}, "没有字体图集",
             "这个上下文（离屏工具 / 单测）没注入图集，整页只能画底板");
        c.text({-760.0f, -320.0f}, 16.0f, "真实运行时会拿到 Renderer 的字体图集", kMuted);
        return;
    }

    // 页内的文字会往图集里新栅格字形，所以先取快照，否则同一页上的数字对不上。
    const AtlasStats stats = AtlasStats::of(*atlas);

    draw_sample(c, *atlas, -140.0f);
    draw_metrics_diagram(c, *atlas, {-780.0f, 10.0f}, 34.0f);
    draw_size_ladder(c, *atlas, 120.0f);

    draw_atlas_card(c, *atlas, stats, {-60.0f, -430.0f});
    draw_crop_card(c, *atlas, {380.0f, -430.0f});
    draw_glyph_card(c, *atlas, {-60.0f, -10.0f});
    draw_texel_card(c, *atlas, stats, {380.0f, -10.0f});

    float y = -420.0f;
    draw_info(c, *atlas, stats, y);
    draw_takeaways(c, stats);
}
} // namespace gdemo::pages
