#include "frame_loop.hpp"

#include <cassert>
#include <stdexcept>

namespace xel::backend::vulkan
{
FrameLoop::FrameLoop(VulkanContext& context, SwapChain& swap_chain)
: context_{context}, swap_chain_{swap_chain}
{
    create_sync_objects();
}

void FrameLoop::create_sync_objects()
{
    recreate_render_finished_semaphores();
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        image_available_.emplace_back(context_.device(), vk::SemaphoreCreateInfo());
        in_flight_fences_.emplace_back(context_.device(),
                                       vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled});
    }
}

void FrameLoop::recreate_render_finished_semaphores()
{
    render_finished_.clear();
    render_finished_.reserve(swap_chain_.images().size());
    for (size_t i = 0; i < swap_chain_.images().size(); ++i) {
        render_finished_.emplace_back(context_.device(), vk::SemaphoreCreateInfo());
    }
}

bool FrameLoop::ensure_current()
{
    if (swap_chain_.window_quit_requested()) return false;
    if (!swap_chain_.take_resize_flag()) return true;
    if (!swap_chain_.recreate()) return false;
    recreate_render_finished_semaphores();
    return true;
}

bool FrameLoop::acquire(FrameContext& out)
{
    auto fence_result = context_.device().waitForFences(*in_flight_fences_[frame_index_], vk::True, UINT64_MAX);
    if (fence_result != vk::Result::eSuccess) {
        throw std::runtime_error("[Frame] failed to wait for in-flight fence");
    }

    auto [result, index] = swap_chain_.handle().acquireNextImage(
        UINT64_MAX, *image_available_[frame_index_], nullptr);

    if (result == vk::Result::eErrorOutOfDateKHR) {
        if (!swap_chain_.recreate()) return false;
        recreate_render_finished_semaphores();
        return false;
    }
    if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR) {
        assert(result == vk::Result::eTimeout || result == vk::Result::eNotReady);
        throw std::runtime_error("[Frame] failed to acquire swap chain image");
    }

    // 防御性检查 确保后续按 image_index 访问的数组不会越界
    if (index >= swap_chain_.images().size() ||
        index >= swap_chain_.image_views().size() ||
        index >= render_finished_.size()) {
        throw std::runtime_error("[Frame] acquired swap chain image index is out of range");
    }

    out.target.image = swap_chain_.images()[index];
    out.target.view = *swap_chain_.image_views()[index];
    out.target.extent = swap_chain_.extent();
    out.target.format = swap_chain_.surface_format().format;
    out.target.initial_layout = vk::ImageLayout::eUndefined;
    out.target.final_layout = vk::ImageLayout::ePresentSrcKHR;
    out.target.is_swapchain = true;
    out.target.image_index = index;
    out.target.depth_image = swap_chain_.depth_image(index);
    out.target.depth_view = swap_chain_.depth_view(index);
    out.target.depth_format = swap_chain_.depth_format();

    out.frame_index = frame_index_;
    out.image_index = index;
    out.image_available = *image_available_[frame_index_];
    out.render_finished = *render_finished_[index];
    out.in_flight_fence = *in_flight_fences_[frame_index_];

    context_.device().resetFences(*in_flight_fences_[frame_index_]);
    return true;
}

void FrameLoop::present(FrameContext& frame)
{
    const vk::PresentInfoKHR present_info{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores    = &frame.render_finished,
        .swapchainCount     = 1,
        .pSwapchains        = &*swap_chain_.handle(),
        .pImageIndices      = &frame.image_index
    };
    auto result = context_.graphics_queue().presentKHR(present_info);
    if ((result == vk::Result::eSuboptimalKHR) ||
        (result == vk::Result::eErrorOutOfDateKHR) ||
        swap_chain_.take_resize_flag()) {
        if (swap_chain_.recreate()) recreate_render_finished_semaphores();
    } else {
        // presentKHR 除了 eSuccess 外只会抛异常 不会返回其他成功码
        assert(result == vk::Result::eSuccess);
    }

    frame_index_ = (frame_index_ + 1) % kFramesInFlight;
}
} // namespace xel::backend::vulkan
