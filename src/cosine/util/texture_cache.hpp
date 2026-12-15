#pragma once

#include "backend/render_backend.hpp"
#include "graphics/texture.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>

namespace xel::editor
{
// 图片资源缓存：路径 → 纹理句柄
//
// 句柄由后端分配并带世代：槽被回收后旧句柄会自动失效（渲染落到占位棋盘），
// 不会画成另一张图。缓存满时按最近最少使用淘汰（被淘汰的旧句柄同样失效）。
class TextureCache
{
public:
    explicit TextureCache(backend::RenderBackend& backend) : backend_(backend) {}

    // 解码并上传；同一路径复用。失败或没有可用槽返回 kNoTexture
    // pinned = true 的条目不会被淘汰 / clear() 也不会释放（例如图标图集）
    graphics::TextureHandle load(const std::string& path, bool pinned = false);
    // 路径已缓存则返回句柄 否则返回 kNoTexture（不触发上传）
    graphics::TextureHandle find(const std::string& path) const;
    // 释放全部未钉住的纹理（旧句柄全部失效）
    void clear();
    std::uint32_t size() const { return static_cast<std::uint32_t>(by_path_.size()); }
    std::uint32_t capacity() const { return backend_.max_texture_slots(); }

private:
    struct Entry
    {
        graphics::TextureHandle handle = graphics::kNoTexture;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t last_use = 0;
        bool pinned = false;
    };

    void evict_one();

    backend::RenderBackend& backend_;
    std::unordered_map<std::string, Entry> by_path_;
    std::uint64_t tick_ = 0;
};
} // namespace xel::editor
