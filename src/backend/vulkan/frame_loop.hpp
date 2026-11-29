#pragma once

// ── 帧时序：acquire → （Renderer 录制+提交） → present ──────────────
//
// 这个类拥有**一切与交换链绑定的东西**：swapchain 引用、每图像信号量、
// 每帧的 fence 与 image-available 信号量、帧索引。
//
// `Renderer` 因此可以完全不知道「自己属于哪个窗口」—— 它只接受一个
// `FrameContext`（内含本帧的 target 与同步原语），把画面录进 command buffer
// 并提交。多窗口就是多个 `FrameLoop`，各自驱动自己的交换链，共享一个 `Renderer`
// 所属的设备与管线缓存。
//
// 典型主循环：
//
//   FrameContext frame;
//   if (!frame_loop.acquire(frame)) continue;   // 窗口最小化/交换链过期
//   renderer.render(frame, root, clear_color);  // 录制 + submit
//   frame_loop.present(frame);                  // present + 尺寸变化处理

#include "vulkan_context.hpp"
#include "surface.hpp"
#include "swap_chain.hpp"
#include "render_target.hpp"

#include <cstdint>
#include <vector>

namespace xel::backend::vulkan
{
// 一帧的「上下文」：画到哪里 + 用哪些同步原语。
// 句柄都是非拥有的（FrameLoop 持有 RAII 对象），只在本次 acquire→present 之间有效。
struct FrameContext
{
    RenderTarget target{};
    uint32_t frame_index = 0;   // MAX_FRAMES_IN_FLIGHT 内的槽位
    uint32_t image_index = 0;   // 交换链图像索引

    // acquire 时已 signal：录制前要 wait 它才能写这张图。
    vk::Semaphore image_available{};
    // 录制后 signal：present 要 wait 它。
    vk::Semaphore render_finished{};
    // 已 reset：submit 时绑定，下一次 acquire 会等它。
    vk::Fence in_flight_fence{};

    bool valid() const { return target.valid(); }
};

class FrameLoop
{
public:
    static constexpr uint32_t kFramesInFlight = 2;

    FrameLoop(VulkanContext& context, SwapChain& swap_chain);
    ~FrameLoop() = default;

    FrameLoop(const FrameLoop&) = delete;
    FrameLoop& operator=(const FrameLoop&) = delete;

    // 等上一帧的 fence、acquire 下一张图像、填好 FrameContext。
    // 返回 false 表示本帧不渲染（窗口最小化 / 交换链已过期并被重建）。
    bool acquire(FrameContext& out);

    // present 并处理 out-of-date / resize。必须在 renderer.render() 之后调用。
    void present(FrameContext& frame);

    uint32_t frame_index() const { return frame_index_; }

private:
    void create_sync_objects();
    // 交换链重建后图像数量可能变化，每图像信号量必须同步重建。
    void recreate_render_finished_semaphores();

    VulkanContext& context_;
    SwapChain& swap_chain_;

    std::vector<vk::raii::Semaphore> image_available_;      // per frame in flight
    std::vector<vk::raii::Semaphore> render_finished_;      // per swapchain image
    std::vector<vk::raii::Fence>     in_flight_fences_;     // per frame in flight
    uint32_t frame_index_ = 0;
};
} // namespace xel::backend::vulkan
