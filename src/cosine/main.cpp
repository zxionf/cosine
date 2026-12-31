// cosine 编辑器入口（M6.4a 骨架）
// 只做装配：Application + Editor + 主循环；所有界面逻辑在 src/cosine/editor.*

#include "app/editor.hpp"
#include "xel/version.hpp"
#include "xel_application.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    // --version：打包与冒烟脚本的存活校验（窗口/Vulkan 都不初始化）
    for (int i = 1; i < argc; ++i) {
        if (std::string_view{argv[i]} == "--version") {
            std::cout << xel::kProjectName << " " << xel::version_string() << '\n';
            return 0;
        }
    }

    try {
        xel::Application app{{1280, 840, "cosine"}};

        // Editor 在 Application 之后构造 保证 root/uisys 已就绪；
        // 析构顺序相反 Editor 先销毁
        xel::editor::Editor editor{app.ui().root(), app.ui().uisys(), app.gfx()};
        editor.set_quit_callback([&app] { app.request_quit(); });
        app.set_auto_redraw(false);
        editor.set_redraw_callback([&app] { app.request_redraw(); });
        // 关窗拦截：未保存时先弹确认（返回 false 则取消关闭）
        app.set_close_handler([&editor] { return editor.request_close(); });

        // 离屏导出：完成一次布局后渲染到 PNG 并退出
        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            constexpr std::uint32_t kExportW = 1280;
            constexpr std::uint32_t kExportH = 840;

            // 不依赖窗口尺寸：导出尺寸固定 与窗口 DPI 无关
            auto& root = app.ui().root();
            root.set_size({static_cast<float>(kExportW), static_cast<float>(kExportH)});
            root.mark_layout_dirty();

            // 先定型一轮几何：Editor::tick 里的调试面板读的是当前布局结果
            // 不先 layout 的话首帧会显示构造期的坐标
            root.layout();
            root.clear_layout_dirty();

            editor.tick(1.0f / 60.0f);

            // 可选：先推进 N 秒再导出 用于验证 Player 驱动预览
            if (const char* seconds = std::getenv("COSINE_EXPORT_TIME")) {
                const int steps = static_cast<int>(std::atof(seconds) * 60.0f);
                for (int i = 0; i < steps; ++i) editor.tick(1.0f / 60.0f);
            }

            const bool ok = app.save_png(png, kExportW, kExportH);
            std::cout << (ok ? "exported " : "export failed ") << png << '\n';
            return ok ? 0 : 1;
        }

        return app.run([&](float dt) { editor.tick(dt); });
    } catch (const std::exception& error) {
        std::cerr << "fatal: " << error.what() << '\n';
        return 1;
    }
}
