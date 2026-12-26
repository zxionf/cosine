#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace xel::graphics
{
// 捕获画面格式契约：
//   RGBA8Srgb: 每通道 8 bit 行序为 R G B A sRGB 编码 alpha 预乘 原点左上
//   row_stride 固定为 width * 4 不额外填充
enum class FrameFormat : std::uint8_t
{
    RGBA8Srgb,
};

inline constexpr std::string_view to_string(FrameFormat format)
{
    switch (format) {
        case FrameFormat::RGBA8Srgb: return "RGBA8Srgb";
    }
    return "unknown";
}

struct FrameBuffer
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t row_stride = 0;
    FrameFormat format = FrameFormat::RGBA8Srgb;
    bool premultiplied_alpha = true;
    bool top_left_origin = true;
    std::vector<unsigned char> pixels;

    bool valid() const
    {
        if (width == 0 || height == 0) return false;
        if (row_stride != width * 4u) return false;
        return pixels.size() >= static_cast<std::size_t>(width) * height * 4u;
    }

    std::size_t byte_size() const
    {
        return static_cast<std::size_t>(width) * height * 4u;
    }
};
} // namespace xel::graphics
