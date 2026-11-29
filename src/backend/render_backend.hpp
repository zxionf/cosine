#pragma once

// ── 渲染后端接口 ──────────────────────────────────────────────
//
// 这是**离屏渲染 + 查询**的抽象，不包含窗口帧时序：
// 交换链的 acquire/present 由后端的 `FrameLoop` 管，`Application` 直接驱动。
// 这样接口不需要暴露 `RenderTarget`（Vulkan 类型），也就能被
// 纯离屏消费者（测试、导出）单独使用。
//
// 将来接 NullBackend / 软件光栅只需实现本接口。

#include "graphics/drawable.hpp"
#include "graphics/frame_stats.hpp"
#include "graphics/font_atlas.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend
{
class RenderBackend
{
public:
    virtual ~RenderBackend() = default;

    virtual graphics::FontAtlas& font_atlas() = 0;
    virtual const graphics::FrameStats& stats() const = 0;

    // DPI：逻辑坐标 → framebuffer 像素，同时决定字体栅格化比例。
    virtual void set_scale(float scale) = 0;

    // 离屏渲染一帧并读回像素（RGBA8；失败返回空）。
    virtual std::vector<unsigned char> capture(const graphics::Drawable& drawable,
                                               std::uint32_t width, std::uint32_t height) = 0;
};

// 把 RGBA8 像素写成 PNG（stb_image_write）；与具体后端无关。
bool write_png(const std::string& path, std::uint32_t width, std::uint32_t height,
               const std::vector<unsigned char>& rgba);
} // namespace xel::backend
