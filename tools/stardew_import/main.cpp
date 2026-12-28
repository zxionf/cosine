// stardew_import：解析 xnbcli 解包后的 xTile TBIN 地图 烘焙 2D 光照 demo 用的世界纹理
// 只重写默认烘焙产物 不覆盖 *_override.png / pixel_light_resource_overrides.txt /
// pixel_light_custom_resources.txt 等手动编辑文件
// 用法：stardew_import [unpacked_dir] [output_dir]
// 默认：build/pixel_light_studio/stardew/unpacked  build/pixel_light_studio/stardew

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
class Reader
{
public:
    explicit Reader(std::vector<std::uint8_t> data) : data_(std::move(data)) {}

    std::size_t pos() const { return pos_; }
    bool eof() const { return pos_ >= data_.size(); }

    std::uint8_t u8()
    {
        if (pos_ + 1 > data_.size()) throw std::runtime_error("unexpected EOF");
        return data_[pos_++];
    }
    std::uint8_t peek_u8() const
    {
        if (pos_ + 1 > data_.size()) throw std::runtime_error("unexpected EOF");
        return data_[pos_];
    }
    std::uint32_t u32()
    {
        if (pos_ + 4 > data_.size()) throw std::runtime_error("unexpected EOF");
        const std::uint32_t v = static_cast<std::uint32_t>(data_[pos_]) |
                                (static_cast<std::uint32_t>(data_[pos_ + 1]) << 8) |
                                (static_cast<std::uint32_t>(data_[pos_ + 2]) << 16) |
                                (static_cast<std::uint32_t>(data_[pos_ + 3]) << 24);
        pos_ += 4;
        return v;
    }
    std::string str()
    {
        const std::uint32_t len = u32();
        if (len > 1u << 20 || pos_ + len > data_.size()) throw std::runtime_error("bad string");
        std::string s(reinterpret_cast<const char*>(data_.data() + pos_), len);
        pos_ += len;
        return s;
    }
    void skip(std::size_t count)
    {
        if (pos_ + count > data_.size()) throw std::runtime_error("unexpected EOF");
        pos_ += count;
    }

private:
    std::vector<std::uint8_t> data_;
    std::size_t pos_ = 0;
};

std::vector<std::uint8_t> read_file(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Property
{
    std::string key;
    std::string value;
    bool truthy = false;
};

Property read_property(Reader& reader)
{
    Property prop;
    prop.key = reader.str();
    const std::uint8_t type = reader.u8();
    switch (type) {
        case 0: {
            const bool v = reader.u8() != 0;
            prop.value = v ? "T" : "";
            prop.truthy = v;
            break;
        }
        case 1: {
            const std::uint32_t v = reader.u32();
            prop.value = std::to_string(v);
            prop.truthy = v != 0;
            break;
        }
        case 2: {
            const std::uint32_t raw = reader.u32();
            float v = 0.0f;
            std::memcpy(&v, &raw, sizeof(v));
            prop.value = std::to_string(v);
            prop.truthy = v != 0.0f;
            break;
        }
        case 3: {
            prop.value = reader.str();
            prop.truthy = !prop.value.empty() && prop.value != "F" && prop.value != "false" &&
                          prop.value != "0";
            break;
        }
        default:
            throw std::runtime_error("unknown property type " + std::to_string(type));
    }
    return prop;
}

std::vector<Property> read_properties(Reader& reader)
{
    const std::uint32_t count = reader.u32();
    if (count > 100000) throw std::runtime_error("property count too large");
    std::vector<Property> props;
    props.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) props.push_back(read_property(reader));
    return props;
}

struct TileSheet
{
    std::string id;
    std::string description;
    std::string source;
    int width = 0;
    int height = 0;
    int tile_width = 0;
    int tile_height = 0;
    std::string png_path;
    std::vector<std::uint8_t> pixels;
    int png_w = 0;
    int png_h = 0;
    // tile_index -> flag 名 -> 原始值字符串 (Water/Type 等)
    std::unordered_map<int, std::unordered_map<std::string, std::string>> tile_flags;
};

struct TileRef
{
    std::string sheet_id;
    int index = -1;
};

struct Layer
{
    std::string name;
    bool visible = true;
    int width = 0;
    int height = 0;
    int tile_width = 0;
    int tile_height = 0;
    std::vector<Property> properties;
    std::vector<TileRef> tiles;
};

struct MapData
{
    int width = 0;
    int height = 0;
    std::vector<TileSheet> sheets;
    std::vector<Layer> layers;
};

MapData parse_map(const std::filesystem::path& tbin_path)
{
    Reader reader{read_file(tbin_path)};
    const char magic[6] = {'t', 'B', 'I', 'N', '1', '0'};
    for (char c : magic) {
        if (reader.u8() != static_cast<std::uint8_t>(c)) throw std::runtime_error("not tBIN10");
    }
    reader.skip(8); // 版本 / 保留字段
    const auto map_props = read_properties(reader);
    (void)map_props;

    MapData map;
    const std::uint32_t sheet_count = reader.u32();
    if (sheet_count == 0 || sheet_count > 64) throw std::runtime_error("bad sheet count");
    map.sheets.reserve(sheet_count);
    for (std::uint32_t i = 0; i < sheet_count; ++i) {
        TileSheet sheet;
        sheet.id = reader.str();
        sheet.description = reader.str();
        sheet.source = reader.str();
        sheet.width = static_cast<int>(reader.u32());
        sheet.height = static_cast<int>(reader.u32());
        sheet.tile_width = static_cast<int>(reader.u32());
        sheet.tile_height = static_cast<int>(reader.u32());
        reader.skip(16); // margin / spacing / 两个保留整数
        const auto props = read_properties(reader);
        for (const Property& prop : props) {
            if (prop.key.rfind("@TileIndex@", 0) != 0) continue;
            const std::size_t sep = prop.key.find('@', 11);
            if (sep == std::string::npos) continue;
            const int tile_index = std::atoi(prop.key.substr(11, sep - 11).c_str());
            const std::string flag = prop.key.substr(sep + 1);
            sheet.tile_flags[tile_index][flag] = prop.value;
        }
        map.sheets.push_back(std::move(sheet));
    }

    const std::uint32_t layer_count = reader.u32();
    if (layer_count == 0 || layer_count > 64) throw std::runtime_error("bad layer count");
    map.layers.reserve(layer_count);
    for (std::uint32_t li = 0; li < layer_count; ++li) {
        Layer layer;
        layer.name = reader.str();
        const std::uint8_t visible = reader.u8();
        layer.visible = visible != 0;
        reader.skip(4);
        layer.width = static_cast<int>(reader.u32());
        layer.height = static_cast<int>(reader.u32());
        layer.tile_width = static_cast<int>(reader.u32());
        layer.tile_height = static_cast<int>(reader.u32());
        layer.properties = read_properties(reader);
        map.width = std::max(map.width, layer.width);
        map.height = std::max(map.height, layer.height);
        layer.tiles.assign(static_cast<std::size_t>(layer.width * layer.height), TileRef{});

        const std::size_t total = static_cast<std::size_t>(layer.width) * layer.height;
        std::size_t placed = 0;
        std::string current_sheet;
        while (placed < total) {
            const std::uint8_t cmd = reader.u8();
            if (cmd == 'T') {
                current_sheet = reader.str();
            } else if (cmd == 'S') {
                const int tile_index = static_cast<int>(reader.u32());
                reader.u8(); // 附加 tile 标记（当前未用）
                read_properties(reader); // 内联 tile 属性（当前未用）
                if (placed >= total) throw std::runtime_error("tile overflow");
                layer.tiles[placed++] = TileRef{current_sheet, tile_index};
            } else if (cmd == 'N') {
                const std::uint32_t count = reader.u32();
                if (count > total - placed) throw std::runtime_error("skip overflow");
                placed += count;
            } else if (cmd == 'A') {
                reader.u32(); // 动画组索引（当前未用）
                const std::uint32_t frame_count = reader.u32();
                std::string anim_sheet = current_sheet;
                if (reader.peek_u8() == 'T') {
                    reader.u8();
                    anim_sheet = reader.str();
                }
                int first_frame = -1;
                for (std::uint32_t f = 0; f < frame_count; ++f) {
                    if (reader.u8() != 'S') throw std::runtime_error("bad animation frame");
                    const int frame_index = static_cast<int>(reader.u32());
                    reader.u8();
                    read_properties(reader);
                    if (first_frame < 0) first_frame = frame_index;
                }
                read_properties(reader); // 动画 tile 内联属性
                if (placed >= total) throw std::runtime_error("animated tile overflow");
                layer.tiles[placed++] = TileRef{anim_sheet, first_frame};
            } else {
                std::fprintf(stderr, "layer '%s' placed=%zu/%zu pos=%zu cmd=0x%02x\n",
                             layer.name.c_str(), placed, total, reader.pos() - 1, cmd);
                throw std::runtime_error("unknown tile command 0x" + std::to_string(cmd));
            }
        }
        std::printf("layer %-14s %dx%d tiles visible=%d stream_end=%zu\n", layer.name.c_str(),
                    layer.width, layer.height, layer.visible ? 1 : 0, reader.pos());
        map.layers.push_back(std::move(layer));
    }
    std::printf("map %dx%d sheets=%zu layers=%zu\n", map.width, map.height, map.sheets.size(),
                map.layers.size());
    return map;
}

std::uint8_t blend_channel(std::uint8_t dst, std::uint8_t src, int alpha)
{
    return static_cast<std::uint8_t>((static_cast<int>(dst) * (255 - alpha) +
                                      static_cast<int>(src) * alpha) / 255);
}

bool layer_is_ground(const std::string& name)
{
    return name == "Back" || name == "Paths";
}

float layer_height(const std::string& name)
{
    if (name == "Buildings") return 0.55f;
    if (name == "Front") return 0.80f;
    if (name == "AlwaysFront" || name == "AlwaysFront2") return 0.95f;
    return 0.0f;
}

const TileSheet* find_sheet(const MapData& map, const std::string& id)
{
    for (const TileSheet& sheet : map.sheets) {
        if (sheet.id == id) return &sheet;
    }
    return nullptr;
}

// 16x16 瓦片像素
using TileImg = std::array<std::uint8_t, 16 * 16 * 4>;

bool extract_tile(const TileSheet& sheet, int index, TileImg& out, int* coverage = nullptr)
{
    const int cols = sheet.png_w / sheet.tile_width;
    const int rows = sheet.png_h / sheet.tile_height;
    if (cols <= 0 || rows <= 0) return false;
    const int sx = index % cols;
    const int sy = index / cols;
    if (sx < 0 || sx >= cols || sy < 0 || sy >= rows) return false;
    int opaque = 0;
    for (int py = 0; py < 16; ++py) {
        for (int px = 0; px < 16; ++px) {
            const int gx = sx * sheet.tile_width + px;
            const int gy = sy * sheet.tile_height + py;
            if (gx < 0 || gx >= sheet.png_w || gy < 0 || gy >= sheet.png_h) continue;
            const std::size_t si =
                (static_cast<std::size_t>(gy) * sheet.png_w + gx) * 4;
            const std::size_t di = (static_cast<std::size_t>(py) * 16 + px) * 4;
            for (int c = 0; c < 4; ++c) out[di + c] = sheet.pixels[si + c];
            if (sheet.pixels[si + 3] > 64) ++opaque;
        }
    }
    if (coverage != nullptr) *coverage = opaque;
    return opaque > 0;
}

struct Sprite
{
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> px;
};

Sprite load_sprite(const std::filesystem::path& path)
{
    int w = 0, h = 0, channels = 0;
    stbi_uc* raw = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
    if (raw == nullptr) throw std::runtime_error("cannot load unpacked asset " + path.string());
    Sprite s;
    s.w = w;
    s.h = h;
    s.px.assign(raw, raw + static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(raw);
    return s;
}

Sprite crop_sprite(const Sprite& src, int x, int y, int w, int h)
{
    Sprite out;
    out.w = w;
    out.h = h;
    out.px.assign(static_cast<std::size_t>(w) * h * 4, 0);
    for (int py = 0; py < h; ++py) {
        for (int px = 0; px < w; ++px) {
            const int sx = x + px;
            const int sy = y + py;
            if (sx < 0 || sy < 0 || sx >= src.w || sy >= src.h) continue;
            const std::size_t si = (static_cast<std::size_t>(sy) * src.w + sx) * 4;
            const std::size_t di = (static_cast<std::size_t>(py) * w + px) * 4;
            for (int c = 0; c < 4; ++c) out.px[di + c] = src.px[si + c];
        }
    }
    return out;
}

bool flag_is_true(const TileSheet& sheet, int index, const char* flag)
{
    const auto it = sheet.tile_flags.find(index);
    if (it == sheet.tile_flags.end()) return false;
    const auto vit = it->second.find(flag);
    if (vit == it->second.end()) return false;
    const std::string& v = vit->second;
    return v == "T" || v == "true" || v == "1" || v == "True";
}

bool flag_is_value(const TileSheet& sheet, int index, const char* flag, const char* value)
{
    const auto it = sheet.tile_flags.find(index);
    if (it == sheet.tile_flags.end()) return false;
    const auto vit = it->second.find(flag);
    return vit != it->second.end() && vit->second == value;
}

bool pixel_is_water(int r, int g, int b, int a)
{
    (void)g;
    return a > 0 && b > r + 8;
}

constexpr int kWaterDepthByte = 107; // 约 0.42 水深默认值

struct ImportedLightRec
{
    float x;
    float y;
    float r;
    float i;
    float warm;
};

// 用真实地图瓦片和星露谷素材烘焙元素测试场纹理
[[maybe_unused]] void bake_preview(const MapData& map, const std::filesystem::path& input_dir,
                const std::filesystem::path& output_dir)
{
    TileImg grass_tile{}, dirt_tile{}, path_tile{}, water_tile{}, wall_tile{};
    bool have_grass = false, have_dirt = false, have_path = false, have_water = false,
         have_wall = false;
    for (const Layer& layer : map.layers) {
        for (const TileRef& ref : layer.tiles) {
            if (ref.index < 0) continue;
            const TileSheet* sheet = find_sheet(map, ref.sheet_id);
            if (sheet == nullptr) continue;
            int coverage = 0;
            if (layer.name == "Back") {
                if (!have_water && flag_is_true(*sheet, ref.index, "Water") &&
                    extract_tile(*sheet, ref.index, water_tile, &coverage) && coverage > 160) {
                    have_water = true;
                }
                if (!have_grass && flag_is_value(*sheet, ref.index, "Type", "Grass") &&
                    extract_tile(*sheet, ref.index, grass_tile, &coverage) && coverage > 160) {
                    have_grass = true;
                }
                if (!have_dirt && flag_is_value(*sheet, ref.index, "Type", "Dirt") &&
                    extract_tile(*sheet, ref.index, dirt_tile, &coverage) && coverage > 160) {
                    have_dirt = true;
                }
            } else if (layer.name == "Paths") {
                if (!have_path && extract_tile(*sheet, ref.index, path_tile, &coverage) &&
                    coverage > 120) {
                    have_path = true;
                }
            } else if (layer.name == "Buildings") {
                if (!have_wall && extract_tile(*sheet, ref.index, wall_tile, &coverage) &&
                    coverage > 180) {
                    have_wall = true;
                }
            }
        }
    }
    if (!have_grass) throw std::runtime_error("preview: missing Type=Grass tile");
    if (!have_dirt) throw std::runtime_error("preview: missing Type=Dirt tile");
    if (!have_path) throw std::runtime_error("preview: missing Paths layer tile");
    if (!have_water) throw std::runtime_error("preview: missing Water tile");
    if (!have_wall) throw std::runtime_error("preview: missing Buildings layer tile");

    const Sprite tree_sheet = load_sprite(input_dir / "tree1_spring.png");
    const Sprite grass_sheet = load_sprite(input_dir / "grass.png");
    const Sprite house_sheet = load_sprite(input_dir / "houses.png");
    const Sprite craftables = load_sprite(input_dir / "Craftables.png");
    const Sprite tree_sprite = crop_sprite(tree_sheet, 0, 0, 48, 80);
    const Sprite house_sprite = crop_sprite(house_sheet, 16, 0, 144, 160);
    const Sprite torch_sprite = crop_sprite(craftables, 32, 32, 16, 32);

    constexpr int pad = 256;
    constexpr int margin = 48;
    constexpr int gap = 48;
    constexpr int cols = 4;
    constexpr int rows = 3;
    const int pw = margin * 2 + cols * pad + (cols - 1) * gap;
    const int ph = margin * 2 + rows * pad + (rows - 1) * gap;
    std::vector<std::uint8_t> albedo(static_cast<std::size_t>(pw) * ph * 4, 0);
    std::vector<std::uint8_t> masks(static_cast<std::size_t>(pw) * ph * 4, 0);
    for (std::size_t i = 0; i < albedo.size(); i += 4) {
        albedo[i + 0] = 22;
        albedo[i + 1] = 24;
        albedo[i + 2] = 30;
        albedo[i + 3] = 255;
    }

    auto put = [&](int x, int y, int r, int g, int b, int height, int occ, int water,
                   int veg) {
        if (x < 0 || y < 0 || x >= pw || y >= ph) return;
        const std::size_t i = (static_cast<std::size_t>(y) * pw + x) * 4;
        albedo[i + 0] = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
        albedo[i + 1] = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
        albedo[i + 2] = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
        albedo[i + 3] = 255;
        masks[i + 0] = static_cast<std::uint8_t>(std::clamp(height, 0, 255));
        masks[i + 1] = static_cast<std::uint8_t>(std::clamp(occ, 0, 255));
        masks[i + 2] = static_cast<std::uint8_t>(std::clamp(water, 0, 255));
        masks[i + 3] = static_cast<std::uint8_t>(std::clamp(veg, 0, 255));
    };
    auto tile_pixel = [&](const TileImg& tile, int lx, int ly, int* r, int* g, int* b,
                          int* a) {
        const int px = ((lx % 16) + 16) % 16;
        const int py = ((ly % 16) + 16) % 16;
        const std::size_t i = (static_cast<std::size_t>(py) * 16 + px) * 4;
        *r = tile[i];
        *g = tile[i + 1];
        *b = tile[i + 2];
        *a = tile[i + 3];
    };
    auto fill_tile = [&](const TileImg& tile, int x0, int y0, int x1, int y1, int height,
                         int occ, int water, int veg, float shade = 1.0f) {
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                if (x < 0 || y < 0 || x >= pw || y >= ph) continue;
                int r = 0, g = 0, b = 0, a = 0;
                tile_pixel(tile, x - x0, y - y0, &r, &g, &b, &a);
                if (a < 64) continue;
                const std::size_t i = (static_cast<std::size_t>(y) * pw + x) * 4;
                const float af = static_cast<float>(a) / 255.0f;
                const int dr = albedo[i], dg = albedo[i + 1], db = albedo[i + 2];
                const int nr = static_cast<int>((r * af + dr * (1.0f - af)) * shade);
                const int ng = static_cast<int>((g * af + dg * (1.0f - af)) * shade);
                const int nb = static_cast<int>((b * af + db * (1.0f - af)) * shade);
                put(x, y, nr, ng, nb, height, occ, water, veg);
            }
        }
    };
    auto fill_grass = [&](int ox, int oy, int w, int h) {
        fill_tile(grass_tile, ox, oy, ox + w, oy + h, 0, 0, 0, 255);
    };
    auto blit = [&](const Sprite& s, int x0, int y0, int height, bool occluder,
                    bool occ_from_alpha, int veg = 0) {
        for (int py = 0; py < s.h; ++py) {
            for (int px = 0; px < s.w; ++px) {
                const int x = x0 + px;
                const int y = y0 + py;
                if (x < 0 || y < 0 || x >= pw || y >= ph) continue;
                const std::size_t si = (static_cast<std::size_t>(py) * s.w + px) * 4;
                const int a = s.px[si + 3];
                if (a < 16) continue;
                const std::size_t di = (static_cast<std::size_t>(y) * pw + x) * 4;
                const float af = static_cast<float>(a) / 255.0f;
                const int r = static_cast<int>(s.px[si] * af + albedo[di] * (1.0f - af));
                const int g = static_cast<int>(s.px[si + 1] * af + albedo[di + 1] * (1.0f - af));
                const int b = static_cast<int>(s.px[si + 2] * af + albedo[di + 2] * (1.0f - af));
                const int occ_val = occluder ? (occ_from_alpha ? a : 255) : 0;
                put(x, y, r, g, b, height, occ_val, 0, veg);
            }
        }
    };
    auto pad_origin = [&](int index, int& ox, int& oy) {
        ox = margin + (index % cols) * (pad + gap);
        oy = margin + (index / cols) * (pad + gap);
    };
    auto draw_pond = [&](int ox, int oy, float cx, float cy, float rx, float ry) {
        const int x0 = static_cast<int>(cx - rx * 1.25f);
        const int x1 = static_cast<int>(cx + rx * 1.25f);
        const int y0 = static_cast<int>(cy - ry * 1.25f);
        const int y1 = static_cast<int>(cy + ry * 1.25f);
        for (int ly = y0; ly <= y1; ++ly) {
            for (int lx = x0; lx <= x1; ++lx) {
                if (lx < 0 || ly < 0 || lx >= pad || ly >= pad) continue;
                const float dx = (static_cast<float>(lx) - cx) / rx;
                const float dy = (static_cast<float>(ly) - cy) / ry;
                const float d = dx * dx + dy * dy;
                if (d <= 1.0f) {
                    int r = 0, g = 0, b = 0, a = 0;
                    tile_pixel(water_tile, lx, ly, &r, &g, &b, &a);
                    if (a < 64) continue;
                    put(ox + lx, oy + ly, r, g, b, 0, 0, 255, 0);
                } else if (d <= 1.18f) {
                    int r = 0, g = 0, b = 0, a = 0;
                    tile_pixel(dirt_tile, lx, ly, &r, &g, &b, &a);
                    if (a < 64) continue;
                    put(ox + lx, oy + ly, r, g, b, 0, 0, 0, 0);
                }
            }
        }
    };

    std::vector<ImportedLightRec> lights;

    // 0 草地 风摆
    {
        int ox = 0, oy = 0;
        pad_origin(0, ox, oy);
        fill_grass(ox, oy, pad, pad);
        for (int k = 0; k < 14; ++k) {
            const int gx = 16 + ((k * 53) % (pad - 40));
            const int gy = 16 + ((k * 89) % (pad - 40));
            const int cell = k % 4;
            const int row = (k * 3) % 15;
            const Sprite tuft = crop_sprite(grass_sheet, cell * 16, row * 16, 16, 16);
            blit(tuft, ox + gx, oy + gy, 0, false, false, 255);
        }
    }
    // 1 泥地 石板
    {
        int ox = 0, oy = 0;
        pad_origin(1, ox, oy);
        fill_grass(ox, oy, pad, pad);
        fill_tile(dirt_tile, ox, oy, ox + pad, oy + pad, 0, 0, 0, 0);
        fill_tile(path_tile, ox + 24, oy + 96, ox + 232, oy + 168, 0, 0, 0, 0);
    }
    // 2 水塘 波纹
    {
        int ox = 0, oy = 0;
        pad_origin(2, ox, oy);
        fill_grass(ox, oy, pad, pad);
        draw_pond(ox, oy, 128.0f, 130.0f, 92.0f, 68.0f);
    }
    // 3 高度台地 0.25/0.5/0.8
    {
        int ox = 0, oy = 0;
        pad_origin(3, ox, oy);
        fill_grass(ox, oy, pad, pad);
        const int heights[3] = {64, 128, 204};
        const int xs[3] = {28, 98, 168};
        for (int i = 0; i < 3; ++i) {
            fill_tile(path_tile, ox + xs[i], oy + 84, ox + xs[i] + 60, oy + 172, heights[i],
                      255, 0, 0);
            fill_tile(path_tile, ox + xs[i], oy + 158, ox + xs[i] + 60, oy + 172, heights[i],
                      255, 0, 0, 0.72f);
        }
    }
    // 4 长墙 矮栏
    {
        int ox = 0, oy = 0;
        pad_origin(4, ox, oy);
        fill_grass(ox, oy, pad, pad);
        fill_tile(wall_tile, ox + 118, oy + 40, ox + 132, oy + 196, 173, 255, 0, 0);
        for (int px = 36; px <= 216; px += 36) {
            fill_tile(wall_tile, ox + px - 3, oy + 188, ox + px + 4, oy + 214, 78, 255, 0,
                      0);
        }
        fill_tile(wall_tile, ox + 30, oy + 196, ox + 224, oy + 201, 66, 255, 0, 0);
    }
    // 5 树冠遮挡
    {
        int ox = 0, oy = 0;
        pad_origin(5, ox, oy);
        fill_grass(ox, oy, pad, pad);
        blit(tree_sprite, ox + 104, oy + 64, 219, true, true);
    }
    // 6 独立灯火
    {
        int ox = 0, oy = 0;
        pad_origin(6, ox, oy);
        fill_grass(ox, oy, pad, pad);
        fill_tile(path_tile, ox, oy, ox + pad, oy + pad, 0, 0, 0, 0);
        blit(torch_sprite, ox + 120, oy + 96, 0, false, false);
        lights.push_back({static_cast<float>(ox + 128), static_cast<float>(oy + 104), 110.0f,
                          1.0f, 0.75f});
    }
    // 7 农舍 灯火遮挡
    {
        int ox = 0, oy = 0;
        pad_origin(7, ox, oy);
        fill_grass(ox, oy, pad, pad);
        blit(house_sprite, ox + 56, oy + 44, 179, true, true);
        blit(torch_sprite, ox + 28, oy + 124, 0, false, false);
        lights.push_back({static_cast<float>(ox + 36), static_cast<float>(oy + 132), 88.0f, 1.0f,
                          0.55f});
        lights.push_back({static_cast<float>(ox + 104), static_cast<float>(oy + 152), 95.0f, 0.9f,
                          0.8f});
        lights.push_back({static_cast<float>(ox + 164), static_cast<float>(oy + 152), 95.0f, 0.9f,
                          0.8f});
    }
    // 8 水面 低角度太阳
    {
        int ox = 0, oy = 0;
        pad_origin(8, ox, oy);
        fill_grass(ox, oy, pad, pad);
        draw_pond(ox, oy, 126.0f, 146.0f, 84.0f, 58.0f);
        fill_tile(wall_tile, ox + 36, oy + 54, ox + 82, oy + 110, 166, 255, 0, 0);
    }
    // 9 薄雾 光柱
    {
        int ox = 0, oy = 0;
        pad_origin(9, ox, oy);
        fill_grass(ox, oy, pad, pad);
        for (int i = 0; i < 5; ++i) {
            fill_tile(wall_tile, ox + 36 + i * 44, oy + 48, ox + 54 + i * 44, oy + 208, 199,
                      255, 0, 0);
        }
    }
    // 10 夜晚 灯火 萤火
    {
        int ox = 0, oy = 0;
        pad_origin(10, ox, oy);
        fill_grass(ox, oy, pad, pad);
        blit(torch_sprite, ox + 84, oy + 128, 0, false, false);
        blit(torch_sprite, ox + 168, oy + 96, 0, false, false);
        lights.push_back({static_cast<float>(ox + 92), static_cast<float>(oy + 136), 108.0f,
                          1.0f, 0.55f});
        lights.push_back({static_cast<float>(ox + 176), static_cast<float>(oy + 104), 108.0f,
                          1.0f, 0.85f});
    }
    // 11 像素锐利度 用真实瓦片拼细条纹和棋盘
    {
        int ox = 0, oy = 0;
        pad_origin(11, ox, oy);
        fill_grass(ox, oy, pad, pad);
        for (int ly = 0; ly < pad; ++ly) {
            for (int lx = 0; lx < pad; ++lx) {
                int r = 0, g = 0, b = 0, a = 0;
                const TileImg* first = &grass_tile;
                const TileImg* second = &path_tile;
                bool use_second = false;
                if (lx >= 16 && lx < 240 && ly >= 16 && ly < 80) {
                    use_second = (((lx - 16) / 16) + ((ly - 16) / 16)) % 2 == 0;
                } else if (ly >= 96 && ly < 144 && lx >= 16 && lx < 240) {
                    use_second = ((lx - 16) / 2) % 2 == 0;
                    first = &dirt_tile;
                } else if (ly >= 160 && ly < 208 && lx >= 16 && lx < 240) {
                    use_second = (((lx - 16) + (ly - 160)) & 1) == 0;
                    first = &dirt_tile;
                } else if (ly >= 224 && ly < 244 && lx >= 16 && lx < 240) {
                    use_second = (ly - 224) % 2 == 0;
                } else {
                    continue;
                }
                tile_pixel(use_second ? *second : *first, lx, ly, &r, &g, &b, &a);
                if (a < 64) continue;
                put(ox + lx, oy + ly, r, g, b, 0, 0, 0, 0);
            }
        }
    }

    const std::string studio_albedo = (output_dir / "pixel_light_board_albedo.png").string();
    const std::string studio_masks = (output_dir / "pixel_light_board_masks.png").string();
    if (!stbi_write_png(studio_albedo.c_str(), pw, ph, 4, albedo.data(), pw * 4)) {
        throw std::runtime_error("failed to write " + studio_albedo);
    }
    if (!stbi_write_png(studio_masks.c_str(), pw, ph, 4, masks.data(), pw * 4)) {
        throw std::runtime_error("failed to write " + studio_masks);
    }
    const std::string studio_lights = (output_dir / "pixel_light_board_lights.txt").string();
    std::ofstream out(studio_lights);
    out << lights.size() << "\n";
    for (const auto& l : lights) {
        out << l.x << ' ' << l.y << ' ' << l.r << ' ' << l.i << ' ' << l.warm << "\n";
    }
    std::printf("wrote %s (%dx%d)\n", studio_albedo.c_str(), pw, ph);
    std::printf("wrote %s (%dx%d)\n", studio_masks.c_str(), pw, ph);
    std::printf("wrote %s (%zu lights)\n", studio_lights.c_str(), lights.size());
}
struct ResDef
{
    std::string name;
    std::string sheet;
    int ax = 0;
    int ay = 0;
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> px;
    int height = 0;
    int occ = 0;
    int water = 0;
    int veg = 0;
    int kind = 0;
    int shape = 0; // 0=贴地/地块 1=竖直 sprite 投影
};

void bake_resources(const MapData& map, const std::filesystem::path& input_dir,
                    const std::filesystem::path& output_dir)
{
    std::vector<ResDef> res;
    std::unordered_map<std::string, bool> seen_tiles;
    std::unordered_map<std::string, int> tile_res_index;
    std::map<std::string, std::map<int, ResDef>> pending_tiles;
    std::unordered_map<std::string, int> counters;
    std::vector<std::uint8_t> water_grid(static_cast<std::size_t>(map.width) * map.height, 0);
    for (const Layer& layer : map.layers) {
        if (layer.name != "Back") continue;
        for (int ty = 0; ty < layer.height; ++ty) {
            for (int tx = 0; tx < layer.width; ++tx) {
                const TileRef& ref = layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                if (ref.index < 0) continue;
                const TileSheet* sheet = find_sheet(map, ref.sheet_id);
                if (sheet != nullptr && flag_is_true(*sheet, ref.index, "Water")) {
                    water_grid[static_cast<std::size_t>(ty) * map.width + tx] = 1;
                }
            }
        }
    }
    auto near_water = [&](int tx, int ty) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int nx = tx + dx;
                const int ny = ty + dy;
                if (nx < 0 || ny < 0 || nx >= map.width || ny >= map.height) continue;
                if (water_grid[static_cast<std::size_t>(ny) * map.width + nx]) return true;
            }
        }
        return false;
    };
    auto add_tile_resource = [&](const TileRef& ref, const std::string& layer_name, int tx,
                                 int ty) {
        if (ref.index < 0) return;
        const TileSheet* sheet = find_sheet(map, ref.sheet_id);
        if (sheet == nullptr) return;
        const std::string key = ref.sheet_id + "#" + std::to_string(ref.index);
        if (seen_tiles.count(key) != 0) return;
        TileImg img{};
        int coverage = 0;
        if (!extract_tile(*sheet, ref.index, img, &coverage) || coverage < 16) return;
        seen_tiles[key] = true;
        std::string cat = "地面";
        int height = 0, occ = 0, water = 0, veg = 0;
        if (flag_is_true(*sheet, ref.index, "Water")) {
            cat = "水面";
            water = 255;
            height = kWaterDepthByte;
        } else if (flag_is_value(*sheet, ref.index, "Type", "Grass")) {
            cat = "草地";
            veg = 255;
        } else if (flag_is_value(*sheet, ref.index, "Type", "Dirt")) {
            cat = "泥地";
        } else if (layer_name == "Paths") {
            cat = "石板";
        } else if (layer_name == "Buildings") {
            if (near_water(tx, ty)) {
                cat = "岸边";
            } else {
                cat = "建筑";
                height = 140;
                occ = 255;
            }
        } else if (layer_name == "Front") {
            cat = "前景";
            height = 204;
            occ = 255;
        } else if (layer_name == "AlwaysFront" || layer_name == "AlwaysFront2") {
            cat = "前景";
            height = 242;
            occ = 255;
        }
        ResDef d;
        d.name = cat + std::to_string(counters[cat]++);
        d.sheet = sheet->source + ".png";
        const int cols = std::max(1, sheet->png_w / std::max(sheet->tile_width, 1));
        const int tcx = ref.index % cols;
        const int tcy = ref.index / cols;
        d.ax = tcx * sheet->tile_width;
        d.ay = tcy * sheet->tile_height;
        d.w = 16;
        d.h = 16;
        d.px.assign(img.begin(), img.end());
        d.height = height;
        d.occ = occ;
        d.water = water;
        d.veg = veg;
        tile_res_index[key] = -1;
        pending_tiles[ref.sheet_id][ref.index] = std::move(d);
    };
    for (const Layer& layer : map.layers) {
        for (int ty = 0; ty < layer.height; ++ty) {
            for (int tx = 0; tx < layer.width; ++tx) {
                add_tile_resource(
                    layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx], layer.name,
                    tx, ty);
            }
        }
    }
    // 按地图原始材质图顺序 + 图内 tile 索引顺序输出
    for (const TileSheet& sheet : map.sheets) {
        const auto it = pending_tiles.find(sheet.id);
        if (it == pending_tiles.end()) continue;
        for (auto& [tile_index, d] : it->second) {
            tile_res_index[sheet.id + "#" + std::to_string(tile_index)] =
                static_cast<int>(res.size());
            res.push_back(std::move(d));
        }
    }

    auto add_sprite = [&](const Sprite& s, const std::string& sheet, const std::string& cat,
                          int sx, int sy, int height, int occ, int veg, int cap, int shape) {
        if (counters[cat] >= cap) return;
        ResDef d;
        d.name = cat + std::to_string(counters[cat]++);
        d.sheet = sheet;
        d.ax = sx;
        d.ay = sy;
        d.w = s.w;
        d.h = s.h;
        d.px = s.px;
        d.height = height;
        d.occ = occ;
        d.water = 0;
        d.veg = veg;
        d.shape = shape;
        res.push_back(std::move(d));
    };

    const Sprite tree_sheet = load_sprite(input_dir / "tree1_spring.png");
    add_sprite(crop_sprite(tree_sheet, 0, 0, 48, 80), "tree1_spring.png", "树", 0, 0,
               217, 255, 0, 2, 1);
    add_sprite(crop_sprite(tree_sheet, 96, 0, 48, 80), "tree1_spring.png", "树", 96, 0,
               217, 255, 0, 2, 1);
    const Sprite grass_sheet = load_sprite(input_dir / "grass.png");
    for (int row = 0; row < grass_sheet.h / 16; ++row) {
        for (int col = 0; col < 4; ++col) {
            const Sprite tuft = crop_sprite(grass_sheet, col * 16, row * 16, 16, 16);
            int opaque = 0;
            for (std::size_t i = 3; i < tuft.px.size(); i += 4) {
                if (tuft.px[i] > 64) ++opaque;
            }
            if (opaque < 16) continue;
            add_sprite(tuft, "grass.png", "草簇", col * 16, row * 16, 0, 0, 255, 64, 0);
        }
    }
    const Sprite house_sheet = load_sprite(input_dir / "houses.png");
    add_sprite(crop_sprite(house_sheet, 16, 0, 144, 160), "houses.png", "农舍", 16, 0,
               179, 255, 0, 2, 1);
    add_sprite(crop_sprite(house_sheet, 16, 160, 144, 160), "houses.png", "农舍", 16, 160,
               179, 255, 0, 2, 1);
    const Sprite craftables = load_sprite(input_dir / "Craftables.png");
    for (int i = 0; i < 3; ++i) {
        add_sprite(crop_sprite(craftables, (2 + i) * 16, 32, 16, 32), "Craftables.png",
                   "火把", (2 + i) * 16, 32, 0, 0, 0, 3, 0);
    }


        auto sanitize_prefix = [](const std::string& filename) {
        std::string stem = std::filesystem::path(filename).stem().string();
        std::string out;
        for (char c : stem) {
            const unsigned char uc = static_cast<unsigned char>(c);
            if (std::isalnum(uc) || c == '_' || c == '-') out.push_back(c);
            else out.push_back('_');
        }
        return out.empty() ? std::string("sheet") : out;
    };
    struct SheetOut
    {
        std::string name;
        std::string prefix;
        int w = 0;
        int h = 0;
        std::vector<std::uint8_t> pixels;
        std::vector<std::uint8_t> masks;
        std::vector<std::uint8_t> normals;
    };
    std::vector<std::filesystem::path> png_paths;
    for (const auto& entry : std::filesystem::directory_iterator(input_dir)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".png") continue;
        png_paths.push_back(entry.path());
    }
    std::sort(png_paths.begin(), png_paths.end());
    std::vector<SheetOut> sheets;
    std::unordered_map<std::string, int> sheet_index_by_name;
    for (const auto& png : png_paths) {
        const Sprite sp = load_sprite(png);
        if (sp.w <= 0 || sp.h <= 0) continue;
        SheetOut s;
        s.name = png.filename().string();
        s.prefix = sanitize_prefix(s.name);
        bool clash = true;
        int suffix = 2;
        while (clash) {
            clash = false;
            for (const auto& existing : sheets) {
                if (existing.prefix == s.prefix) {
                    s.prefix = sanitize_prefix(s.name) + "_" + std::to_string(suffix++);
                    clash = true;
                    break;
                }
            }
        }
        s.w = sp.w;
        s.h = sp.h;
        s.pixels = sp.px;
        s.masks.assign(static_cast<std::size_t>(s.w) * s.h * 4, 0);
        s.normals.assign(static_cast<std::size_t>(s.w) * s.h * 4, 0);
        for (std::size_t i = 0; i < s.normals.size(); i += 4) {
            s.normals[i + 0] = 128;
            s.normals[i + 1] = 128;
            s.normals[i + 2] = 255;
            s.normals[i + 3] = 255;
        }
        sheet_index_by_name[s.name] = static_cast<int>(sheets.size());
        sheets.push_back(std::move(s));
    }

    const std::filesystem::path sheet_dir = output_dir / "pixel_light_sheets";
    std::error_code ec;
    std::filesystem::create_directories(sheet_dir, ec);

    for (ResDef& r : res) {
        const auto sheet_it = sheet_index_by_name.find(r.sheet);
        if (sheet_it == sheet_index_by_name.end()) continue;
        SheetOut& s = sheets[static_cast<std::size_t>(sheet_it->second)];
        if (r.kind != 0 || r.w <= 0 || r.h <= 0) continue;
        if (r.ax < 0 || r.ay < 0 || r.ax + r.w > s.w || r.ay + r.h > s.h) continue;
        if (r.shape == 0) {
            for (int py = 0; py < r.h; ++py) {
                for (int px = 0; px < r.w; ++px) {
                    const std::size_t pi =
                        (static_cast<std::size_t>(py) * r.w + px) * 4;
                    const int a = r.px[pi + 3];
                    if (a == 0) continue;
                    const int sx = r.ax + px;
                    const int sy = r.ay + py;
                    const std::size_t di =
                        (static_cast<std::size_t>(sy) * s.w + sx) * 4;
                    if (r.water > 0) {
                        if (!pixel_is_water(r.px[pi], r.px[pi + 1], r.px[pi + 2], a))
                            continue;
                        s.masks[di + 0] = static_cast<std::uint8_t>(r.height);
                        s.masks[di + 1] = 0;
                        s.masks[di + 2] = 255;
                        s.masks[di + 3] = 0;
                    } else {
                        s.masks[di + 0] = static_cast<std::uint8_t>(r.height);
                        s.masks[di + 1] = static_cast<std::uint8_t>(r.occ);
                        s.masks[di + 2] = 0;
                        s.masks[di + 3] = static_cast<std::uint8_t>(r.veg);
                    }
                }
            }
        }
        if (r.water > 0) continue;
        const int rw = r.w;
        const int rh = r.h;
        std::vector<float> field(static_cast<std::size_t>(rw) * rh, 0.0f);
        for (int y = 0; y < rh; ++y) {
            for (int x = 0; x < rw; ++x) {
                const std::size_t si = (static_cast<std::size_t>(y) * rw + x) * 4;
                field[static_cast<std::size_t>(y) * rw + x] = r.px[si + 3] / 255.0f;
            }
        }
        const int blur = r.shape == 1 ? 5 : 2;
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<float> tmp(field.size(), 0.0f);
            for (int y = 0; y < rh; ++y) {
                for (int x = 0; x < rw; ++x) {
                    float sum = 0.0f;
                    int count = 0;
                    for (int k = -blur; k <= blur; ++k) {
                        const int sx = std::clamp(x + k, 0, rw - 1);
                        sum += field[static_cast<std::size_t>(y) * rw + sx];
                        ++count;
                    }
                    tmp[static_cast<std::size_t>(y) * rw + x] = sum / count;
                }
            }
            for (int y = 0; y < rh; ++y) {
                for (int x = 0; x < rw; ++x) {
                    float sum = 0.0f;
                    int count = 0;
                    for (int k = -blur; k <= blur; ++k) {
                        const int sy = std::clamp(y + k, 0, rh - 1);
                        sum += tmp[static_cast<std::size_t>(sy) * rw + x];
                        ++count;
                    }
                    field[static_cast<std::size_t>(y) * rw + x] = sum / count;
                }
            }
        }
        const float strength = r.shape == 1 ? 5.0f : 2.0f;
        for (int y = 0; y < rh; ++y) {
            for (int x = 0; x < rw; ++x) {
                const std::size_t pi = (static_cast<std::size_t>(y) * rw + x) * 4;
                if (r.px[pi + 3] == 0) continue;
                const int xl = std::max(0, x - 1);
                const int xr = std::min(rw - 1, x + 1);
                const int yu = std::max(0, y - 1);
                const int yd = std::min(rh - 1, y + 1);
                const float gx = field[static_cast<std::size_t>(y) * rw + xr] -
                                 field[static_cast<std::size_t>(y) * rw + xl];
                const float gy = field[static_cast<std::size_t>(yd) * rw + x] -
                                 field[static_cast<std::size_t>(yu) * rw + x];
                float nx = -gx * strength;
                float ny = -gy * strength;
                float nz = 1.0f;
                const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
                nx *= inv;
                ny *= inv;
                nz *= inv;
                const std::size_t di =
                    (static_cast<std::size_t>(r.ay + y) * s.w + r.ax + x) * 4;
                s.normals[di + 0] = static_cast<std::uint8_t>(
                    std::lround((nx * 0.5f + 0.5f) * 255.0f));
                s.normals[di + 1] = static_cast<std::uint8_t>(
                    std::lround((ny * 0.5f + 0.5f) * 255.0f));
                s.normals[di + 2] = static_cast<std::uint8_t>(
                    std::lround((nz * 0.5f + 0.5f) * 255.0f));
                s.normals[di + 3] = 255;
            }
        }
    }

    for (const SheetOut& s : sheets) {
        const std::filesystem::path base = sheet_dir / s.prefix;
        const std::string masks_path = base.string() + "_masks.png";
        const std::string normals_path = base.string() + "_normals.png";
        if (!stbi_write_png(masks_path.c_str(), s.w, s.h, 4, s.masks.data(), s.w * 4) ||
            !stbi_write_png(normals_path.c_str(), s.w, s.h, 4, s.normals.data(),
                            s.w * 4)) {
            throw std::runtime_error("failed to write sheet " + s.name);
        }
    }

    const std::string meta_path = (output_dir / "pixel_light_resources.txt").string();
    std::ofstream out(meta_path);
    out << sheets.size() << '\n';
    for (const SheetOut& s : sheets) {
        out << s.prefix << ' ' << s.name << ' ' << s.w << ' ' << s.h << '\n';
    }
    out << res.size() << '\n';
    for (std::size_t i = 0; i < res.size(); ++i) {
        const auto sheet_it = sheet_index_by_name.find(res[i].sheet);
        const int si = sheet_it == sheet_index_by_name.end() ? -1 : sheet_it->second;
        out << res[i].name << ' ' << si << ' ' << res[i].ax << ' ' << res[i].ay << ' '
            << res[i].w << ' ' << res[i].h << ' ' << res[i].height << ' ' << res[i].occ
            << ' ' << res[i].water << ' ' << res[i].veg << ' ' << res[i].kind << ' '
            << res[i].shape << '\n';
    }
    std::printf("wrote %s (%zu sheets, %zu resources)\n", meta_path.c_str(), sheets.size(),
                res.size());

    const std::string map_path = (output_dir / "pixel_light_map.txt").string();
    std::ofstream map_out(map_path);
    map_out << map.width << ' ' << map.height << ' ' << map.layers.size() << '\n';
    for (const Layer& layer : map.layers) {
        map_out << layer.name << ' ' << (layer.visible ? 1 : 0) << ' ' << layer.width << ' '
                << layer.height << '\n';
        for (int ty = 0; ty < layer.height; ++ty) {
            for (int tx = 0; tx < layer.width; ++tx) {
                const TileRef& ref =
                    layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                int idx = -1;
                if (ref.index >= 0) {
                    const std::string key = ref.sheet_id + "#" + std::to_string(ref.index);
                    const auto it = tile_res_index.find(key);
                    if (it != tile_res_index.end()) idx = it->second;
                }
                map_out << idx << ((tx + 1 == layer.width) ? '\n' : ' ');
            }
        }
    }
    std::printf("wrote %s (%zu layers)\n", map_path.c_str(), map.layers.size());
}
} // namespace

int main(int argc, char** argv)
{
    const std::filesystem::path input_dir = argc > 1 ? argv[1] : "build/pixel_light_studio/stardew/unpacked";
    const std::filesystem::path output_dir = argc > 2 ? argv[2] : "build/pixel_light_studio/stardew";
    try {
        MapData map = parse_map(input_dir / "Farm.tbin");

        for (TileSheet& sheet : map.sheets) {
            const std::filesystem::path png_path = input_dir / (sheet.source + ".png");
            sheet.png_path = png_path.string();
            int channels = 0;
            stbi_uc* pixels =
                stbi_load(sheet.png_path.c_str(), &sheet.png_w, &sheet.png_h, &channels, 4);
            if (!pixels) throw std::runtime_error("cannot load sheet PNG " + sheet.png_path);
            sheet.pixels.assign(pixels, pixels + static_cast<std::size_t>(sheet.png_w) * sheet.png_h * 4);
            stbi_image_free(pixels);
            std::printf("sheet '%s' source='%s' png=%dx%d tiles=%dx%d tile=%dx%d\n",
                        sheet.id.c_str(), sheet.source.c_str(), sheet.png_w, sheet.png_h,
                        sheet.width, sheet.height, sheet.tile_width, sheet.tile_height);
        }

        const int pixel_w = map.width * 16;
        const int pixel_h = map.height * 16;
        std::vector<std::uint8_t> albedo(static_cast<std::size_t>(pixel_w) * pixel_h * 4, 0);
        std::vector<std::uint8_t> masks(static_cast<std::size_t>(pixel_w) * pixel_h * 4, 0);
        for (std::size_t i = 0; i < albedo.size(); i += 4) {
            albedo[i + 3] = 255;
            masks[i] = 0;
            masks[i + 1] = 0;
            masks[i + 2] = 0;
            masks[i + 3] = 0;
        }

        // Buildings 层的非空 tile 聚成团块 用来放局部灯火
        std::vector<std::array<int, 4>> clusters;
        {
            const int w = map.width;
            const int h = map.height;
            std::vector<std::uint8_t> solid(static_cast<std::size_t>(w) * h, 0);
            for (const Layer& layer : map.layers) {
                if (layer.name != "Buildings") continue;
                for (int ty = 0; ty < layer.height; ++ty) {
                    for (int tx = 0; tx < layer.width; ++tx) {
                        const TileRef& ref =
                            layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                        if (ref.index >= 0) solid[static_cast<std::size_t>(ty) * w + tx] = 1;
                    }
                }
            }
            std::vector<std::uint8_t> seen(static_cast<std::size_t>(w) * h, 0);
            std::vector<int> stack;
            for (int ty = 0; ty < h; ++ty) {
                for (int tx = 0; tx < w; ++tx) {
                    const std::size_t start = static_cast<std::size_t>(ty) * w + tx;
                    if (!solid[start] || seen[start]) continue;
                    int min_x = tx, max_x = tx, min_y = ty, max_y = ty, count = 0;
                    seen[start] = 1;
                    stack.push_back(static_cast<int>(start));
                    while (!stack.empty()) {
                        const int cur = stack.back();
                        stack.pop_back();
                        const int cx = cur % w;
                        const int cy = cur / w;
                        ++count;
                        min_x = std::min(min_x, cx);
                        max_x = std::max(max_x, cx);
                        min_y = std::min(min_y, cy);
                        max_y = std::max(max_y, cy);
                        const int dx[4] = {1, -1, 0, 0};
                        const int dy[4] = {0, 0, 1, -1};
                        for (int k = 0; k < 4; ++k) {
                            const int nx = cx + dx[k];
                            const int ny = cy + dy[k];
                            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                            const std::size_t ni = static_cast<std::size_t>(ny) * w + nx;
                            if (!solid[ni] || seen[ni]) continue;
                            seen[ni] = 1;
                            stack.push_back(static_cast<int>(ni));
                        }
                    }
                    if (count >= 3) clusters.push_back({min_x, min_y, max_x, max_y});
                }
            }
        }
        for (const auto& c : clusters) {
            std::printf("building cluster tiles x=%d..%d y=%d..%d\n", c[0], c[2], c[1], c[3]);
        }
        if (std::getenv("COSINE_IMPORT_DEBUG") != nullptr) {
            // 调试：把 Buildings 非空 tile 打成 ASCII 图 方便找建筑位置
            const int w = map.width;
            const int h = map.height;
            std::string row;
            for (int ty = 0; ty < h; ++ty) {
                row.clear();
                for (int tx = 0; tx < w; ++tx) {
                    const TileRef* hit = nullptr;
                    for (const Layer& layer : map.layers) {
                        if (layer.name != "Buildings") continue;
                        if (tx < layer.width && ty < layer.height) {
                            hit = &layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                        }
                    }
                    row.push_back(hit != nullptr && hit->index >= 0 ? '#' : '.');
                }
                std::printf("%02d %s\n", ty, row.c_str());
            }
        }

        // 先标记 Back 层水面格 用于识别 Buildings 里的水池岸线不投影
        std::vector<std::uint8_t> water_grid(static_cast<std::size_t>(map.width) * map.height, 0);
        for (const Layer& layer : map.layers) {
            if (layer.name != "Back") continue;
            for (int ty = 0; ty < layer.height; ++ty) {
                for (int tx = 0; tx < layer.width; ++tx) {
                    const TileRef& ref =
                        layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                    if (ref.index < 0) continue;
                    const TileSheet* sheet = find_sheet(map, ref.sheet_id);
                    if (sheet != nullptr && flag_is_true(*sheet, ref.index, "Water")) {
                        water_grid[static_cast<std::size_t>(ty) * map.width + tx] = 1;
                    }
                }
            }
        }
        auto near_water = [&](int tx, int ty) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = tx + dx;
                    const int ny = ty + dy;
                    if (nx < 0 || ny < 0 || nx >= map.width || ny >= map.height) continue;
                    if (water_grid[static_cast<std::size_t>(ny) * map.width + nx]) return true;
                }
            }
            return false;
        };

        for (const Layer& layer : map.layers) {
            if (!layer.visible) continue;
            const bool ground = layer_is_ground(layer.name);
            const float h = layer_height(layer.name);
            const std::uint8_t h_byte = static_cast<std::uint8_t>(std::clamp(h, 0.0f, 1.0f) * 255.0f);
            for (int ty = 0; ty < layer.height; ++ty) {
                for (int tx = 0; tx < layer.width; ++tx) {
                    const TileRef& ref = layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                    if (ref.index < 0) continue;
                    const TileSheet* sheet = find_sheet(map, ref.sheet_id);
                    if (sheet == nullptr) continue;
                    const int cols = sheet->png_w / sheet->tile_width;
                    const int rows = sheet->png_h / sheet->tile_height;
                    if (cols <= 0 || rows <= 0) continue;
                    const int sx = ref.index % cols;
                    const int sy = ref.index / cols;
                    if (sx < 0 || sx >= cols || sy < 0 || sy >= rows) continue;

                    bool is_water = false;
                    bool is_grass = false;
                    const auto flag_it = sheet->tile_flags.find(ref.index);
                    if (flag_it != sheet->tile_flags.end()) {
                        const auto water_it = flag_it->second.find("Water");
                        if (water_it != flag_it->second.end()) {
                            is_water = water_it->second == "T" || water_it->second == "true" ||
                                       water_it->second == "1";
                        }
                        const auto type_it = flag_it->second.find("Type");
                        if (type_it != flag_it->second.end()) is_grass = type_it->second == "Grass";
                    }
                    // Buildings 层贴着水面的岸线只是地面覆盖 不投阴影
                    const bool is_shore = layer.name == "Buildings" && near_water(tx, ty);

                    const int base_x = tx * 16;
                    const int base_y = ty * 16;
                    for (int py = 0; py < 16; ++py) {
                        for (int px = 0; px < 16; ++px) {
                            const int src_x = sx * sheet->tile_width + px;
                            const int src_y = sy * sheet->tile_height + py;
                            if (src_x < 0 || src_x >= sheet->png_w || src_y < 0 ||
                                src_y >= sheet->png_h) {
                                continue;
                            }
                            const std::size_t si = (static_cast<std::size_t>(src_y) * sheet->png_w +
                                                    src_x) * 4;
                            const int alpha = sheet->pixels[si + 3];
                            if (alpha == 0) continue;
                            const int dx = base_x + px;
                            const int dy = base_y + py;
                            if (dx < 0 || dx >= pixel_w || dy < 0 || dy >= pixel_h) continue;
                            const std::size_t di = (static_cast<std::size_t>(dy) * pixel_w + dx) * 4;
                            if (is_shore) {
                                // 岸边只画外观 不写高度遮挡
                                if (alpha >= 200) {
                                    albedo[di] = sheet->pixels[si];
                                    albedo[di + 1] = sheet->pixels[si + 1];
                                    albedo[di + 2] = sheet->pixels[si + 2];
                                } else {
                                    albedo[di] = blend_channel(albedo[di], sheet->pixels[si],
                                                               alpha);
                                    albedo[di + 1] = blend_channel(
                                        albedo[di + 1], sheet->pixels[si + 1], alpha);
                                    albedo[di + 2] = blend_channel(
                                        albedo[di + 2], sheet->pixels[si + 2], alpha);
                                }
                            } else if (!ground) {
                                albedo[di] = blend_channel(albedo[di], sheet->pixels[si], alpha);
                                albedo[di + 1] =
                                    blend_channel(albedo[di + 1], sheet->pixels[si + 1], alpha);
                                albedo[di + 2] =
                                    blend_channel(albedo[di + 2], sheet->pixels[si + 2], alpha);
                                masks[di] = std::max(masks[di], h_byte);
                                masks[di + 1] = static_cast<std::uint8_t>(
                                    std::max<int>(masks[di + 1], alpha));
                                if (alpha > 24) masks[di + 3] = 255;
                            } else {
                                if (alpha >= 200) {
                                    albedo[di] = sheet->pixels[si];
                                    albedo[di + 1] = sheet->pixels[si + 1];
                                    albedo[di + 2] = sheet->pixels[si + 2];
                                } else {
                                    albedo[di] =
                                        blend_channel(albedo[di], sheet->pixels[si], alpha);
                                    albedo[di + 1] =
                                        blend_channel(albedo[di + 1], sheet->pixels[si + 1], alpha);
                                    albedo[di + 2] =
                                        blend_channel(albedo[di + 2], sheet->pixels[si + 2], alpha);
                                }
                                if (is_water &&
                                    pixel_is_water(sheet->pixels[si], sheet->pixels[si + 1],
                                                   sheet->pixels[si + 2], alpha)) {
                                    masks[di] = static_cast<std::uint8_t>(kWaterDepthByte);
                                    masks[di + 2] = 255;
                                    masks[di + 3] = 0;
                                }
                                if (is_grass && masks[di + 2] == 0) masks[di + 3] = 255;
                            }
                        }
                    }
                }
            }
        }

        std::error_code ec;
        std::filesystem::create_directories(output_dir, ec);
        const std::string albedo_path = (output_dir / "pixel_light_world_albedo.png").string();
        const std::string masks_path = (output_dir / "pixel_light_world_masks.png").string();
        if (!stbi_write_png(albedo_path.c_str(), pixel_w, pixel_h, 4, albedo.data(), pixel_w * 4)) {
            throw std::runtime_error("failed to write " + albedo_path);
        }
        if (!stbi_write_png(masks_path.c_str(), pixel_w, pixel_h, 4, masks.data(), pixel_w * 4)) {
            throw std::runtime_error("failed to write " + masks_path);
        }
        std::printf("wrote %s (%dx%d)\n", albedo_path.c_str(), pixel_w, pixel_h);
        std::printf("wrote %s (%dx%d)\n", masks_path.c_str(), pixel_w, pixel_h);
        {
            std::vector<std::uint8_t> normals(static_cast<std::size_t>(pixel_w) * pixel_h * 4, 0);
            auto height_at = [&](int x, int y) {
                x = std::clamp(x, 0, pixel_w - 1);
                y = std::clamp(y, 0, pixel_h - 1);
                return masks[(static_cast<std::size_t>(y) * pixel_w + x) * 4] / 255.0f * 18.0f;
            };
            for (int y = 0; y < pixel_h; ++y) {
                for (int x = 0; x < pixel_w; ++x) {
                    const std::size_t mi = (static_cast<std::size_t>(y) * pixel_w + x) * 4;
                    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
                    if (masks[mi + 2] < 96) {
                        const float gx = (height_at(x + 1, y) - height_at(x - 1, y)) * 0.75f;
                        const float gy = (height_at(x, y + 1) - height_at(x, y - 1)) * 0.75f;
                        nx = -gx;
                        ny = -gy;
                        const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
                        nx *= inv;
                        ny *= inv;
                        nz *= inv;
                    }
                    normals[mi + 0] = static_cast<std::uint8_t>(std::lround((nx * 0.5f + 0.5f) * 255.0f));
                    normals[mi + 1] = static_cast<std::uint8_t>(std::lround((ny * 0.5f + 0.5f) * 255.0f));
                    normals[mi + 2] = static_cast<std::uint8_t>(std::lround((nz * 0.5f + 0.5f) * 255.0f));
                    normals[mi + 3] = 255;
                }
            }
            const std::string normals_path = (output_dir / "pixel_light_world_normals.png").string();
            if (!stbi_write_png(normals_path.c_str(), pixel_w, pixel_h, 4, normals.data(),
                                pixel_w * 4)) {
                throw std::runtime_error("failed to write " + normals_path);
            }
            std::printf("wrote %s (%dx%d)\n", normals_path.c_str(), pixel_w, pixel_h);
        }

        // 局部灯火：选地图内的独立团块 加上地图边缘的出口缺口
        struct Light
        {
            float x;
            float y;
            float radius;
            float intensity;
        };
        std::vector<Light> lights;
        for (const auto& c : clusters) {
            const bool touches_border = c[0] <= 2 || c[1] <= 2 || c[2] >= map.width - 3 ||
                                        c[3] >= map.height - 3;
            if (touches_border) continue;
            const float min_x = static_cast<float>(c[0] * 16);
            const float max_x = static_cast<float>((c[2] + 1) * 16);
            const float max_y = static_cast<float>((c[3] + 1) * 16);
            const float span = max_x - min_x;
            const int count = span > 110.0f ? 2 : 1;
            for (int i = 0; i < count; ++i) {
                const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
                lights.push_back({min_x + span * t, max_y - 12.0f,
                                  std::max(70.0f, span * 0.32f), 0.9f});
            }
        }
        // 边界出口缺口处放路灯
        auto border_gaps = [&](const std::vector<std::uint8_t>& solid, int len, bool row, int fixed,
                               int w, int h) {
            int run = -1;
            for (int i = 0; i <= len; ++i) {
                const bool open = i < len && solid[static_cast<std::size_t>(
                    row ? fixed * w + i : i * w + fixed)] == 0;
                if (open && run < 0) run = i;
                if (!open && run >= 0) {
                    const float mid = (static_cast<float>(run + i) * 0.5f) * 16.0f;
                    const float edge = row ? (fixed == 0 ? 26.0f : static_cast<float>(h * 16) - 26.0f)
                                           : (fixed == 0 ? 26.0f : static_cast<float>(w * 16) - 26.0f);
                    lights.push_back(row ? Light{mid, edge, 86.0f, 1.0f}
                                         : Light{edge, mid, 86.0f, 1.0f});
                    run = -1;
                }
            }
        };
        {
            const int w = map.width;
            const int h = map.height;
            std::vector<std::uint8_t> solid(static_cast<std::size_t>(w) * h, 0);
            for (const Layer& layer : map.layers) {
                if (layer.name != "Buildings") continue;
                for (int ty = 0; ty < layer.height; ++ty) {
                    for (int tx = 0; tx < layer.width; ++tx) {
                        const TileRef& ref =
                            layer.tiles[static_cast<std::size_t>(ty) * layer.width + tx];
                        if (ref.index >= 0) solid[static_cast<std::size_t>(ty) * w + tx] = 1;
                    }
                }
            }
            // 只扫中间一段 忽略角落的实心边界块
            border_gaps(solid, w, true, 0, w, h);
            border_gaps(solid, w, true, h - 1, w, h);
            border_gaps(solid, h, false, 0, w, h);
            border_gaps(solid, h, false, w - 1, w, h);
        }
        const std::string lights_path = (output_dir / "pixel_light_lights.txt").string();
        std::ofstream lights_out(lights_path);
        lights_out << lights.size() << "\n";
        for (const Light& l : lights) {
            lights_out << l.x << ' ' << l.y << ' ' << l.radius << ' ' << l.intensity << "\n";
        }
        std::printf("wrote %s (%zu lights)\n", lights_path.c_str(), lights.size());
        bake_resources(map, input_dir, output_dir);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "stardew_import failed: %s\n", e.what());
        return 1;
    }
}
