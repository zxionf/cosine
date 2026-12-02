// 多窗口验证示例：一个 VkDevice 驱动 N 个窗口，各自独立 UI 与动画。
//
// 这个示例存在的意义是目视验证 P2 的分层：
//   · 设备级共享：VulkanContext / pipeline 缓存 / 字体图集（16MB 只有一份）
//   · 每窗口独立：surface / swapchain / descriptor set / DrawList / UI 树
//
// 验证点：
//   1. 各窗口 UI 内容不同（各自的标题与进度条），互不串台
//   2. 关闭其中一个窗口，其他窗口继续运行
//   3. 主窗口缩放（COSINE_UI_SCALE）只影响主窗口
//
// 环境变量：
//   COSINE_WINDOWS=3          打开 3 个窗口（默认 2，上限 8）
//   COSINE_EXIT_AFTER=3       到时退出（冒烟用）
//   COSINE_UI_SCALE=1.5       只作用于主窗口（其他窗口在创建时继承种子）

#include "xel_application.hpp"

#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/progress.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{
// 一个窗口对应的最小状态：它自己的 UI 树里那个进度条 + 动画相位。
struct Panel
{
    xel::WindowHandle handle = xel::kMainWindow;
    xel::ui::Progress* bar = nullptr;
    float phase = 0.0f;
};

Panel build_panel(xel::Application& app, xel::WindowHandle handle, std::uint32_t index)
{
    using namespace xel::ui;

    auto& root = app.ui(handle).root();

    auto column = std::make_unique<Vbox>(glm::vec2{40.0f, 40.0f}, glm::vec2{420.0f, 200.0f});
    Vbox* body = column.get();
    body->set_spacing(12.0f);
    root.add(std::move(column));

    body->add(std::make_unique<Label>("window #" + std::to_string(index + 1), 22.0f));
    body->add(std::make_unique<Label>("独立的 UIRoot / 交换链 / DrawList，共享 device 与字体图集"));
    body->add(std::make_unique<Label>(std::string{"handle = "} + std::to_string(handle)));

    auto progress = std::make_unique<Progress>(320.0f);
    Progress* bar = progress.get();
    body->add(std::move(progress));

    body->add(std::make_unique<Label>("关闭任意一个窗口，其余窗口应继续运行。"));
    return Panel{handle, bar, static_cast<float>(index) * 0.7f};
}
} // namespace

int main()
{
    try {
        xel::Application app{{640, 360, "cosine · window 1"}};

        int count = 2;
        if (const char* env = std::getenv("COSINE_WINDOWS")) {
            count = std::atoi(env);
            if (count < 1) count = 1;
            if (count > 8) count = 8;
        }

        std::vector<Panel> panels;
        panels.reserve(static_cast<std::size_t>(count));
        panels.push_back(build_panel(app, xel::kMainWindow, 0));

        for (int i = 1; i < count; ++i) {
            const auto handle = app.create_window(
                {640, 360, "cosine · window " + std::to_string(i + 1)});
            panels.push_back(build_panel(app, handle, static_cast<std::uint32_t>(i)));
        }

        std::printf("opened %d window(s), %u total\n", count, app.window_count());

        // 调试开关：模拟“用户点了主窗口的关闭按钮”。
        // 预期：主窗口消失，其他窗口继续跑到 COSINE_EXIT_AFTER，进程不退出。
        if (std::getenv("COSINE_CLOSE_FIRST") != nullptr) {
            app.close_window(xel::kMainWindow);
            std::printf("closed window #1 by request; %u still open\n", app.window_count() - 1);
        }

        app.run([&panels, &app](float dt) {
            // frame 每帧只调一次（主窗口 dt）；这里推进所有窗口的动画相位，
            // 各自写入自己窗口的 UI 树 —— 串台就说明窗口隔离失败。
            for (auto& panel : panels) {
                panel.phase += dt * 0.8f;
                if (panel.bar != nullptr && app.window_open(panel.handle)) {
                    panel.bar->set_value(0.5f + 0.5f * std::sin(panel.phase));
                }
            }
        });

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "multi_window: " << e.what() << "\n";
        return 1;
    }
}
