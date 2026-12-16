#pragma once

#include <cstdint>

// 后端出帧循环对窗口系统的全部要求（平台端实现 桌面 GLFW / 安卓 ANativeWindow）
// 后端只认这三个方法 不认识任何窗口库类型
namespace xel::backend::vulkan
{
struct FramebufferSize
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

class WindowState
{
public:
    virtual ~WindowState() = default;

    // 当前 framebuffer 的像素尺寸（窗口未就绪 / 最小化时返回 0）
    virtual FramebufferSize framebuffer_size() const = 0;
    // 取走「尺寸变了」标记 取后复位
    virtual bool take_resize_flag() = 0;
    // false = 不再出帧（窗口关闭 / 应用暂停）
    virtual bool quit_requested() const = 0;
};
} // namespace xel::backend::vulkan
