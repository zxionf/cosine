#include "resource_map.hpp"

#include <stb_image.h>
#include <stb_image_write.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

namespace xstudio
{
namespace
{
bool load_rgba(const std::filesystem::path& path, int& width, int& height,
               std::vector<std::uint8_t>& pixels)
{
    int channels = 0;
    stbi_uc* raw = stbi_load(path.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (raw == nullptr || width <= 0 || height <= 0) {
        if (raw != nullptr) stbi_image_free(raw);
        return false;
    }
    pixels.assign(raw, raw + static_cast<std::size_t>(width) * height * 4);
    stbi_image_free(raw);
    return true;
}
} // namespace

bool load_resources(const std::filesystem::path& asset_dir, ResourceAtlas& out,
                    std::string& error)
{
    out = ResourceAtlas{};
    std::ifstream in(asset_dir / "pixel_light_resources.txt");
    if (!in) {
        error = "missing pixel_light_resources.txt";
        return false;
    }
    int sheet_count = 0;
    if (!(in >> sheet_count) || sheet_count <= 0 || sheet_count > 64) {
        error = "bad pixel_light_resources.txt sheet count";
        return false;
    }
    const std::filesystem::path sheet_dir = asset_dir / "pixel_light_sheets";
    const std::filesystem::path unpacked_dir = asset_dir / "unpacked";
    for (int si = 0; si < sheet_count; ++si) {
        ResourceSheet sheet;
        if (!(in >> sheet.prefix >> sheet.name >> sheet.atlas_w >> sheet.atlas_h)) {
            error = "bad pixel_light_resources.txt sheet header";
            return false;
        }
        int img_w = 0, img_h = 0;
        if (!load_rgba(unpacked_dir / sheet.name, img_w, img_h, sheet.atlas) ||
            img_w != sheet.atlas_w || img_h != sheet.atlas_h) {
            error = "missing or size mismatch unpacked material: " + sheet.name;
            return false;
        }
        const std::filesystem::path base = sheet_dir / sheet.prefix;
        int mask_w = 0, mask_h = 0;
        if (!load_rgba(base.string() + "_masks.png", mask_w, mask_h, sheet.mask_atlas) ||
            mask_w != sheet.atlas_w || mask_h != sheet.atlas_h) {
            error = "missing sheet masks: " + sheet.prefix;
            return false;
        }
        int normal_w = 0, normal_h = 0;
        if (!load_rgba(base.string() + "_normals.png", normal_w, normal_h,
                       sheet.normal_atlas) ||
            normal_w != sheet.atlas_w || normal_h != sheet.atlas_h) {
            error = "missing sheet normals: " + sheet.prefix;
            return false;
        }
        sheet.base_mask_atlas = sheet.mask_atlas;
        sheet.base_normal_atlas = sheet.normal_atlas;
        out.sheets.push_back(std::move(sheet));
    }

    int count = 0;
    if (!(in >> count) || count <= 0) {
        error = "bad pixel_light_resources.txt resource count";
        return false;
    }
    out.items.clear();
    for (int i = 0; i < count && i < 4096; ++i) {
        AtlasResource r;
        in >> r.name >> r.sheet >> r.ax >> r.ay >> r.w >> r.h >> r.height >> r.occ >>
            r.water >> r.veg >> r.kind;
        if (!in) break;
        if (!(in >> r.shape)) r.shape = 0;
        if (r.sheet < 0 || r.sheet >= static_cast<int>(out.sheets.size())) continue;
        r.default_height = r.height;
        r.default_occ = r.occ;
        r.default_veg = r.veg;
        out.items.push_back(r);
    }
    out.default_item_count = static_cast<int>(out.items.size());

    // 追加手动框选保存的自定义资源
    std::ifstream custom(asset_dir / "pixel_light_custom_resources.txt");
    if (custom) {
        int custom_count = 0;
        if (custom >> custom_count) {
            for (int i = 0; i < custom_count && i < 4096; ++i) {
                AtlasResource r;
                custom >> r.name >> r.sheet >> r.ax >> r.ay >> r.w >> r.h >>
                    r.height >> r.occ >> r.water >> r.veg >> r.kind;
                if (!custom) break;
                if (!(custom >> r.shape)) r.shape = 0;
                if (r.sheet < 0 || r.sheet >= static_cast<int>(out.sheets.size())) {
                    continue;
                }
                r.default_height = r.height;
                r.default_occ = r.occ;
                r.default_veg = r.veg;
                out.items.push_back(r);
            }
        }
    }

    // 加载手动标量 override：更新资源属性与对应 sheet 的遮罩区域
    std::ifstream over(asset_dir / "pixel_light_resource_overrides.txt");
    if (over) {
        std::string name;
        int height = 0, occ = 0, veg = 0;
        float ns = 1.0f;
        while (over >> name >> height >> occ >> veg >> ns) {
            for (auto& item : out.items) {
                if (item.name != name) continue;
                item.height = height;
                item.occ = occ;
                item.veg = veg;
                item.normal_strength = ns;
                if (item.sheet < 0 || item.sheet >= static_cast<int>(out.sheets.size())) break;
                ResourceSheet& sheet = out.sheets[static_cast<std::size_t>(item.sheet)];
                for (int py = 0; py < item.h; ++py) {
                    for (int px = 0; px < item.w; ++px) {
                        const int sx = item.ax + px;
                        const int sy = item.ay + py;
                        if (sx < 0 || sy < 0 || sx >= sheet.atlas_w ||
                            sy >= sheet.atlas_h) continue;
                        const std::size_t i =
                            (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                        if (sheet.atlas[i + 3] == 0) continue;
                        const bool water = sheet.mask_atlas[i + 2] >= 128;
                        sheet.mask_atlas[i + 0] = static_cast<std::uint8_t>(height);
                        sheet.mask_atlas[i + 1] =
                            water ? 0 : static_cast<std::uint8_t>(occ);
                        if (!water) sheet.mask_atlas[i + 2] = 0;
                        sheet.mask_atlas[i + 3] =
                            water ? 0 : static_cast<std::uint8_t>(veg);
                    }
                }
                break;
            }
        }
    }
    // 逐 sheet 的像素级 override 优先于默认烘焙与标量 override
    for (ResourceSheet& sheet : out.sheets) {
        const std::filesystem::path base = sheet_dir / sheet.prefix;
        int ow = 0, oh = 0;
        std::vector<std::uint8_t> tmp;
        if (load_rgba(base.string() + "_masks_override.png", ow, oh, tmp) &&
            ow == sheet.atlas_w && oh == sheet.atlas_h) {
            sheet.mask_atlas = std::move(tmp);
        }
        if (load_rgba(base.string() + "_normals_override.png", ow, oh, tmp) &&
            ow == sheet.atlas_w && oh == sheet.atlas_h) {
            sheet.normal_atlas = std::move(tmp);
        }
    }
    return !out.items.empty() && !out.sheets.empty();
}

namespace
{
struct OverrideRec
{
    int height = 0;
    int occ = 0;
    int veg = 0;
    float normal_strength = 1.0f;
};

std::map<std::string, OverrideRec> read_overrides(const std::filesystem::path& asset_dir)
{
    std::map<std::string, OverrideRec> recs;
    std::ifstream in(asset_dir / "pixel_light_resource_overrides.txt");
    if (!in) return recs;
    std::string name;
    OverrideRec r;
    while (in >> name >> r.height >> r.occ >> r.veg >> r.normal_strength) {
        recs[name] = r;
    }
    return recs;
}

bool write_overrides(const std::filesystem::path& asset_dir,
                     const std::map<std::string, OverrideRec>& recs)
{
    std::ofstream out(asset_dir / "pixel_light_resource_overrides.txt", std::ios::trunc);
    if (!out) return false;
    for (const auto& [name, r] : recs) {
        out << name << ' ' << r.height << ' ' << r.occ << ' ' << r.veg << ' '
            << r.normal_strength << '\n';
    }
    return true;
}
} // namespace

bool save_resource_override(const std::filesystem::path& asset_dir, const std::string& name,
                            int height, int occ, int veg, float normal_strength)
{
    auto recs = read_overrides(asset_dir);
    recs[name] = OverrideRec{height, occ, veg, normal_strength};
    return write_overrides(asset_dir, recs);
}

bool reset_resource_override(const std::filesystem::path& asset_dir, const std::string& name)
{
    auto recs = read_overrides(asset_dir);
    recs.erase(name);
    return write_overrides(asset_dir, recs);
}

bool save_resource_atlas_overrides(const std::filesystem::path& asset_dir,
                                   const ResourceAtlas& resources)
{
    const std::filesystem::path sheet_dir = asset_dir / "pixel_light_sheets";
    std::error_code ec;
    std::filesystem::create_directories(sheet_dir, ec);
    bool ok = true;
    for (const ResourceSheet& sheet : resources.sheets) {
        const std::filesystem::path base = sheet_dir / sheet.prefix;
        const std::string mask_path = base.string() + "_masks_override.png";
        const std::string normal_path = base.string() + "_normals_override.png";
        if (stbi_write_png(mask_path.c_str(), sheet.atlas_w, sheet.atlas_h, 4,
                           sheet.mask_atlas.data(), sheet.atlas_w * 4) == 0) {
            ok = false;
        }
        if (stbi_write_png(normal_path.c_str(), sheet.atlas_w, sheet.atlas_h, 4,
                           sheet.normal_atlas.data(), sheet.atlas_w * 4) == 0) {
            ok = false;
        }
    }
    return ok;
}

bool save_custom_resources(const std::filesystem::path& asset_dir,
                           const ResourceAtlas& resources)
{
    std::ofstream out(asset_dir / "pixel_light_custom_resources.txt", std::ios::trunc);
    if (!out) return false;
    const int count = std::max(0, static_cast<int>(resources.items.size()) -
                                      resources.default_item_count);
    out << count << '\n';
    for (int i = resources.default_item_count;
         i < static_cast<int>(resources.items.size()); ++i) {
        const AtlasResource& r = resources.items[static_cast<std::size_t>(i)];
        out << r.name << ' ' << r.sheet << ' ' << r.ax << ' ' << r.ay << ' ' << r.w
            << ' ' << r.h << ' ' << r.height << ' ' << r.occ << ' ' << r.water << ' '
            << r.veg << ' ' << r.kind << ' ' << r.shape << '\n';
    }
    return true;
}

int find_or_add_resource_rect(ResourceAtlas& resources, int sheet, int sx, int sy, int w,
                              int h)
{
    for (int i = 0; i < static_cast<int>(resources.items.size()); ++i) {
        const AtlasResource& r = resources.items[static_cast<std::size_t>(i)];
        if (r.kind == 0 && r.sheet == sheet && r.ax == sx && r.ay == sy && r.w == w &&
            r.h == h) {
            return i;
        }
    }
    AtlasResource r;
    int id = static_cast<int>(resources.items.size());
    do {
        char name[32];
        std::snprintf(name, sizeof(name), "框选%d", id);
        r.name = name;
        bool exists = false;
        for (const auto& item : resources.items) {
            if (item.name == r.name) {
                exists = true;
                break;
            }
        }
        if (exists) ++id;
        else break;
    } while (true);
    r.sheet = sheet;
    r.ax = sx;
    r.ay = sy;
    r.w = w;
    r.h = h;
    r.kind = 0;
    r.shape = 0;
    resources.items.push_back(r);
    return static_cast<int>(resources.items.size()) - 1;
}

std::filesystem::path find_asset_dir()
{
    const auto file_exists = [](const std::filesystem::path& path) {
        std::error_code ec;
        return std::filesystem::is_regular_file(path, ec);
    };
    std::vector<std::filesystem::path> candidates;
    if (const char* env = std::getenv("COSINE_STARDEW_DIR")) {
        if (env[0] != '\0') {
            candidates.emplace_back(env);
            candidates.emplace_back(std::filesystem::path(env) / "pixel_light_studio/stardew");
        }
    }
    candidates.emplace_back("build/pixel_light_studio/stardew");
    candidates.emplace_back("pixel_light_studio/stardew");
    candidates.emplace_back("../pixel_light_studio/stardew");
    candidates.emplace_back("../../build/pixel_light_studio/stardew");
    for (const auto& dir : candidates) {
        if (file_exists(dir / "pixel_light_world_albedo.png") &&
            file_exists(dir / "pixel_light_world_masks.png")) {
            return dir;
        }
    }
    return {};
}

bool load_map_file(const std::filesystem::path& asset_dir, StudioMapData& out, std::string& error)
{
    std::ifstream in(asset_dir / "pixel_light_map.txt");
    if (!in) {
        error = "missing pixel_light_map.txt: run stardew_import first";
        return false;
    }
    int layer_count = 0;
    in >> out.width >> out.height >> layer_count;
    if (!in || out.width <= 0 || out.height <= 0 || layer_count <= 0) {
        error = "bad pixel_light_map.txt header";
        return false;
    }
    out.layers.clear();
    for (int li = 0; li < layer_count; ++li) {
        StudioMapLayer layer;
        int visible = 1;
        in >> layer.name >> visible >> layer.width >> layer.height;
        if (!in) {
            error = "bad pixel_light_map.txt layer";
            return false;
        }
        layer.visible = visible != 0;
        layer.cells.resize(static_cast<std::size_t>(layer.width) * layer.height, -1);
        for (std::size_t i = 0; i < layer.cells.size(); ++i) {
            if (!(in >> layer.cells[i])) {
                error = "bad pixel_light_map.txt cells";
                return false;
            }
        }
        out.layers.push_back(std::move(layer));
    }
    return true;
}
} // namespace xstudio
