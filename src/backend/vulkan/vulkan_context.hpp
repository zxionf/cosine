#pragma once

#if defined(__INTELLISENSE__) || !defined(USE_CPP20_MODULES)
#define VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS
#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan_raii.hpp>
#else
import vulkan_hpp;
#endif

#include <cstdint>
#include <vector>

namespace xel::backend::vulkan
{
class Surface;

// ── 设备级上下文：instance / physical_device / device / queue ─────────
//
// **不持有 surface、不认识 Window。** 这是多窗口的前提：N 个窗口共享一个 device，
// 每个窗口有自己的 `Surface`（见 surface.hpp）。
//
// 两段式初始化：
//   1. 构造函数 —— 只建 VkInstance + debug messenger（需要 GLFW 的 surface 扩展，
//      但不需要任何具体窗口）。
//   2. initialize_device(probe) —— 用第一个窗口的 surface 探出「graphics + present」
//      队列族，然后建逻辑设备。之后创建的窗口直接复用这个 device。
class VulkanContext
{
public:
    VulkanContext();
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // 用给定 surface 选择物理设备并创建逻辑设备。只能调用一次。
    void initialize_device(Surface& probe);

    bool device_ready() const { return device_ != nullptr; }

    auto& instance()         { return instance_; }
    auto& physical_device()  { return physical_device_; }
    auto& device()           { return device_; }
    auto& graphics_queue()   { return graphics_queue_; }
    uint32_t queue_index() const { return queue_index_; }

private:
    void create_instance();
    void setup_debug_messenger();
    void pick_physical_device(vk::SurfaceKHR probe);
    void create_logical_device(vk::SurfaceKHR probe);

    std::vector<const char*> get_required_instnace_extensions();
    bool is_device_suitable(vk::raii::PhysicalDevice const& device);

    vk::raii::Context                context_;
    vk::raii::Instance               instance_          = nullptr;
    vk::raii::DebugUtilsMessengerEXT debug_messenger_   = nullptr;
    vk::raii::PhysicalDevice         physical_device_   = nullptr;
    vk::raii::Device                 device_            = nullptr;
    vk::raii::Queue                  graphics_queue_    = nullptr;
    uint32_t queue_index_ = ~0u;

    const std::vector<const char*> validation_layers = {"VK_LAYER_KHRONOS_validation"};
    std::vector<const char*> required_device_extension = {vk::KHRSwapchainExtensionName};
};
} // namespace xel::backend::vulkan
