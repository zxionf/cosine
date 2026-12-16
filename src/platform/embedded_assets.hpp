#pragma once

#include <cstddef>

// 编译期嵌进二进制的资源（shaders/*.spv 与 fonts/default8.png）
// 由 cmake/embed_assets.cmake 生成实现 找不到文件系统资源时由 read_asset 兜底
namespace xel::backend::detail
{
struct EmbeddedAsset
{
    const char* name; // 相对路径 与 read_asset 的入参一致
    const char* data;
    std::size_t size;
};

const EmbeddedAsset* embedded_assets(std::size_t& count);
} // namespace xel::backend::detail
