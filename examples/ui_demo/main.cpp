// XEL UI Demo 入口
//
// 只做装配：Application + demo::create() + app.run()
// 所有展示内容在 sections/ 下 外壳与注册表在 demo.{hpp,cpp}

#include "demo.hpp"

#include "xel_application.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>

int main()
{
    try {
        xel::Application app{{1360, 880, "XEL UI Demo"}};

        // 展示台接管整棵 UI 树；缩放开关需要 Application 才能生效 所以注入回调
        // 图标图集占一个普通图片槽（槽位由后端分配 不再抢号）
        // 上传回调在 Demo 构造期间调用 所以首个分区里的图标一开始就有句柄
        auto demo = demo::create(
            app.ui().root(), [&app](float scale) { app.set_ui_scale(scale); },
            [&app](xel::graphics::SdfAtlas& atlas) -> xel::graphics::TextureHandle {
                const auto handle = app.renderer().create_texture(
                    static_cast<std::uint32_t>(atlas.width()),
                    static_cast<std::uint32_t>(atlas.height()), atlas.pixels().data(),
                    xel::graphics::TextureFormat::Srgb, xel::graphics::TextureWrap::Clamp);
                if (handle == xel::graphics::kNoTexture) {
                    std::cerr << "ui_demo: failed to upload the MTSDF atlas\n";
                    return xel::graphics::kNoTexture;
                }
                app.renderer().set_texture_name(handle, "ui_icons.png（MTSDF）");
                return handle;
            },
            &app.ui().uisys());

        // 离屏导出：定格一帧后写 PNG（用于文档截图与回归对比）
        // COSINE_EXPORT_SIZE=WxH 可导出比窗口更高的画面 便于截下一屏之外的分区内容
        // COSINE_DEMO_POINTER=x,y 先派发一次鼠标移动 用于截取悬停提示等交互态
        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            std::uint32_t width = 1360;
            std::uint32_t height = 880;
            if (const char* size = std::getenv("COSINE_EXPORT_SIZE")) {
                std::uint32_t w = 0;
                std::uint32_t h = 0;
                if (std::sscanf(size, "%ux%u", &w, &h) == 2 && w > 0 && h > 0) {
                    width = w;
                    height = h;
                }
            }
            app.ui().tick(1.0f / 60.0f);
            demo->update(1.0f / 60.0f, app.gfx().stats(), nullptr, nullptr);

            // COSINE_DEMO_CLICK=x,y 先在该位置模拟一次左键点击（改配置）
            // 放在指针移动之前：点完再悬停才能看到新配置的效果
            if (const char* click = std::getenv("COSINE_DEMO_CLICK")) {
                float px = 0.0f;
                float py = 0.0f;
                if (std::sscanf(click, "%f,%f", &px, &py) == 2) {
                    xel::event::InputEvent hover;
                    hover.type = xel::event::InputEvent::Type::MouseMove;
                    hover.mouse_pos = {px, py};
                    app.ui().dispatch(hover);
                    xel::event::InputEvent down = hover;
                    down.type = xel::event::InputEvent::Type::MouseButtonDown;
                    down.mouse_button = 0;
                    app.ui().dispatch(down);
                    xel::event::InputEvent up = down;
                    up.type = xel::event::InputEvent::Type::MouseButtonUp;
                    app.ui().dispatch(up);
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(0.02f, app.gfx().stats(), app.ui().hovered(),
                                 app.ui().focused());
                    app.ui().tick(1.0f / 60.0f);
                }
            }

            // 可选：把指针放到指定位置 并累加足够的悬停时间让提示显示出来
            // COSINE_DEMO_POINTER=x,y 第一段 COSINE_DEMO_POINTER2=x,y 再次移动
            // 两段之间让提示先显示出来 用于验证可交互卡片（从控件移到卡片）
            const auto move_to = [&](float px, float py, float step_seconds) {
                xel::event::InputEvent move;
                move.type = xel::event::InputEvent::Type::MouseMove;
                move.mouse_pos = {px, py};
                app.ui().dispatch(move);
                app.ui().tick(1.0f / 60.0f);
                for (int i = 0; i < 12; ++i) {
                    demo->update(step_seconds, app.gfx().stats(), app.ui().hovered(),
                                 app.ui().focused());
                }
                app.ui().tick(1.0f / 60.0f);
            };

            if (const char* pointer = std::getenv("COSINE_DEMO_POINTER")) {
                float px = 0.0f;
                float py = 0.0f;
                if (std::sscanf(pointer, "%f,%f", &px, &py) == 2) move_to(px, py, 0.2f);
            }
            if (const char* pointer = std::getenv("COSINE_DEMO_POINTER2")) {
                float px = 0.0f;
                float py = 0.0f;
                if (std::sscanf(pointer, "%f,%f", &px, &py) == 2) move_to(px, py, 0.2f);
            }

            const bool ok = app.save_png(png, width, height);
            std::cout << (ok ? "exported " : "export failed ") << png << '\n';
            return ok ? 0 : 1;
        }

        return app.run([&](float dt) {
            demo->update(dt, app.gfx().stats(), app.ui().hovered(), app.ui().focused());
        });
    } catch (const std::exception& error) {
        std::cerr << "fatal: " << error.what() << '\n';
        return 1;
    }
}
