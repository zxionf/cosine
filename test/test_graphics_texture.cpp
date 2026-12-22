// 纹理槽生命周期与句柄契约
//
// 锁住四件事：
//   1. 句柄编解码：槽号 + 世代；越界槽位不再静默夹到最后一格
//   2. 创建/销毁：槽位被回收后重新分配时世代 +1 旧句柄失效（不会画成别人的图）
//   3. 失效句柄落到占位棋盘而不是新图（用像素证明）
//   4. 分配器能撑满 253 个槽 而不是 14 个；槽满返回 kNoTexture
// 需要 Vulkan 环境；无设备时 skip。
#include "graphics/drawable.hpp"
#include "graphics/shapes/sprite.hpp"
#include "graphics/texture.hpp"
#include "xel_application.hpp"

#include <cstdio>
#include <vector>

namespace
{
using namespace xel;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

// 一张纯色图（w×h 全填同一个颜色）
std::vector<unsigned char> solid(std::uint32_t width, std::uint32_t height, unsigned char r,
                                 unsigned char g, unsigned char b)
{
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        pixels[i + 0] = r;
        pixels[i + 1] = g;
        pixels[i + 2] = b;
        pixels[i + 3] = 255;
    }
    return pixels;
}

struct Quad final : graphics::Drawable
{
    graphics::TextureHandle handle = graphics::kWhiteTexture;
    void append_to(graphics::DrawList& list) const override
    {
        graphics::Sprite{0.0f, 0.0f, 64.0f, 64.0f, handle}
            .append_to(list);
    }
    graphics::TextureHandle texture() const override { return handle; }
};

// 采到画面上一点的 RGB（离屏目标是 sRGB 编码过的 这里只比相对大小）
struct Rgb
{
    int r = 0;
    int g = 0;
    int b = 0;
};

Rgb sample(const std::vector<unsigned char>& pixels, std::uint32_t size)
{
    // 取在 64×64 四边形内部（逻辑坐标 (0,0)-(64,64) → 像素四分之一处）
    const std::uint32_t pos = size / 4;
    const std::size_t i = (static_cast<std::size_t>(pos) * size + pos) * 4;
    if (i + 2 >= pixels.size()) return {};
    return {pixels[i], pixels[i + 1], pixels[i + 2]};
}

Rgb sample_at(const std::vector<unsigned char>& pixels, std::uint32_t size,
              std::uint32_t x, std::uint32_t y)
{
    if (x >= size || y >= size) return {};
    const std::size_t i = (static_cast<std::size_t>(y) * size + x) * 4;
    if (i + 2 >= pixels.size()) return {};
    return {pixels[i], pixels[i + 1], pixels[i + 2]};
}

void test_handle_encoding()
{
    using namespace graphics;
    check(kWhiteTexture == 1, "white handle is 1");
    check(kFontTexture == 2, "font handle is 2");
    check(kPlaceholderTexture == 3, "placeholder handle is 3");
    check(image_handle(0) == 4, "first image handle is 4");

    const TextureHandle handle = make_texture_handle(37, 9);
    check(texture_handle_slot(handle) == 37, "slot round-trips");
    check(texture_handle_generation(handle) == 9, "generation round-trips");
    check(is_image_handle(handle), "image slot is an image handle");
    check(!is_image_handle(kFontTexture), "font slot is not an image handle");

    // 越界不再夹到最后一格：直接变成无效句柄
    check(make_texture_handle(kMaxTextureSlots, 0) == kNoTexture, "slot out of range is rejected");
    check(!is_valid_texture_handle(kNoTexture), "zero handle is invalid");
    check(texture_handle_slot(kNoTexture) == kMaxTextureSlots, "zero handle has no slot");
    check(kMaxImageSlots == kMaxTextureSlots - kFirstImageSlot, "image slot budget");
    check(kMaxImageSlots > 200, "slot budget is no longer 14");
}

void test_recycle_invalidates_old_handle(xel::backend::vulkan::Renderer& renderer,
                                         std::uint32_t size)
{
    const auto red = solid(8, 8, 255, 0, 0);
    const auto blue = solid(8, 8, 0, 0, 255);

    const auto first = renderer.create_texture(8, 8, red.data(), graphics::TextureFormat::Srgb,
                                               graphics::TextureWrap::Clamp);
    check(first != graphics::kNoTexture, "create_texture returns a handle");

    // 销毁后槽位回到空闲表 下一次分配很可能拿到同一个槽 但世代不同
    check(renderer.destroy_texture(first), "destroy_texture accepts a live handle");
    const auto second = renderer.create_texture(8, 8, blue.data(), graphics::TextureFormat::Srgb,
                                                graphics::TextureWrap::Clamp);
    check(second != graphics::kNoTexture, "second create_texture returns a handle");
    check(graphics::texture_handle_slot(first) == graphics::texture_handle_slot(second),
          "the freed slot is reused first");
    check(graphics::texture_handle_generation(first) !=
              graphics::texture_handle_generation(second),
          "reused slot bumps the generation so the old handle is distinguishable");

    // 旧句柄应当画成 8×8 占位棋盘（灰）而不是新上传的蓝
    Quad drawable;
    drawable.handle = first;
    const auto stale = renderer.capture(drawable, size, size);
    drawable.handle = second;
    const auto fresh = renderer.capture(drawable, size, size);
    if (stale.empty() || fresh.empty()) {
        std::printf("skip: capture returned empty\n");
        return;
    }

    const Rgb stale_px = sample(stale, size);
    const Rgb fresh_px = sample(fresh, size);
    check(fresh_px.b > fresh_px.r + 40, "live handle samples the uploaded blue texture");
    check(!(stale_px.b > stale_px.r + 40), "stale handle does not sample the new texture");
    check(std::abs(stale_px.r - stale_px.b) < 30, "stale handle falls back to the grey checker");

    renderer.destroy_texture(second);
}

void test_slot_budget(xel::backend::vulkan::Renderer& renderer)
{
    const auto pixels = solid(2, 2, 10, 20, 30);
    std::vector<graphics::TextureHandle> handles;
    handles.reserve(graphics::kMaxImageSlots);

    bool all_ok = true;
    for (std::uint32_t i = 0; i < graphics::kMaxImageSlots; ++i) {
        const auto handle = renderer.create_texture(2, 2, pixels.data(),
                                                    graphics::TextureFormat::Unorm,
                                                    graphics::TextureWrap::Repeat);
        if (handle == graphics::kNoTexture) {
            all_ok = false;
            break;
        }
        handles.push_back(handle);
    }
    check(all_ok, "the full image slot budget can be allocated");
    check(handles.size() == graphics::kMaxImageSlots, "allocated as many slots as promised");
    check(renderer.live_texture_count() == graphics::kMaxImageSlots, "live count matches");

    // 槽满时明确失败 而不是覆盖别人
    const auto overflow = renderer.create_texture(2, 2, pixels.data(),
                                                  graphics::TextureFormat::Unorm,
                                                  graphics::TextureWrap::Repeat);
    check(overflow == graphics::kNoTexture, "creating past the budget returns kNoTexture");

    // 每个句柄都是唯一的（世代 + 槽号 不重复）
    bool unique = true;
    for (std::size_t i = 0; i < handles.size() && unique; ++i) {
        for (std::size_t j = i + 1; j < handles.size(); ++j) {
            if (handles[i] == handles[j]) unique = false;
        }
    }
    check(unique, "all live handles are distinct");

    for (const auto handle : handles) renderer.destroy_texture(handle);
    check(renderer.live_texture_count() == 0, "destroying everything returns to zero live slots");

    // 全部释放后还能重新分配（空闲表被完整回收）
    const auto again = renderer.create_texture(2, 2, pixels.data(), graphics::TextureFormat::Unorm,
                                               graphics::TextureWrap::Repeat);
    check(again != graphics::kNoTexture, "slots are reusable after teardown");
    renderer.destroy_texture(again);
}

void test_destroy_is_idempotent(xel::backend::vulkan::Renderer& renderer)
{
    const auto pixels = solid(4, 4, 200, 100, 50);
    const auto handle = renderer.create_texture(4, 4, pixels.data(),
                                                graphics::TextureFormat::Srgb,
                                                graphics::TextureWrap::Clamp);
    check(handle != graphics::kNoTexture, "texture created");
    check(renderer.destroy_texture(handle), "first destroy succeeds");
    check(!renderer.destroy_texture(handle), "second destroy is rejected (already gone)");
    check(!renderer.destroy_texture(graphics::kWhiteTexture), "system slots cannot be destroyed");
    check(!renderer.destroy_texture(graphics::kNoTexture), "zero handle cannot be destroyed");
    check(!renderer.destroy_texture(graphics::make_texture_handle(graphics::kFirstImageSlot + 999, 0)),
          "out-of-range handle cannot be destroyed");
}

// 非 2 的幂尺寸要正确生成 mip 链（否则 create 时会报校验错 / 采样偏黑）
void test_mipmaps_do_not_fail(xel::backend::vulkan::Renderer& renderer, std::uint32_t size)
{
    for (const auto [w, h] : {std::pair{8u, 8u}, {64u, 32u}, {33u, 17u}, {1u, 1u}}) {
        const auto pixels = solid(w, h, 255, 255, 255);
        const auto handle = renderer.create_texture(w, h, pixels.data(),
                                                    graphics::TextureFormat::Srgb,
                                                    graphics::TextureWrap::Repeat);
        check(handle != graphics::kNoTexture, "odd-sized texture uploads with a mip chain");
        Quad drawable;
        drawable.handle = handle;
        const auto captured = renderer.capture(drawable, size, size);
        if (!captured.empty()) {
            const Rgb px = sample(captured, size);
            check(px.r > 200 && px.g > 200 && px.b > 200, "white texture stays white through mips");
        }
        renderer.destroy_texture(handle);
    }
}
// 过滤方式按纹理槽归属：像素图 Nearest 普通图片 Linear 在同一绘制路径下结果不同
void test_slot_filter_ownership(xel::backend::vulkan::Renderer& renderer, std::uint32_t size)
{
    std::vector<unsigned char> pixels(2 * 1 * 4);
    pixels[0] = 255;
    pixels[1] = 0;
    pixels[2] = 0;
    pixels[3] = 255;
    pixels[4] = 0;
    pixels[5] = 0;
    pixels[6] = 255;
    pixels[7] = 255;

    const float old_scale = renderer.scale();
    renderer.set_scale(1.0f);
    const auto nearest = renderer.create_texture(
        2, 1, pixels.data(), graphics::TextureFormat::Srgb, graphics::TextureWrap::Clamp,
        graphics::texture_filter_for(graphics::TextureUsage::PixelArt));
    const auto linear = renderer.create_texture(
        2, 1, pixels.data(), graphics::TextureFormat::Srgb, graphics::TextureWrap::Clamp,
        graphics::texture_filter_for(graphics::TextureUsage::Picture));
    Quad q;
    q.handle = nearest;
    const auto near_img = renderer.capture(q, size, size);
    q.handle = linear;
    const auto lin_img = renderer.capture(q, size, size);
    renderer.set_scale(old_scale);

    // 逻辑 x=24/64 → uv.x≈0.38：Nearest 纯红 Linear 混入约 25% 蓝
    const std::uint32_t sx = size * 3 / 16;
    const std::uint32_t sy = size / 4;
    const Rgb np = sample_at(near_img, size, sx, sy);
    const Rgb lp = sample_at(lin_img, size, sx, sy);
    check(np.r > 180 && np.b < 30, "nearest pixel texture picks one texel");
    check(lp.r > 120 && lp.b > 30, "linear picture texture blends texels");

    renderer.destroy_texture(nearest);
    renderer.destroy_texture(linear);
}
} // namespace

int main()
{
    try {
        xel::Application app{{128, 128, "texture lifecycle"}};
        auto& renderer = app.renderer();
        test_handle_encoding();
        test_recycle_invalidates_old_handle(renderer, 128);
        test_slot_budget(renderer);
        test_destroy_is_idempotent(renderer);
        test_mipmaps_do_not_fail(renderer, 128);
        test_slot_filter_ownership(renderer, 128);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return g_failures == 0 ? 0 : 1;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("texture lifecycle tests passed\n");
    return 0;
}
