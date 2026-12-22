#include "texture_cache.hpp"

#include <stb_image.h>

namespace xel::editor
{
void TextureCache::evict_one()
{
    if (by_path_.empty()) return;
    auto oldest = by_path_.end();
    for (auto it = by_path_.begin(); it != by_path_.end(); ++it) {
        if (it->second.pinned) continue;
        if (oldest == by_path_.end() || it->second.last_use < oldest->second.last_use) oldest = it;
    }
    if (oldest == by_path_.end()) return;
    backend_.destroy_texture(oldest->second.handle);
    by_path_.erase(oldest);
}

graphics::TextureHandle TextureCache::load(const std::string& path, bool pinned)
{
    if (path.empty()) return graphics::kNoTexture;
    if (const auto it = by_path_.find(path); it != by_path_.end()) {
        it->second.last_use = ++tick_;
        if (pinned) it->second.pinned = true;
        return it->second.handle;
    }

    // 满槽就先腾一个：后端槽位有限 不能只增不减
    if (by_path_.size() >= capacity()) evict_one();

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        if (pixels != nullptr) stbi_image_free(pixels);
        return graphics::kNoTexture;
    }

    const graphics::TextureHandle handle = backend_.create_texture(
        static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), pixels,
        graphics::TextureFormat::Srgb, graphics::TextureWrap::Clamp,
        graphics::texture_filter_for(graphics::TextureUsage::Picture));
    stbi_image_free(pixels);
    if (handle == graphics::kNoTexture) return handle;

    backend_.set_texture_name(handle, path);
    by_path_.emplace(path, Entry{handle, static_cast<std::uint32_t>(width),
                                 static_cast<std::uint32_t>(height), ++tick_, pinned});
    return handle;
}

graphics::TextureHandle TextureCache::find(const std::string& path) const
{
    const auto it = by_path_.find(path);
    return it == by_path_.end() ? graphics::kNoTexture : it->second.handle;
}

void TextureCache::clear()
{
    // 真的释放后端槽位：旧句柄的世代随之失效 不会再指向别的内容
    // 钉住的条目（图标图集）保留：切项目后图标还得能用
    for (auto it = by_path_.begin(); it != by_path_.end();) {
        if (it->second.pinned) {
            ++it;
            continue;
        }
        backend_.destroy_texture(it->second.handle);
        it = by_path_.erase(it);
    }
}
} // namespace xel::editor
