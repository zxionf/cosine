#include "shadow_baker.hpp"

#include <algorithm>
#include <cmath>

namespace xstudio
{
namespace
{
void box_blur(std::vector<float>& data, int w, int h, int radius, bool horizontal)
{
    if (radius <= 0 || w <= 0 || h <= 0) return;
    std::vector<float> temp(data.size(), 0.0f);
    const int window = radius * 2 + 1;
    const float inv = 1.0f / static_cast<float>(window);
    if (horizontal) {
        for (int y = 0; y < h; ++y) {
            double sum = 0.0;
            for (int x = -radius; x <= radius; ++x) {
                const int sx = std::clamp(x, 0, w - 1);
                sum += data[static_cast<std::size_t>(y) * w + sx];
            }
            for (int x = 0; x < w; ++x) {
                temp[static_cast<std::size_t>(y) * w + x] = static_cast<float>(sum * inv);
                const int out_x = std::clamp(x - radius, 0, w - 1);
                const int in_x = std::clamp(x + radius + 1, 0, w - 1);
                sum += data[static_cast<std::size_t>(y) * w + in_x] -
                       data[static_cast<std::size_t>(y) * w + out_x];
            }
        }
    } else {
        for (int x = 0; x < w; ++x) {
            double sum = 0.0;
            for (int y = -radius; y <= radius; ++y) {
                const int sy = std::clamp(y, 0, h - 1);
                sum += data[static_cast<std::size_t>(sy) * w + x];
            }
            for (int y = 0; y < h; ++y) {
                temp[static_cast<std::size_t>(y) * w + x] = static_cast<float>(sum * inv);
                const int out_y = std::clamp(y - radius, 0, h - 1);
                const int in_y = std::clamp(y + radius + 1, 0, h - 1);
                sum += data[static_cast<std::size_t>(in_y) * w + x] -
                       data[static_cast<std::size_t>(out_y) * w + x];
            }
        }
    }
    data.swap(temp);
}

void splat_add(std::vector<float>& grid, int w, int h, float wx, float wy, float value)
{
    const float fx = wx * 0.5f - 0.5f;
    const float fy = wy * 0.5f - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - x0;
    const float ty = fy - y0;
    for (int oy = 0; oy <= 1; ++oy) {
        for (int ox = 0; ox <= 1; ++ox) {
            const int x = x0 + ox;
            const int y = y0 + oy;
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float weight = (ox == 0 ? 1.0f - tx : tx) * (oy == 0 ? 1.0f - ty : ty);
            grid[static_cast<std::size_t>(y) * w + x] += value * weight;
        }
    }
}
} // namespace

void ShadowBaker::bake(int world_w, int world_h, const std::vector<std::uint8_t>& masks,
                       const ResourceAtlas* resources,
                       const std::vector<BillboardInstance>& billboards,
                       const SunShadowDesc& sun)
{
    width_ = (std::max(world_w, 1) + 1) / 2;
    height_ = (std::max(world_h, 1) + 1) / 2;
    pixels_.assign(static_cast<std::size_t>(width_) * height_ * 4, 255);
    if (width_ <= 0 || height_ <= 0 || masks.empty()) return;

    std::vector<float> coverage(static_cast<std::size_t>(width_) * height_, 0.0f);
    std::vector<float> receiver_h(static_cast<std::size_t>(width_) * height_, 0.0f);
    std::vector<float> caster_h(static_cast<std::size_t>(width_) * height_, 0.0f);
    std::vector<float> water_depth(static_cast<std::size_t>(width_) * height_, 0.0f);
    std::vector<std::uint8_t> water_mask(static_cast<std::size_t>(width_) * height_, 0);

    // 降采样高度遮挡场到半分辨率
    for (int sy = 0; sy < height_; ++sy) {
        for (int sx = 0; sx < width_; ++sx) {
            const int wx0 = sx * 2;
            const int wy0 = sy * 2;
            float recv = 0.0f;
            float cast = 0.0f;
            float depth = 0.0f;
            bool is_water = false;
            for (int oy = 0; oy < 2; ++oy) {
                for (int ox = 0; ox < 2; ++ox) {
                    const int x = wx0 + ox;
                    const int y = wy0 + oy;
                    if (x >= world_w || y >= world_h) continue;
                    const std::size_t i = (static_cast<std::size_t>(y) * world_w + x) * 4;
                    if (i + 3 >= masks.size()) continue;
                    if (masks[i + 2] >= 96) {
                        is_water = true;
                        depth = std::max(depth, masks[i] / 255.0f);
                        continue;
                    }
                    const float h = masks[i] / 255.0f;
                    recv = std::max(recv, h);
                    if (masks[i + 1] >= 96 && h > 0.01f) cast = std::max(cast, h);
                }
            }
            const std::size_t di = static_cast<std::size_t>(sy) * width_ + sx;
            if (is_water) {
                water_mask[di] = 1;
                water_depth[di] = depth;
                receiver_h[di] = -depth * (kWaterDepthWorld / kShadowHeightWorld);
                caster_h[di] = 0.0f;
            } else {
                receiver_h[di] = recv;
                caster_h[di] = cast;
            }
        }
    }

    glm::vec2 dir = sun.dir;
    const float len = glm::length(dir);
    if (len < 0.0001f) {
        dir = {0.0f, -1.0f};
    } else {
        dir /= len;
    }
    const glm::vec2 shadow_dir = -dir;
    const float tan_elevation = std::max(sun.tan_elevation, 0.05f);

    // 1) 高度场遮挡物沿背光方向挤出
    const float max_len = std::min(520.0f, kShadowHeightWorld / tan_elevation * 1.05f);
    for (int sy = 0; sy < height_; ++sy) {
        for (int sx = 0; sx < width_; ++sx) {
            const std::size_t si = static_cast<std::size_t>(sy) * width_ + sx;
            const float hn = caster_h[si];
            if (hn <= 0.01f) continue;
            const float cast_world = hn * kShadowHeightWorld;
            const float center_x = static_cast<float>(sx * 2 + 1);
            const float center_y = static_cast<float>(sy * 2 + 1);
            const float length_world = std::min(cast_world / tan_elevation, max_len);
            for (float t = 0.0f; t <= length_world; t += 1.0f) {
                const float wx = center_x + shadow_dir.x * t;
                const float wy = center_y + shadow_dir.y * t;
                const int qx = static_cast<int>(wx * 0.5f);
                const int qy = static_cast<int>(wy * 0.5f);
                if (qx < 0 || qy < 0 || qx >= width_ || qy >= height_) break;
                const std::size_t qi = static_cast<std::size_t>(qy) * width_ + qx;
                if (cast_world > receiver_h[qi] * kShadowHeightWorld + t * tan_elevation + 0.5f) {
                    coverage[qi] = 1.0f;
                }
            }
        }
    }

    // 2) 水池内阴影：水面低于地面 岸线只挡射向水面的光 不向地面外侧投影
    for (int sy = 0; sy < height_; ++sy) {
        for (int sx = 0; sx < width_; ++sx) {
            const std::size_t si = static_cast<std::size_t>(sy) * width_ + sx;
            if (!water_mask[si] || water_depth[si] <= 0.001f) continue;
            const float depth_world = water_depth[si] * kWaterDepthWorld;
            const float max_t = depth_world / tan_elevation;
            if (max_t < 0.5f) continue;
            const float center_x = static_cast<float>(sx * 2 + 1);
            const float center_y = static_cast<float>(sy * 2 + 1);
            for (float t = 0.5f; t <= max_t; t += 1.0f) {
                const float wx = center_x + dir.x * t;
                const float wy = center_y + dir.y * t;
                const int qx = static_cast<int>(wx * 0.5f);
                const int qy = static_cast<int>(wy * 0.5f);
                if (qx < 0 || qy < 0 || qx >= width_ || qy >= height_) break;
                const std::size_t qi = static_cast<std::size_t>(qy) * width_ + qx;
                if (!water_mask[qi]) {
                    coverage[si] = 1.0f;
                    break;
                }
            }
        }
    }

    // 3) 竖直 sprite 按像素高度沿背光方向投影拉伸
    if (resources != nullptr && !billboards.empty()) {
        for (const BillboardInstance& b : billboards) {
            if (b.resource < 0 || b.resource >= static_cast<int>(resources->items.size())) {
                continue;
            }
            const AtlasResource& res = resources->items[static_cast<std::size_t>(b.resource)];
            if (res.w <= 0 || res.h <= 0) continue;
            if (res.sheet < 0 || res.sheet >= static_cast<int>(resources->sheets.size())) {
                continue;
            }
            const ResourceSheet& sheet = resources->sheets[static_cast<std::size_t>(res.sheet)];
            const float anchor_x = static_cast<float>(b.cell_x * 16 + 8);
            const float anchor_y = static_cast<float>(b.cell_y * 16 + 16);
            const float obj_height = std::max(b.height_norm, 0.02f) * kShadowHeightWorld;
            const float stretch = std::min(obj_height / tan_elevation, 520.0f);
            const float center_u = static_cast<float>(res.w) * 0.5f;
            for (int py = 0; py < res.h; ++py) {
                const float v_top = static_cast<float>(res.h - py) / static_cast<float>(res.h);
                const float v_bot =
                    static_cast<float>(res.h - py - 1) / static_cast<float>(res.h);
                const float step_world = 0.75f;
                const float seg_len = std::fabs(v_top - v_bot) * stretch;
                const int steps = std::max(1, static_cast<int>(std::ceil(seg_len / step_world)));
                for (int px = 0; px < res.w; ++px) {
                    const int sx = res.ax + px;
                    const int sy = res.ay + py;
                    if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) {
                        continue;
                    }
                    const std::size_t si =
                        (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                    if (sheet.atlas[si + 3] < 96) continue;
                    const float u = static_cast<float>(px) - center_u;
                    for (int k = 0; k <= steps; ++k) {
                        const float f = static_cast<float>(k) / static_cast<float>(steps);
                        const float v = v_top + (v_bot - v_top) * f;
                        const float wx = anchor_x + u + shadow_dir.x * (v * stretch);
                        const float wy = anchor_y + shadow_dir.y * (v * stretch);
                        const int qx = static_cast<int>(wx * 0.5f);
                        const int qy = static_cast<int>(wy * 0.5f);
                        if (qx < 0 || qy < 0 || qx >= width_ || qy >= height_) continue;
                        const std::size_t qi = static_cast<std::size_t>(qy) * width_ + qx;
                        if (receiver_h[qi] > 0.06f) continue;
                        splat_add(coverage, width_, height_, wx, wy, 0.55f);
                    }
                }
            }
        }
    }

    // 4) 确定性模糊：两次 box blur 近似软阴影
    const float soft = std::clamp(sun.softness, 0.0f, 1.0f);
    if (soft > 0.001f) {
        const int r1 = std::max(1, static_cast<int>(std::lround(soft * 4.0f)));
        const int r2 = std::max(1, static_cast<int>(std::lround(soft * 7.0f)));
        box_blur(coverage, width_, height_, r1, true);
        box_blur(coverage, width_, height_, r1, false);
        box_blur(coverage, width_, height_, r2, true);
        box_blur(coverage, width_, height_, r2, false);
    }

    for (std::size_t i = 0; i < coverage.size(); ++i) {
        const float vis = std::clamp(1.0f - coverage[i], 0.0f, 1.0f);
        const std::uint8_t v = static_cast<std::uint8_t>(std::lround(vis * 255.0f));
        pixels_[i * 4 + 0] = v;
        pixels_[i * 4 + 1] = v;
        pixels_[i * 4 + 2] = v;
        pixels_[i * 4 + 3] = 255;
    }
}
} // namespace xstudio
