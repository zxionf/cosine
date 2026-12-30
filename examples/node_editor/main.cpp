// node_editor：Blender 风格的节点编辑器
//
// 图模型（graph.*）与画布（node_canvas.*）分离：模型是纯数据 + 求值 可直接写 CPU 测试；
// 画布只负责「世界坐标 ↔ 视图坐标」的绘制与交互。
//
// 交互：左键拖节点 / 拖插口连线（从有连线的输入口拖出 = 摘下来重接）/ 拖空白框选
//       中键平移 / 滚轮以光标为锚点缩放 / 右键弹菜单加节点 / Delete 删除 / F 框全
// 求值：Checker / Gradient 按 uv 生成颜色 混合后送进 Preview 节点画出 16×16 预览板
//
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出

#include "menu.hpp"
#include "platform/png_writer.hpp"
#include "node_canvas.hpp"

#include "backend/render_backend.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/widgets/composites/context_menu.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
// 初始图：渐变 + 颜色 → 混合（系数来自数值节点）→ 预览
void build_starter_graph(xnode::Graph& graph)
{
    const int gradient = graph.add(xnode::NodeKind::Gradient, {30.0f, 60.0f});
    const int rgb = graph.add(xnode::NodeKind::Rgb, {30.0f, 180.0f});
    const int value = graph.add(xnode::NodeKind::Value, {30.0f, 310.0f});
    const int mix = graph.add(xnode::NodeKind::Mix, {260.0f, 150.0f});
    const int preview = graph.add(xnode::NodeKind::Preview, {480.0f, 150.0f});

    graph.connect(gradient, 0, mix, 0);
    graph.connect(rgb, 0, mix, 1);
    graph.connect(value, 0, mix, 2);
    graph.connect(mix, 0, preview, 0);

    if (xnode::Node* node = graph.find(rgb)) node->color = {0.20f, 0.42f, 0.95f, 1.0f};
    if (xnode::Node* node = graph.find(value)) node->value = 0.35f;
}
} // namespace

int main()
{
    xel::Application::Options options;
    options.width = 1200;
    options.height = 780;
    options.title = "cosine node editor";

    xel::Application app{options};

    xnode::Graph graph;
    build_starter_graph(graph);

    auto canvas = std::make_unique<xnode::NodeCanvas>(graph);
    auto* canvas_ptr = canvas.get();
    // 顶层同时声明 fill_x / fill_y 的控件会铺满整个窗口
    canvas->set_fill(true, true);
    app.ui().root().add(std::move(canvas));

    // 右键菜单：菜单项由 menu.hpp 组装 画布只上报「在哪儿右键 + 命中谁」
    auto* menu = xel::ui::ContextMenu::attach(app.ui().root(), app.ui().uisys());
    xnode::install_graph_menu(*canvas_ptr, *menu);

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    bool exported = false;
    bool framed = false;

    app.run([&](float /*dt*/) {
        // 首次布局完成后把初始图框进视口（此时控件才有尺寸）
        if (!framed && canvas_ptr->width() > 1.0f) {
            canvas_ptr->frame_all();
            framed = true;
        }
        if (!export_path.empty() && !exported && framed) {
            exported = true;
            // 导出用固定尺寸离屏重画一遍画布
            const float width = 1280.0f;
            const float height = 800.0f;
            const auto pixels = app.renderer().capture(app.ui().root(), static_cast<std::uint32_t>(width),
                                                       static_cast<std::uint32_t>(height));
            if (xel::backend::write_png(export_path, static_cast<std::uint32_t>(width),
                                       static_cast<std::uint32_t>(height), pixels)) {
                std::printf("exported %s\n", export_path.c_str());
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    return 0;
}
