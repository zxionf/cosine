#pragma once

#include <cstdint>
#include <string>

namespace xel::graphics
{
// 一个纹理槽当前绑定的图像资源。只描述数据，不带任何后端句柄，
// 所以示例 / 调试面板可以直接读取并画出来。
struct TextureResource
{
    uint32_t slot = 0; // DrawList 的槽号（不是图片序号）
    std::string name;  // 资源名
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t bytes_per_pixel = 4;
    bool resident = false; // false：该槽没有自己的图像，采样的是 1×1 / 8×8 占位
    std::string detail;    // 一行补充信息（用途、格式、使用率……）

    bool valid() const { return width > 0 && height > 0; }
    uint64_t bytes() const
    {
        return static_cast<uint64_t>(width) * height * bytes_per_pixel;
    }
};
} // namespace xel::graphics
