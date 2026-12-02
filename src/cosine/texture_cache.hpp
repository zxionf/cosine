#pragma once

#include "backend/render_backend.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>

namespace xel::editor
{
// 图片槽分配：路径 → 槽索引 + 1（0 = 未绑定），与 scene::Node::texture_id 同一口径。
// 只依赖 RenderBackend，不认识具体后端。
class TextureCache
{
public:
    explicit TextureCache(backend::RenderBackend& backend) : backend_(backend) {}

    // 上传并返回句柄；同一路径复用。失败或槽位耗尽返回 0。
    std::uint32_t load(const std::string& path);
    // 路径已缓存则返回其句柄，否则返回 0（不触发上传）。
    std::uint32_t find(const std::string& path) const;
    void clear();

    std::uint32_t size() const { return static_cast<std::uint32_t>(by_path_.size()); }
    std::uint32_t capacity() const { return backend_.max_image_slots(); }

private:
    struct Entry
    {
        std::uint32_t slot = 0; // 图片槽索引（0 基）
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    backend::RenderBackend& backend_;
    std::unordered_map<std::string, Entry> by_path_;
    std::uint32_t next_slot_ = 0;
};
} // namespace xel::editor
