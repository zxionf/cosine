#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend
{
// RGBA8 → PNG，用于截图 / 离屏导出。
bool write_png(const std::string& path, std::uint32_t width, std::uint32_t height,
               const std::vector<unsigned char>& rgba);
} // namespace xel::backend
