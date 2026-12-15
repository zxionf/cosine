#pragma once

#include "vulkan_context.hpp"
#include "surface.hpp"
#include "swap_chain.hpp"
#include "render_target.hpp"

#include <cstdint>
#include <vector>

namespace xel::backend::vulkan
{
struct FrameContext
{
    RenderTarget target{};
    uint32_t frame_index = 0;   // MAX_FRAMES_IN_FLIGHT 内的槽位
    uint32_t image_index = 0;   // 交换链图像索引

    vk::Semaphore image_available{};
    vk::Semaphore render_finished{};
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

    // 尺寸变了就把 swapchain 追上来（在 acquire 之前调 一帧就能到位）
    // 返回 false 表示这一帧不能画（窗口最小化 / 已请求退出）
    bool ensure_current();

    bool acquire(FrameContext& out);

    void present(FrameContext& frame);

    uint32_t frame_index() const { return frame_index_; }

private:
    void create_sync_objects();
    void recreate_render_finished_semaphores();

    VulkanContext& context_;
    SwapChain& swap_chain_;

    std::vector<vk::raii::Semaphore> image_available_;      // per frame in flight
    std::vector<vk::raii::Semaphore> render_finished_;      // per swapchain image
    std::vector<vk::raii::Fence>     in_flight_fences_;     // per frame in flight
    uint32_t frame_index_ = 0;
};
} // namespace xel::backend::vulkan
