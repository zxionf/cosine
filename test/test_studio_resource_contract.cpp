// 阶段 5.1：pixel_light_studio 资源 override / 自定义资源 / 默认目录契约测试
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

#include "resource_map.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/stat.h>

#if defined(_WIN32)
#include <stdlib.h>
#endif

namespace
{
int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

void set_env(const char* name, const char* value)
{
#if defined(_WIN32)
    _putenv_s(name, value == nullptr ? "" : value);
#else
    if (value == nullptr) unsetenv(name);
    else setenv(name, value, 1);
#endif
}

bool write_png(const std::filesystem::path& path, int w, int h,
               const std::vector<std::uint8_t>& rgba)
{
    std::filesystem::create_directories(path.parent_path());
    return stbi_write_png(path.string().c_str(), w, h, 4, rgba.data(), w * 4) != 0;
}

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
}

std::vector<std::uint8_t> solid_rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                                     std::uint8_t a)
{
    return {r, g, b, a, r, g, b, a, r, g, b, a, r, g, b, a};
}
} // namespace

int main()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_studio_resource_test_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir / "unpacked", ec);
    std::filesystem::create_directories(dir / "pixel_light_sheets", ec);
    check(!ec, "create temp asset dirs");

    const std::filesystem::path base = dir / "pixel_light_sheets";
    check(write_png(dir / "unpacked" / "sheet0.png", 2, 2, solid_rgba(255, 255, 255, 255)),
          "write unpacked sheet");
    const std::vector<std::uint8_t> base_mask = solid_rgba(100, 10, 0, 0);
    const std::vector<std::uint8_t> base_normal = solid_rgba(128, 128, 255, 255);
    check(write_png(base / "s0_masks.png", 2, 2, base_mask), "write default masks");
    check(write_png(base / "s0_normals.png", 2, 2, base_normal), "write default normals");

    const std::vector<std::uint8_t> override_mask = solid_rgba(10, 20, 30, 40);
    const std::vector<std::uint8_t> override_normal = solid_rgba(20, 30, 40, 50);
    check(write_png(base / "s0_masks_override.png", 2, 2, override_mask),
          "write mask override");
    check(write_png(base / "s0_normals_override.png", 2, 2, override_normal),
          "write normal override");

    {
        std::ofstream meta(dir / "pixel_light_resources.txt", std::ios::trunc);
        meta << "1\n"
             << "s0 sheet0.png 2 2\n"
             << "1\n"
             << "tile 0 0 0 1 1 100 200 0 50 0 0\n";
    }
    {
        std::ofstream overrides(dir / "pixel_light_resource_overrides.txt", std::ios::trunc);
        overrides << "tile 150 0 0 0.5\n";
    }
    {
        std::ofstream custom(dir / "pixel_light_custom_resources.txt", std::ios::trunc);
        custom << "1\n"
               << "custom 0 1 0 1 1 77 0 0 0 0 0\n";
    }
    // 默认目录契约所需的 world 文件
    check(write_png(dir / "pixel_light_world_albedo.png", 2, 2, solid_rgba(1, 2, 3, 255)),
          "write world albedo");
    check(write_png(dir / "pixel_light_world_masks.png", 2, 2, solid_rgba(0, 0, 0, 0)),
          "write world masks");

    const auto default_mask_bytes = read_bytes(base / "s0_masks.png");
    const auto default_normal_bytes = read_bytes(base / "s0_normals.png");
    const auto default_meta_bytes = read_bytes(dir / "pixel_light_resources.txt");

    xstudio::ResourceAtlas atlas;
    std::string error;
    check(xstudio::load_resources(dir, atlas, error), "load resources with overrides");
    check(atlas.sheets.size() == 1 && atlas.items.size() == 2,
          "load default + custom resources");
    check(atlas.items[0].name == "tile" && atlas.items[0].height == 150 &&
              atlas.items[0].occ == 0 && std::abs(atlas.items[0].normal_strength - 0.5f) < 1e-5f,
          "scalar override applied");
    check(atlas.items[1].name == "custom" && atlas.items[1].ax == 1 && atlas.items[1].w == 1,
          "custom resource loaded");
    check(atlas.sheets[0].mask_atlas[0] == 10 && atlas.sheets[0].mask_atlas[1] == 20 &&
              atlas.sheets[0].normal_atlas[0] == 20 && atlas.sheets[0].normal_atlas[1] == 30,
          "pixel override priority over default and scalar");
    check(atlas.sheets[0].base_mask_atlas[0] == 100 &&
              atlas.sheets[0].base_normal_atlas[0] == 128,
          "base atlas retained for reset");

    // 保存 override 只写 override 文件 不覆盖默认烘焙
    atlas.items[0].height = 222;
    atlas.sheets[0].mask_atlas = solid_rgba(5, 6, 7, 8);
    atlas.sheets[0].normal_atlas = solid_rgba(9, 10, 11, 12);
    check(xstudio::save_resource_atlas_overrides(dir, atlas), "save pixel overrides");
    check(xstudio::save_resource_override(dir, "tile", 222, 0, 0, 0.75f),
          "save scalar override");
    check(read_bytes(base / "s0_masks.png") == default_mask_bytes &&
              read_bytes(base / "s0_normals.png") == default_normal_bytes,
          "default baked atlas not overwritten by overrides");
    check(read_bytes(dir / "pixel_light_resources.txt") == default_meta_bytes,
          "default resources metadata not overwritten");
    check(std::filesystem::exists(base / "s0_masks_override.png", ec) &&
              std::filesystem::exists(base / "s0_normals_override.png", ec),
          "override png files exist separate from defaults");

    // 重新加载应优先使用 override
    xstudio::ResourceAtlas reloaded;
    check(xstudio::load_resources(dir, reloaded, error), "reload resources");
    check(reloaded.items[0].height == 222 &&
              std::abs(reloaded.items[0].normal_strength - 0.75f) < 1e-5f &&
              reloaded.sheets[0].mask_atlas[0] == 5 &&
              reloaded.sheets[0].mask_atlas[1] == 6 &&
              reloaded.sheets[0].normal_atlas[0] == 9 &&
              reloaded.sheets[0].normal_atlas[1] == 10,
          "reload prioritizes manual overrides");

    // reset 只移除标量 override 不破坏像素 override 和默认文件
    check(xstudio::reset_resource_override(dir, "tile"), "reset scalar override");
    xstudio::ResourceAtlas after_reset;
    check(xstudio::load_resources(dir, after_reset, error), "reload after scalar reset");
    check(after_reset.sheets[0].mask_atlas[0] == 5 &&
              after_reset.sheets[0].base_mask_atlas[0] == 100 &&
              after_reset.items[0].height == 100,
          "pixel override survives scalar reset");

    // 新增框选区域只追加自定义资源 不改默认表
    xstudio::ResourceAtlas before_add = after_reset;
    const int added = xstudio::find_or_add_resource_rect(before_add, 0, 1, 1, 1, 1);
    check(added == static_cast<int>(before_add.items.size()) - 1, "find_or_add appends rect");
    check(xstudio::save_custom_resources(dir, before_add), "save custom resources");
    check(read_bytes(dir / "pixel_light_resources.txt") == default_meta_bytes,
          "custom save keeps default metadata");
    xstudio::ResourceAtlas custom_loaded;
    check(xstudio::load_resources(dir, custom_loaded, error), "load after custom save");
    check(custom_loaded.items.size() == 3, "custom rect persisted");

    // 默认目录契约：COSINE_STARDEW_DIR 指向有效素材目录
    set_env("COSINE_STARDEW_DIR", dir.string().c_str());
    const auto resolved = xstudio::find_asset_dir();
    check(resolved == dir, "find_asset_dir honors COSINE_STARDEW_DIR");
    set_env("COSINE_STARDEW_DIR", nullptr);

    std::filesystem::remove_all(dir, ec);
    if (g_failures != 0) {
        std::fprintf(stderr, "studio resource contract tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("studio resource contract tests passed\n");
    return 0;
}
