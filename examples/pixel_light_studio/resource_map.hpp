// pixel_light_studio 元素测试场资源：读取 stardew_import 烘焙的资源图集/图标/元数据
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace xstudio
{
struct SceneLight
{
    float x = 0.0f;
    float y = 0.0f;
    float radius = 80.0f;
    float intensity = 1.0f;
    float warm = 0.7f;
};

struct AtlasResource
{
    std::string name;
    int sheet = 0;
    int ax = 0;
    int ay = 0;
    int w = 0;
    int h = 0;
    int height = 0;
    int occ = 0;
    int water = 0;
    int veg = 0;
    int kind = 0; // 0=地块/精灵 1=灯火工具 2=橡皮工具
    int shape = 0; // 0=贴地 1=竖直 sprite 投影
    int default_height = 0;
    int default_occ = 0;
    int default_veg = 0;
    float normal_strength = 1.0f;
};

struct ResourceSheet
{
    std::string name;   // 原始材质文件名
    std::string prefix; // 生成文件名前缀
    int atlas_w = 0;
    int atlas_h = 0;
    std::vector<std::uint8_t> atlas;
    std::vector<std::uint8_t> mask_atlas;
    std::vector<std::uint8_t> normal_atlas;
    std::vector<std::uint8_t> base_mask_atlas;
    std::vector<std::uint8_t> base_normal_atlas;
};

struct ResourceAtlas
{
    int board_width = 960;
    int board_height = 720;
    std::vector<ResourceSheet> sheets;
    std::vector<AtlasResource> items;
    int default_item_count = 0;
};

inline constexpr int kIconCell = 48;

bool load_resources(const std::filesystem::path& asset_dir, ResourceAtlas& out,
                          std::string& error);
// 默认素材目录探测：COSINE_STARDEW_DIR 优先 再尝试仓库/构建相对路径
std::filesystem::path find_asset_dir();

struct StudioMapLayer
{
    std::string name;
    bool visible = true;
    int width = 0;
    int height = 0;
    std::vector<int> cells; // 资源索引 -1 为空
};

struct StudioMapData
{
    int width = 0;
    int height = 0;
    std::vector<StudioMapLayer> layers;
};

bool load_map_file(const std::filesystem::path& asset_dir, StudioMapData& out,
                   std::string& error);
bool save_resource_override(const std::filesystem::path& asset_dir, const std::string& name,
                            int height, int occ, int veg, float normal_strength);
bool reset_resource_override(const std::filesystem::path& asset_dir, const std::string& name);
bool save_resource_atlas_overrides(const std::filesystem::path& asset_dir,
                                   const ResourceAtlas& resources);
bool save_custom_resources(const std::filesystem::path& asset_dir, const ResourceAtlas& resources);
int find_or_add_resource_rect(ResourceAtlas& resources, int sheet, int sx, int sy, int w, int h);
} // namespace xstudio
