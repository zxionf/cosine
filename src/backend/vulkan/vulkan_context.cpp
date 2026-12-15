#include "vulkan_context.hpp"
#include "surface.hpp"

#include <cstring>
#include <iostream>

namespace xel::backend::vulkan
{

#ifdef NDEBUG
    const bool enable_validation_layers = false;
#else
    const bool enable_validation_layers = true;
#endif

static VKAPI_ATTR vk::Bool32 VKAPI_CALL debug_callback(
    vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
    vk::DebugUtilsMessageTypeFlagsEXT type,
    const vk::DebugUtilsMessengerCallbackDataEXT* pCallbackData,
    void* pUserData)
{
    (void)pUserData;
    if (severity & (vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                   vk::DebugUtilsMessageSeverityFlagBitsEXT::eError))
    std::cerr << "validation layer: type " << to_string(type) << " msg: " << pCallbackData->pMessage << std::endl;
    return vk::False;
}

VulkanContext::VulkanContext()
{
    create_instance();
    setup_debug_messenger();
}

VulkanContext::~VulkanContext()
{
}

void VulkanContext::initialize_device(Surface& probe)
{
    if (device_ready()) {
        throw std::runtime_error("[Vulkan] initialize_device() called twice");
    }
    pick_physical_device();
    create_logical_device(probe.handle());
}

void VulkanContext::create_instance()
{
    constexpr vk::ApplicationInfo app_info{
        .pApplicationName   = "Xel",
        .applicationVersion = VK_MAKE_VERSION( 1, 0, 0 ),
        .pEngineName        = "No Engine",
        .engineVersion      = VK_MAKE_VERSION( 1, 0, 0 ),
        .apiVersion         = vk::ApiVersion14
    };

    auto required_extensions = get_required_instnace_extensions();

    auto extension_properties = context_.enumerateInstanceExtensionProperties();
    auto unsupported_extension_it = std::ranges::find_if(required_extensions,
                                                    [&extension_properties](auto const &required_extension) {
                                                        return std::ranges::none_of(extension_properties,
                                                            [required_extension](auto const &extensionProperty) { return strcmp(extensionProperty.extensionName, required_extension) == 0; });
                                                    });
    if (unsupported_extension_it != required_extensions.end()) {
        throw std::runtime_error("[Vulkan] required instance extension not supported: " + std::string(*unsupported_extension_it));
    }

    std::vector<char const*> required_layers;
    if (enable_validation_layers) {
        required_layers.assign(validation_layers.begin(), validation_layers.end());
    }
    auto layer_properties = context_.enumerateInstanceLayerProperties();
    auto unsupported_layer_it = std::ranges::find_if(required_layers,
                                                    [&layer_properties](auto const &required_layer) {
                                                        return std::ranges::none_of(layer_properties,
                                                            [required_layer](auto const &layerProperty) { return strcmp(layerProperty.layerName, required_layer) == 0; });
                                                    });
    if (unsupported_layer_it != required_layers.end()) {
        throw std::runtime_error("[Vulkan] required instance layer not supported: " + std::string(*unsupported_layer_it));
    }

    vk::InstanceCreateInfo create_info{
        .pApplicationInfo       = &app_info,
        .enabledLayerCount      = static_cast<uint32_t>(required_layers.size()),
        .ppEnabledLayerNames    = required_layers.data(),
        .enabledExtensionCount  = static_cast<uint32_t>(required_extensions.size()),
        .ppEnabledExtensionNames = required_extensions.data()
    };

    instance_ = vk::raii::Instance{context_, create_info};
}

void VulkanContext::setup_debug_messenger()
{
    if (!enable_validation_layers) return;
    std::cout << "enabled validation layers." << std::endl;
    vk::DebugUtilsMessageSeverityFlagsEXT severityFlags(vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                                        vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
    vk::DebugUtilsMessageTypeFlagsEXT     messageTypeFlags(
            vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral | vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation);
    vk::DebugUtilsMessengerCreateInfoEXT debugUtilsMessengerCreateInfoEXT{.messageSeverity = severityFlags,
                                                                        .messageType     = messageTypeFlags,
                                                                        .pfnUserCallback = &debug_callback};
    debug_messenger_ = instance_.createDebugUtilsMessengerEXT( debugUtilsMessengerCreateInfoEXT );
}

void VulkanContext::pick_physical_device()
{
    auto physical_devices = instance_.enumeratePhysicalDevices();
    if (physical_devices.empty()) {
        throw std::runtime_error("[Vulkan] no physical devices with Vulkan support");
    }
    auto const dev_iter = std::ranges::find_if(physical_devices, [&](auto const& device) {
        std::cout << "physical device: " << device.getProperties().deviceName << std::endl;
        return is_device_suitable(device);
    });
    if (dev_iter == physical_devices.end()) {
        throw std::runtime_error("[Vulkan] no suitable GPU: missing graphics/present queue or required extensions");
    }
    physical_device_ = *dev_iter;
}

void VulkanContext::create_logical_device(vk::SurfaceKHR probe)
{
    std::vector<vk::QueueFamilyProperties> queue_family_properties = physical_device_.getQueueFamilyProperties();

    uint32_t queue_index = ~0u;
    for (uint32_t i = 0; i < static_cast<uint32_t>(queue_family_properties.size()); i++) {
        if ((queue_family_properties[i].queueFlags & vk::QueueFlagBits::eGraphics) && physical_device_.getSurfaceSupportKHR(i, probe)) {
            queue_index = i;
            break;
        }
    }
    if (queue_index == ~0u) {
        throw std::runtime_error("[Vulkan] no queue family supports graphics + present on " + std::string(physical_device_.getProperties().deviceName.data()));
    }

    queue_index_ = queue_index;

    // wideLines 可选：只查支持情况 不支持就保持 1.0 线宽
    wide_lines_ = physical_device_.getFeatures().wideLines == vk::True;

    // auto graphics_queue_family_property = std::ranges::find_if(queue_family_properties, [](auto const &qfp) { return (qfp.queueFlags & vk::QueueFlagBits::eGraphics) != static_cast<vk::QueueFlags>(0); });
    // auto graphics_index = static_cast<uint32_t>(std::distance(queue_family_properties.begin(), graphics_queue_family_property));

    vk::StructureChain<vk::PhysicalDeviceFeatures2,
    vk::PhysicalDeviceVulkan11Features,
    vk::PhysicalDeviceVulkan13Features,
    vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
    freatures_chain = {
        {.features = {.wideLines = wide_lines_ ? VK_TRUE : VK_FALSE,
                      .samplerAnisotropy = VK_TRUE,
                      .shaderSampledImageArrayDynamicIndexing = VK_TRUE}},
        {.shaderDrawParameters = VK_TRUE},
        {.synchronization2 = true, .dynamicRendering = VK_TRUE},
        {.extendedDynamicState = VK_TRUE}
    };

    float queue_priority = 0.5f;
    vk::DeviceQueueCreateInfo deviceQueueCreateInfo { .queueFamilyIndex = queue_index, .queueCount = 1, .pQueuePriorities = &queue_priority };

    vk::DeviceCreateInfo device_create_info {
        .pNext                  = &freatures_chain.get<vk::PhysicalDeviceFeatures2>(),
        .queueCreateInfoCount   = 1,
        .pQueueCreateInfos      = &deviceQueueCreateInfo,
        .enabledExtensionCount  = static_cast<uint32_t>(required_device_extension.size()),
        .ppEnabledExtensionNames = required_device_extension.data()
    };

    device_         = vk::raii::Device{physical_device_, device_create_info};
    graphics_queue_ = vk::raii::Queue{device_, queue_index, 0};
}

bool VulkanContext::is_device_suitable(vk::raii::PhysicalDevice const& device) {
    bool support_vulkan1_3 = device.getProperties().apiVersion >= vk::ApiVersion13;

    auto queue_families = device.getQueueFamilyProperties();
    auto supports_graphics = std::ranges::any_of(queue_families, [](auto const& qfp) {
        return !!(qfp.queueFlags & vk::QueueFlagBits::eGraphics);
    });

    auto available_device_extensions = device.enumerateDeviceExtensionProperties();
    bool supports_all_required_extensions = std::ranges::all_of( required_device_extension, [&available_device_extensions]( auto const & required_extension ) {
            return std::ranges::any_of( available_device_extensions, [required_extension]( auto const & available_device_extension )
                { return strcmp( available_device_extension.extensionName, required_extension ) == 0; } );
    });

    auto features = device.template getFeatures2<vk::PhysicalDeviceFeatures2,
        vk::PhysicalDeviceVulkan11Features,
        vk::PhysicalDeviceVulkan13Features,
        vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>();
    bool supports_required_features = features.template get<vk::PhysicalDeviceFeatures2>().features.samplerAnisotropy &&
                                    features.template get<vk::PhysicalDeviceFeatures2>().features.shaderSampledImageArrayDynamicIndexing &&
                                    features.template get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters &&
                                    features.template get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering &&
                                    features.template get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>().extendedDynamicState;
    return support_vulkan1_3 && supports_graphics && supports_all_required_extensions && supports_required_features;
}

std::vector<const char*> VulkanContext::get_required_instnace_extensions()
{
    uint32_t glfw_extension_count = 0;
    auto glfw_extensions = glfwGetRequiredInstanceExtensions(&glfw_extension_count);
    std::vector extensions(glfw_extensions, glfw_extensions + glfw_extension_count);
    if (enable_validation_layers) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    return extensions;
}
} // namespace xel::backend::vulkan