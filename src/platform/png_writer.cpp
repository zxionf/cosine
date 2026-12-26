#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include "platform/png_writer.hpp"

#include <cstddef>

namespace xel::backend
{
bool write_png(const std::string& path, std::uint32_t width, std::uint32_t height,
               const std::vector<unsigned char>& rgba)
{
    if (width == 0 || height == 0) return false;
    const auto expected = static_cast<std::size_t>(width) * height * 4;
    if (rgba.size() < expected) return false;

    return stbi_write_png(path.c_str(), static_cast<int>(width), static_cast<int>(height), 4,
                          rgba.data(), static_cast<int>(width) * 4) != 0;
}

bool write_png(const std::string& path, const graphics::FrameBuffer& frame)
{
    if (!frame.valid() || frame.format != graphics::FrameFormat::RGBA8Srgb) return false;
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, frame.pixels.data(),
                          static_cast<int>(frame.row_stride)) != 0;
}
} // namespace xel::backend
