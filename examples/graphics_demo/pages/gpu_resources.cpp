// GPU 图像资源页：把后端当前绑定的每一个纹理槽列出来，并把它们本身画出来。

#include "pages.hpp"

#include "graphics/drawable.hpp"
#include "util.hpp"

#include <cstdint>
#include <cstdio>
#include <string>

namespace gdemo::pages
{
namespace
{
constexpr uint32_t kWhiteSlot = static_cast<uint32_t>(graphics::TextureSlot::White);
constexpr uint32_t kFontSlot = static_cast<uint32_t>(graphics::TextureSlot::Texture);

std::string size_text(const graphics::TextureResource& resource)
{
    return std::to_string(resource.width) + "×" + std::to_string(resource.height);
}

std::string bytes_text(uint64_t bytes)
{
    if (bytes >= 1024ull * 1024ull) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.1f MB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
        return buffer;
    }
    if (bytes >= 1024ull) return std::to_string(bytes / 1024ull) + " KB";
    return std::to_string(bytes) + " B";
}

glm::vec4 chip_color(const graphics::TextureResource& resource)
{
    if (resource.slot == kWhiteSlot) return kInk;
    if (resource.slot == kFontSlot) return kCyan;
    return resource.resident ? kGreen : kPanel;
}

void draw_table(Canvas& c, std::span<const graphics::TextureResource> textures)
{
    if (textures.empty()) {
        c.text({-780.0f, -420.0f}, 16.0f, "当前后端没有提供纹理信息（不在 Vulkan 上下文里？）", kMuted);
        return;
    }

    c.text({-780.0f, -420.0f}, 14.0f, "槽位", kMuted);
    c.text({-726.0f, -420.0f}, 14.0f, "资源", kMuted);
    c.text({-380.0f, -420.0f}, 14.0f, "尺寸", kMuted);
    c.text({-280.0f, -420.0f}, 14.0f, "显存占用", kMuted);
    c.text({-150.0f, -420.0f}, 14.0f, "说明", kMuted);

    float y = -392.0f;
    for (const auto& resource : textures) {
        c.rect({-780.0f, y}, {34.0f, 26.0f}, chip_color(resource));
        c.text({-774.0f, y + 5.0f}, 14.0f, std::to_string(resource.slot),
               resource.resident ? kDarkInk : kMuted);
        c.text({-726.0f, y + 4.0f}, 14.0f, resource.name, resource.resident ? kInk : kMuted);
        c.text({-380.0f, y + 4.0f}, 14.0f, size_text(resource), kInk);
        c.text({-280.0f, y + 4.0f}, 14.0f, bytes_text(resource.bytes()), kMuted);
        c.text({-150.0f, y + 4.0f}, 13.0f, resource.detail, kMuted);
        y += 40.0f;
    }
}

// 一张预览卡片：底板 + 采样该槽的图像 + 标题。
void draw_card(Canvas& c, const graphics::TextureResource& resource, glm::vec2 origin,
               const char* caption)
{
    c.rect(origin, {350.0f, 290.0f}, {0.09f, 0.10f, 0.13f, 1.0f});
    c.text({origin.x + 14.0f, origin.y + 10.0f}, 14.0f,
           "slot " + std::to_string(resource.slot) + " · " + resource.name, kInk);
    c.text({origin.x + 14.0f, origin.y + 30.0f}, 13.0f,
           size_text(resource) + " · " + bytes_text(resource.bytes()), kMuted);

    const glm::vec2 preview{origin.x + 75.0f, origin.y + 52.0f};
    const glm::vec2 preview_size{200.0f, 200.0f};
    c.rect(preview, preview_size, kBackdrop);
    c.image(preview, preview_size, resource.slot);
    c.outline(preview, preview_size, 1.0f, kMuted);
    c.text({origin.x + 14.0f, origin.y + 262.0f}, 13.0f, caption, kMuted);
}

const graphics::TextureResource* find_slot(std::span<const graphics::TextureResource> textures,
                                           uint32_t slot)
{
    for (const auto& resource : textures) {
        if (resource.slot == slot) return &resource;
    }
    return nullptr;
}

const graphics::TextureResource* find_first_image(std::span<const graphics::TextureResource> textures,
                                                  bool resident)
{
    for (const auto& resource : textures) {
        if (resource.slot < graphics::kFirstImageSlot) continue;
        if (resource.resident == resident) return &resource;
    }
    return nullptr;
}

void draw_previews(Canvas& c, std::span<const graphics::TextureResource> textures)
{
    if (textures.empty()) return;

    if (const auto* white = find_slot(textures, kWhiteSlot)) {
        draw_card(c, *white, {100.0f, -400.0f}, "1×1 白：纯色图元只取它的中心 texel");
    }
    if (const auto* atlas = find_slot(textures, kFontSlot)) {
        draw_card(c, *atlas, {470.0f, -400.0f},
                  "字形图集：白色文字从这采样；滚轮放大能看清单元格");
    }

    const auto* uploaded = find_first_image(textures, true);
    const auto* empty = find_first_image(textures, false);
    if (uploaded != nullptr) {
        draw_card(c, *uploaded, {100.0f, -90.0f}, "程序上传的图片：走 image_slot(i) → 槽 2..15");
    } else if (empty != nullptr) {
        draw_card(c, *empty, {100.0f, -90.0f}, "没有上传图片：图片槽都采样 8×8 棋盘占位");
    }
    if (empty != nullptr && empty != uploaded) {
        draw_card(c, *empty, {470.0f, -90.0f}, "空图片槽：绑定占位棋盘，不会画出别的图");
    }
}

void draw_summary(Canvas& c, std::span<const graphics::TextureResource> textures)
{
    if (textures.empty()) return;

    uint64_t total_bytes = 0;
    int resident = 0;
    int images = 0;
    for (const auto& resource : textures) {
        if (resource.resident) {
            ++resident;
            total_bytes += resource.bytes();
        }
        if (resource.slot >= graphics::kFirstImageSlot && resource.resident) ++images;
    }

    c.text({100.0f, 220.0f}, 16.0f,
           "常驻 " + std::to_string(resident) + "/" + std::to_string(textures.size()) +
               " 个纹理槽 · 合计 " + bytes_text(total_bytes) + " · 用户图片 " +
               std::to_string(images) + "/" + std::to_string(graphics::kMaxImageSlots) + " 张",
           kInk);
    c.text({100.0f, 248.0f}, 14.0f,
           "槽号进批次键：换槽 = 换 batch。图片用 graphics::image_slot(i) 映射到 2..15，槽不够时夹到最后一张。",
           kMuted);
    c.text({100.0f, 272.0f}, 14.0f,
           "上传走 RenderBackend/Renderer::upload_texture(i, w, h, RGBA8)；未上传的槽采样 8×8 占位，不会读到脏数据。",
           kMuted);
}
} // namespace

void build_gpu_resources(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    c.text({-780.0f, -500.0f}, 22.0f, "GPU 图像资源：本程序上传到显存的贴图", kInk);
    c.text({-780.0f, -462.0f}, 14.0f,
           "槽 0 = 1×1 白 · 槽 1 = 字体图集 · 槽 2..15 = 用户图片；下面每一行/每一张都是现在真正绑在描述符里的图像",
           kMuted);

    draw_table(c, ctx.textures);
    draw_previews(c, ctx.textures);
    draw_summary(c, ctx.textures);
}
} // namespace gdemo::pages
