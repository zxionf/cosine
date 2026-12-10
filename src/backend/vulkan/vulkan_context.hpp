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

// 设备级上下文：instance / physical_device / device / queue
class VulkanContext
{
public:
    VulkanContext();
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // 用给定 surface 选择物理设备并创建逻辑设备 只能调用一次
    void initialize_device(Surface& probe);

    bool device_ready() const { return device_ != nullptr; }

    auto& instance()         { return instance_; }
    auto& physical_device()  { return physical_device_; }
    auto& device()           { return device_; }
    auto& graphics_queue()   { return graphics_queue_; }
    uint32_t queue_index() const { return queue_index_; }
    // wideLines 是可选特性：不支持时线宽被强制为 1.0
    bool wide_lines() const { return wide_lines_; }

private:
    void create_instance();
    void setup_debug_messenger();
    void pick_physical_device();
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
    bool     wide_lines_ = false;

    const std::vector<const char*> validation_layers = {"VK_LAYER_KHRONOS_validation"};
    std::vector<const char*> required_device_extension = {vk::KHRSwapchainExtensionName};
};
} // namespace xel::backend::vulkan
