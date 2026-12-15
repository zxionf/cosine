// 图标：MTSDF 图集（tools/mtsdf_gen 烘焙）在不同目标尺寸下的表现
#include "sections/sections.hpp"

#include "ui/widgets/primitives/icon.hpp"
#include "ui/widgets/primitives/label.hpp"

#include <cstdio>

#include <memory>
#include <string>
#include <vector>

namespace demo::sections
{
namespace
{
// 图集里烘焙的全部图标名（与 tools/mtsdf_gen 的 kIcons 一致）
const char* const kIconNames[] = {"rounded_rect", "circle", "play", "chevron",
                                 "arrow", "plus", "gear", "oilk"};
constexpr float kSizes[] = {16.0f, 24.0f, 32.0f, 48.0f, 64.0f};

ui::Icon* add_icon(ui::Node& parent, Demo& demo, const std::string& name, float size,
                   glm::vec4 color)
{
    auto icon = std::make_unique<ui::Icon>(&demo.sdf_atlas(), demo.sdf_texture(), name, size);
    icon->set_color(color);
    auto* ref = icon.get();
    parent.add(std::move(icon));
    return ref;
}
} // namespace

void build_icons(Demo& demo, ui::Vbox& column)
{
    auto& atlas = demo.sdf_atlas();

    auto& intro = group(column, "MTSDF 图集");
    hint(intro,
         "每个图标是图集里的一个 cell（RGB = MSDF 三通道，A = 真 SDF）。"
         "渲染时按 median(RGB) 重建距离，用 fwidth 把边缘收成 1 物理像素，"
         "所以同一份 96px cell 在 16~64px 都清晰 —— 这是位图缩放做不到的。");
    char summary[256];
    std::snprintf(summary, sizeof(summary),
                  "atlas %dx%d · cell %dpx · px_range %.1f · %d 个图标 · 纹理句柄 0x%x%s",
                  atlas.width(), atlas.height(), atlas.cell(),
                  static_cast<double>(atlas.px_range()), atlas.icon_count(), demo.sdf_texture(),
                  atlas.valid() ? "" : "（未加载：显示占位）");
    hint(intro, summary);

    // 1) 描边与发光：MTSDF 的 A 通道（真 SDF）在这里才真正用上
    auto& bordered = group(column, "描边与发光（MTSDF 的 A 通道）");
    hint(bordered,
         "MSDF 的 RGB 保尖角，A 通道存真 SDF 供像素级外扩：所以描边宽度与目标尺寸无关，"
         "16px 和 64px 下都是「向外 2 个像素」。");

    // 单色加粗：本体直接外扩
    auto& thick_row = row(bordered, 16.0f);
    for (const float outline : {0.0f, 1.0f, 2.0f, 3.0f}) {
        auto icon = std::make_unique<ui::Icon>(&atlas, demo.sdf_texture(), "circle", 40.0f);
        icon->set_color(thick_row.ui_theme().text);
        icon->set_outline(outline);
        thick_row.add(std::move(icon));
    }
    hint(bordered, "单色加粗：outline = 0 / 1 / 2 / 3 像素。");

    // 双色描边：先画外扩后的描边色 再画本体
    auto& two_tone_row = row(bordered, 16.0f);
    for (const float outline : {1.0f, 2.0f, 3.0f}) {
        auto icon = std::make_unique<ui::Icon>(&atlas, demo.sdf_texture(), "plus", 40.0f);
        icon->set_color({0.36f, 0.62f, 1.00f, 1.0f});
        icon->set_outline_color({0.98f, 0.84f, 0.36f, 1.0f});
        icon->set_outline(outline);
        two_tone_row.add(std::move(icon));
    }
    hint(bordered, "双色描边：蓝底 + 黄边，outline = 1 / 2 / 3 像素。");

    // 同一图标三档尺寸下的描边：宽度不随尺寸缩放（像素单位）
    auto& scale_row = row(bordered, 16.0f);
    for (const float size : {16.0f, 32.0f, 64.0f}) {
        auto icon = std::make_unique<ui::Icon>(&atlas, demo.sdf_texture(), "chevron", size);
        icon->set_color({0.16f, 0.45f, 0.30f, 1.0f});
        icon->set_outline_color({0.55f, 0.95f, 0.70f, 1.0f});
        icon->set_outline(2.0f);
        scale_row.add(std::move(icon));
    }
    hint(bordered,
         "同样 2px 描边在 16 / 32 / 64px 下的表现 —— 描边是像素量，不是图集像素比例。");

    // 2) 尺寸阶梯：把「分辨率无关」直接摆出来
    auto& ladder = group(column, "同一图标 × 5 种目标尺寸");
    hint(ladder, "16 / 24 / 32 / 48 / 64px。字形位图在这个跨度内会糊，SDF 不会。");
    for (const char* name : kIconNames) {
        auto& line = row(ladder, 16.0f);
        auto caption = std::make_unique<ui::Label>(name, 12.0f);
        caption->set_min_size({110.0f, 0.0f});
        line.add(std::move(caption));
        for (const float size : kSizes) {
            add_icon(line, demo, name, size, line.ui_theme().text);
        }
    }

    // 3) 颜色与语义：图标颜色只取顶点色 同一个 cell 可以染成任意颜色
    auto& tinted = group(column, "染色：同一 cell × 不同颜色");
    hint(tinted, "MTSDF 的覆盖率乘在顶点色上，所以图标没有「固有色」的限制。");
    auto& tint_row = row(tinted, 12.0f);
    const glm::vec4 palette[] = {
        glm::vec4{0.36f, 0.62f, 1.00f, 1.0f},
        glm::vec4{0.36f, 0.84f, 0.58f, 1.0f},
        glm::vec4{1.00f, 0.62f, 0.30f, 1.0f},
        glm::vec4{0.95f, 0.40f, 0.66f, 1.0f},
        glm::vec4{0.62f, 0.48f, 1.00f, 1.0f},
    };
    for (const auto& color : palette) {
        add_icon(tint_row, demo, "gear", 40.0f, color);
    }
    hint(tinted, "半透明也成立：覆盖率 × 顶点 alpha，预乘后不会出现亮边。");
    auto& alpha_row = row(tinted, 12.0f);
    for (int i = 0; i < 4; ++i) {
        const float alpha = 0.25f + static_cast<float>(i) * 0.25f;
        add_icon(alpha_row, demo, "play", 40.0f, {0.88f, 0.90f, 0.94f, alpha});
    }

    // 4) 组合：图标 + 文字 就是按钮内部最常见的形态
    auto& composed = group(column, "组合：图标 + 文字");
    hint(composed, "图标不参与命中与焦点（hit_testable=false），点击交给宿主控件。");
    auto& combo = row(composed, 8.0f);
    add_icon(combo, demo, "play", 20.0f, combo.ui_theme().text);
    auto label = std::make_unique<ui::Label>("Play", 14.0f);
    combo.add(std::move(label));
    gap(composed, 6.0f);
    auto& combo2 = row(composed, 8.0f);
    add_icon(combo2, demo, "arrow", 20.0f, combo2.ui_theme().text);
    combo2.add(std::make_unique<ui::Label>("Next", 14.0f));

    // 5) 降级：图集未加载 / 名字不存在时画占位方块
    auto& fallback = group(column, "降级路径");
    hint(fallback,
         "图集缺失、槽未上传或名字拼错时画描边方块 —— UI 不会崩，也不会出错位的黑块。");
    auto& bad = row(fallback, 12.0f);
    add_icon(bad, demo, "no_such_icon", 32.0f, bad.ui_theme().text);
    hint(fallback, "上面这个方块就是「名字不存在」时的样子。");
}
} // namespace demo::sections
