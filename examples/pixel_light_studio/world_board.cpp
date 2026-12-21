#include "world_board.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace xstudio
{
void WorldBoard::init(int width, int height, const ResourceAtlas* resources)
{
    test_width_ = width;
    test_height_ = height;
    resources_ = resources;
    width_ = std::max(width, 16);
    height_ = std::max(height, 16);
    cell_w_ = (width_ + 15) / 16;
    cell_h_ = (height_ + 15) / 16;
    albedo_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    masks_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    normals_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    normal_overlay_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    layers_.clear();
    Layer layer;
    layer.name = "Objects";
    layer.cells.assign(static_cast<std::size_t>(cell_w_) * cell_h_, BoardPlacement{});
    layers_.push_back(std::move(layer));
    active_layer_ = 0;
    billboards_.clear();
    lights_.clear();
    rebuild();
    ++content_version_;
    ++normals_version_;
    ++lights_version_;
}

void WorldBoard::reset_test_board()
{
    if (resources_ == nullptr) return;
    push_full_snapshot();
    const BoardBase keep = base_;
    init(test_width_, test_height_, resources_);
    base_ = keep;
    rebuild();
    ++content_version_;
    ++normals_version_;
}

void WorldBoard::load_layers(int width_tiles, int height_tiles,
                                  const std::vector<StudioMapLayer>& src_layers)
{
    push_full_snapshot();
    width_ = std::max(width_tiles, 1) * 16;
    height_ = std::max(height_tiles, 1) * 16;
    cell_w_ = width_tiles;
    cell_h_ = height_tiles;
    albedo_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    masks_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    normals_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    normal_overlay_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    layers_.clear();
    for (const StudioMapLayer& src : src_layers) {
        Layer layer;
        layer.name = src.name;
        layer.visible = src.visible;
        layer.cells.assign(static_cast<std::size_t>(cell_w_) * cell_h_, BoardPlacement{});
        for (int cy = 0; cy < std::min(cell_h_, src.height); ++cy) {
            for (int cx = 0; cx < std::min(cell_w_, src.width); ++cx) {
                const int res = src.cells[static_cast<std::size_t>(cy) * src.width + cx];
                if (res >= 0 && resources_ != nullptr &&
                    res < static_cast<int>(resources_->items.size())) {
                    BoardPlacement p;
                    p.resource = res;
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx] = p;
                }
            }
        }
        layers_.push_back(std::move(layer));
    }
    if (layers_.empty()) {
        Layer layer;
        layer.name = "Objects";
        layer.cells.assign(static_cast<std::size_t>(cell_w_) * cell_h_, BoardPlacement{});
        layers_.push_back(std::move(layer));
    }
    active_layer_ = std::min(active_layer_, static_cast<int>(layers_.size()) - 1);
    billboards_.clear();
    lights_.clear();
    rebuild();
    ++content_version_;
    ++normals_version_;
    ++lights_version_;
}

const std::string& WorldBoard::layer_name(int layer) const
{
    static const std::string empty;
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return empty;
    return layers_[static_cast<std::size_t>(layer)].name;
}

bool WorldBoard::layer_visible(int layer) const
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return false;
    return layers_[static_cast<std::size_t>(layer)].visible;
}

void WorldBoard::set_layer_visible(int layer, bool visible)
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return;
    auto& l = layers_[static_cast<std::size_t>(layer)];
    if (l.visible == visible) return;
    l.visible = visible;
    rebuild();
    ++content_version_;
    ++normals_version_;
}

void WorldBoard::set_active_layer(int layer)
{
    if (layers_.empty()) return;
    active_layer_ = std::clamp(layer, 0, static_cast<int>(layers_.size()) - 1);
}

void WorldBoard::base_pixel(int x, int y, int& r, int& g, int& b) const
{
    const int checker = std::max(base_.checker, 2);
    const bool alt = base_.mode == 1 && (((x / checker) + (y / checker)) & 1) != 0;
    const float br = alt ? base_.r2 : base_.r;
    const float bg = alt ? base_.g2 : base_.g;
    const float bb = alt ? base_.b2 : base_.b;
    r = static_cast<int>(std::lround(std::clamp(br, 0.0f, 1.0f) * 255.0f));
    g = static_cast<int>(std::lround(std::clamp(bg, 0.0f, 1.0f) * 255.0f));
    b = static_cast<int>(std::lround(std::clamp(bb, 0.0f, 1.0f) * 255.0f));
}

void WorldBoard::fill_base()
{
    fill_base_region(0, 0, width_, height_);
}

void WorldBoard::fill_base_region(int rx0, int ry0, int rx1, int ry1)
{
    rx0 = std::clamp(rx0, 0, width_);
    ry0 = std::clamp(ry0, 0, height_);
    rx1 = std::clamp(rx1, 0, width_);
    ry1 = std::clamp(ry1, 0, height_);
    for (int y = ry0; y < ry1; ++y) {
        for (int x = rx0; x < rx1; ++x) {
            int r = 0, g = 0, b = 0;
            base_pixel(x, y, r, g, b);
            const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
            albedo_[i + 0] = static_cast<std::uint8_t>(r);
            albedo_[i + 1] = static_cast<std::uint8_t>(g);
            albedo_[i + 2] = static_cast<std::uint8_t>(b);
            albedo_[i + 3] = 255;
            masks_[i + 0] = 0;
            masks_[i + 1] = 0;
            masks_[i + 2] = 0;
            masks_[i + 3] = 0;
            normals_[i + 0] = 128;
            normals_[i + 1] = 128;
            normals_[i + 2] = 255;
            normals_[i + 3] = 255;
        }
    }
}

void WorldBoard::write_pixel(int x, int y, int r, int g, int b, int height, int occ, int water,
                             int veg)
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
    albedo_[i + 0] = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
    albedo_[i + 1] = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
    albedo_[i + 2] = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
    albedo_[i + 3] = 255;
    masks_[i + 0] = static_cast<std::uint8_t>(std::clamp(height, 0, 255));
    masks_[i + 1] = static_cast<std::uint8_t>(std::clamp(occ, 0, 255));
    masks_[i + 2] = static_cast<std::uint8_t>(std::clamp(water, 0, 255));
    masks_[i + 3] = static_cast<std::uint8_t>(std::clamp(veg, 0, 255));
}

void WorldBoard::write_normal(int x, int y, int nx, int ny, int nz)
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
    normals_[i + 0] = static_cast<std::uint8_t>(std::clamp(nx, 0, 255));
    normals_[i + 1] = static_cast<std::uint8_t>(std::clamp(ny, 0, 255));
    normals_[i + 2] = static_cast<std::uint8_t>(std::clamp(nz, 0, 255));
    normals_[i + 3] = 255;
}

bool WorldBoard::placement_bounds(int resource, int cell_x, int cell_y, int& x0, int& y0,
                                  int& x1, int& y1) const
{
    if (resources_ == nullptr || resource < 0 ||
        resource >= static_cast<int>(resources_->items.size())) {
        return false;
    }
    const AtlasResource& res = resources_->items[static_cast<std::size_t>(resource)];
    if (res.kind != 0 || res.w <= 0 || res.h <= 0) return false;
    x0 = cell_x * 16 + 8 - res.w / 2;
    y0 = cell_y * 16 + 16 - res.h;
    x1 = x0 + res.w;
    y1 = y0 + res.h;
    return true;
}

void WorldBoard::apply_placement(int resource, int cell_x, int cell_y,
                                 const StampOptions& opts, int clip_x0, int clip_y0,
                                 int clip_x1, int clip_y1)
{
    if (resources_ == nullptr || resource < 0 ||
        resource >= static_cast<int>(resources_->items.size())) {
        return;
    }
    const AtlasResource& res = resources_->items[static_cast<std::size_t>(resource)];
    if (res.kind != 0 || res.w <= 0 || res.h <= 0) return;
    if (res.sheet < 0 || res.sheet >= static_cast<int>(resources_->sheets.size())) return;
    const ResourceSheet& sheet = resources_->sheets[static_cast<std::size_t>(res.sheet)];
    const int x0 = cell_x * 16 + 8 - res.w / 2;
    const int y0 = cell_y * 16 + 16 - res.h;
    const bool billboard = res.shape == 1;
    int height = opts.override_attrs
                     ? static_cast<int>(std::lround(std::clamp(opts.height, 0.0f, 1.0f) * 255.0f))
                     : res.height;
    int occ = opts.override_attrs ? (opts.occ ? 255 : 0) : res.occ;
    int water = opts.override_attrs ? (opts.water ? 255 : 0) : res.water;
    const int veg = opts.override_attrs ? (opts.veg ? 255 : 0) : res.veg;
    if (water > 0) occ = 0;
    if (billboard) {
        height = 0;
        occ = 0;
        water = 0;
    }
    for (int py = 0; py < res.h; ++py) {
        for (int px = 0; px < res.w; ++px) {
            const int sx = res.ax + px;
            const int sy = res.ay + py;
            if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) {
                continue;
            }
            const std::size_t si =
                (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
            const int a = sheet.atlas[si + 3];
            const int x = x0 + px;
            const int y = y0 + py;
            if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
            if (x < clip_x0 || y < clip_y0 || x >= clip_x1 || y >= clip_y1) continue;
            const std::size_t di = (static_cast<std::size_t>(y) * width_ + x) * 4;
            const bool visible_px = a > 0;
            int r = albedo_[di];
            int g = albedo_[di + 1];
            int b = albedo_[di + 2];
            if (visible_px) {
                const float af = static_cast<float>(a) / 255.0f;
                r = static_cast<int>(sheet.atlas[si] * af + albedo_[di] * (1.0f - af));
                g = static_cast<int>(sheet.atlas[si + 1] * af +
                                     albedo_[di + 1] * (1.0f - af));
                b = static_cast<int>(sheet.atlas[si + 2] * af +
                                     albedo_[di + 2] * (1.0f - af));
            }
            if (visible_px && !billboard) {
                if (!opts.override_attrs && si + 3 < sheet.mask_atlas.size()) {
                    write_pixel(x, y, r, g, b, sheet.mask_atlas[si],
                                sheet.mask_atlas[si + 1], sheet.mask_atlas[si + 2],
                                sheet.mask_atlas[si + 3]);
                } else {
                    write_pixel(x, y, r, g, b, height, occ, water, veg);
                }
            } else if (visible_px) {
                albedo_[di + 0] = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
                albedo_[di + 1] = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
                albedo_[di + 2] = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
                albedo_[di + 3] = 255;
            } else if (!billboard && si + 3 < sheet.mask_atlas.size()) {
                // 透明像素只接收手动修改过的遮罩 不覆盖底层 albedo/默认遮罩
                const int mh = sheet.mask_atlas[si + 0];
                const int mo = sheet.mask_atlas[si + 1];
                const int mw = sheet.mask_atlas[si + 2];
                const int mv = sheet.mask_atlas[si + 3];
                if (mh || mo || mw || mv) {
                    masks_[di + 0] = static_cast<std::uint8_t>(mh);
                    masks_[di + 1] = static_cast<std::uint8_t>(mo);
                    masks_[di + 2] = static_cast<std::uint8_t>(mw);
                    masks_[di + 3] = static_cast<std::uint8_t>(mv);
                }
            }
            if (si + 3 < sheet.normal_atlas.size()) {
                const bool normal_default = sheet.normal_atlas[si] == 128 &&
                                            sheet.normal_atlas[si + 1] == 128 &&
                                            sheet.normal_atlas[si + 2] == 255;
                if (visible_px || !normal_default) {
                    float nx = sheet.normal_atlas[si] / 255.0f * 2.0f - 1.0f;
                    float ny = sheet.normal_atlas[si + 1] / 255.0f * 2.0f - 1.0f;
                    float nz = sheet.normal_atlas[si + 2] / 255.0f * 2.0f - 1.0f;
                    nx *= res.normal_strength;
                    ny *= res.normal_strength;
                    const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz + 1.0e-6f);
                    nx *= inv;
                    ny *= inv;
                    nz *= inv;
                    write_normal(x, y,
                                 static_cast<int>(std::lround((nx * 0.5f + 0.5f) * 255.0f)),
                                 static_cast<int>(std::lround((ny * 0.5f + 0.5f) * 255.0f)),
                                 static_cast<int>(std::lround((nz * 0.5f + 0.5f) * 255.0f)));
                }
            }
        }
    }
}

void WorldBoard::rebuild()
{
    fill_base();
    for (const Layer& layer : layers_) {
        if (!layer.visible) continue;
        for (int cy = 0; cy < cell_h_; ++cy) {
            for (int cx = 0; cx < cell_w_; ++cx) {
                const BoardPlacement& p =
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
                if (p.resource < 0) continue;
                apply_placement(p.resource, cx, cy, p.options, 0, 0, width_, height_);
            }
        }
    }
    rebuild_billboards();
    // 世界级手绘法线覆盖
    for (std::size_t i = 0; i < normal_overlay_.size(); i += 4) {
        if (normal_overlay_[i + 3] == 0) continue;
        normals_[i + 0] = normal_overlay_[i + 0];
        normals_[i + 1] = normal_overlay_[i + 1];
        normals_[i + 2] = normal_overlay_[i + 2];
        normals_[i + 3] = 255;
    }
    ++normals_version_;
}

void WorldBoard::rebuild_billboards()
{
    billboards_.clear();
    if (resources_ == nullptr) return;
    for (const Layer& layer : layers_) {
        if (!layer.visible) continue;
        for (int cy = 0; cy < cell_h_; ++cy) {
            for (int cx = 0; cx < cell_w_; ++cx) {
                const BoardPlacement& p =
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
                if (p.resource < 0 ||
                    p.resource >= static_cast<int>(resources_->items.size())) {
                    continue;
                }
                const AtlasResource& res =
                    resources_->items[static_cast<std::size_t>(p.resource)];
                if (res.kind == 0 && res.shape == 1) {
                    BillboardInstance b;
                    b.resource = p.resource;
                    b.cell_x = cx;
                    b.cell_y = cy;
                    b.height_norm = p.options.override_attrs ? p.options.height
                                                             : res.height / 255.0f;
                    billboards_.push_back(b);
                }
            }
        }
    }
}

void WorldBoard::rebuild_region(int rx0, int ry0, int rx1, int ry1)
{
    rx0 = std::clamp(rx0, 0, width_);
    ry0 = std::clamp(ry0, 0, height_);
    rx1 = std::clamp(rx1, 0, width_);
    ry1 = std::clamp(ry1, 0, height_);
    if (rx0 >= rx1 || ry0 >= ry1) return;
    fill_base_region(rx0, ry0, rx1, ry1);
    for (const Layer& layer : layers_) {
        if (!layer.visible) continue;
        for (int cy = 0; cy < cell_h_; ++cy) {
            for (int cx = 0; cx < cell_w_; ++cx) {
                const BoardPlacement& p =
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
                if (p.resource < 0) continue;
                int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
                if (!placement_bounds(p.resource, cx, cy, bx0, by0, bx1, by1)) continue;
                if (bx1 <= rx0 || bx0 >= rx1 || by1 <= ry0 || by0 >= ry1) continue;
                apply_placement(p.resource, cx, cy, p.options, rx0, ry0, rx1, ry1);
            }
        }
    }
    for (int y = ry0; y < ry1; ++y) {
        for (int x = rx0; x < rx1; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
            if (normal_overlay_[i + 3] == 0) continue;
            normals_[i + 0] = normal_overlay_[i + 0];
            normals_[i + 1] = normal_overlay_[i + 1];
            normals_[i + 2] = normal_overlay_[i + 2];
            normals_[i + 3] = 255;
        }
    }
    rebuild_billboards();
    ++normals_version_;
}

void WorldBoard::rebuild_region_for_changes(const std::vector<CellChange>& changes)
{
    int x0 = width_;
    int y0 = height_;
    int x1 = 0;
    int y1 = 0;
    for (const CellChange& c : changes) {
        for (const BoardPlacement* p : {&c.before, &c.after}) {
            if (p->resource < 0) continue;
            int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
            if (!placement_bounds(p->resource, c.cx, c.cy, bx0, by0, bx1, by1)) continue;
            x0 = std::min(x0, bx0);
            y0 = std::min(y0, by0);
            x1 = std::max(x1, bx1);
            y1 = std::max(y1, by1);
        }
    }
    if (x0 < x1 && y0 < y1) {
        rebuild_region(x0, y0, x1, y1);
    } else {
        rebuild_billboards();
        ++normals_version_;
    }
}

void WorldBoard::set_base(const BoardBase& base)
{
    base_ = base;
    rebuild();
    ++content_version_;
}

void WorldBoard::stamp(int resource_index, int cell_x, int cell_y,
                       const StampOptions& options)
{
    place_at(active_layer_, cell_x, cell_y, resource_index, options);
}

void WorldBoard::erase_cell(int cell_x, int cell_y)
{
    remove_at(active_layer_, cell_x, cell_y);
}

void WorldBoard::place_at(int layer, int cell_x, int cell_y, int resource,
                          const StampOptions& options)
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return;
    if (cell_x < 0 || cell_y < 0 || cell_x >= cell_w_ || cell_y >= cell_h_) return;
    BoardPlacement& p = layers_[static_cast<std::size_t>(layer)]
                            .cells[static_cast<std::size_t>(cell_y) * cell_w_ + cell_x];
    CellChange change;
    change.layer = layer;
    change.cx = cell_x;
    change.cy = cell_y;
    change.before = p;
    p.resource = resource;
    p.options = options;
    change.after = p;
    rebuild_region_for_changes({change});
    ++content_version_;
    push_cell_op({change});
}

void WorldBoard::remove_at(int layer, int cell_x, int cell_y)
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return;
    if (cell_x < 0 || cell_y < 0 || cell_x >= cell_w_ || cell_y >= cell_h_) return;
    BoardPlacement& p = layers_[static_cast<std::size_t>(layer)]
                            .cells[static_cast<std::size_t>(cell_y) * cell_w_ + cell_x];
    if (p.resource < 0) return;
    CellChange change;
    change.layer = layer;
    change.cx = cell_x;
    change.cy = cell_y;
    change.before = p;
    p = BoardPlacement{};
    change.after = p;
    rebuild_region_for_changes({change});
    ++content_version_;
    push_cell_op({change});
}

void WorldBoard::move_placement(int layer, int from_x, int from_y, int to_x, int to_y)
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return;
    if (from_x < 0 || from_y < 0 || from_x >= cell_w_ || from_y >= cell_h_) return;
    if (to_x < 0 || to_y < 0 || to_x >= cell_w_ || to_y >= cell_h_) return;
    if (from_x == to_x && from_y == to_y) return;
    auto& cells = layers_[static_cast<std::size_t>(layer)].cells;
    BoardPlacement& from = cells[static_cast<std::size_t>(from_y) * cell_w_ + from_x];
    if (from.resource < 0) return;
    BoardPlacement& to = cells[static_cast<std::size_t>(to_y) * cell_w_ + to_x];
    CellChange c_from;
    c_from.layer = layer;
    c_from.cx = from_x;
    c_from.cy = from_y;
    c_from.before = from;
    CellChange c_to;
    c_to.layer = layer;
    c_to.cx = to_x;
    c_to.cy = to_y;
    c_to.before = to;
    to = from;
    from = BoardPlacement{};
    c_from.after = from;
    c_to.after = to;
    rebuild_region_for_changes({c_from, c_to});
    ++content_version_;
    push_cell_op({c_from, c_to});
}

void WorldBoard::set_placement_options(int layer, int cell_x, int cell_y,
                                       const StampOptions& options)
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return;
    if (cell_x < 0 || cell_y < 0 || cell_x >= cell_w_ || cell_y >= cell_h_) return;
    BoardPlacement& p = layers_[static_cast<std::size_t>(layer)]
                            .cells[static_cast<std::size_t>(cell_y) * cell_w_ + cell_x];
    if (p.resource < 0) return;
    CellChange change;
    change.layer = layer;
    change.cx = cell_x;
    change.cy = cell_y;
    change.before = p;
    p.options = options;
    change.after = p;
    rebuild_region_for_changes({change});
    ++content_version_;
    push_cell_op({change});
}

BoardPlacement WorldBoard::placement_at(int layer, int cell_x, int cell_y) const
{
    if (layer < 0 || layer >= static_cast<int>(layers_.size())) return {};
    if (cell_x < 0 || cell_y < 0 || cell_x >= cell_w_ || cell_y >= cell_h_) return {};
    return layers_[static_cast<std::size_t>(layer)]
        .cells[static_cast<std::size_t>(cell_y) * cell_w_ + cell_x];
}

MapPick WorldBoard::pick(float world_x, float world_y) const
{
    if (resources_ == nullptr) return {};
    // 先找 sprite alpha 命中 检测所有可见层的竖直 sprite
    for (int li = static_cast<int>(layers_.size()) - 1; li >= 0; --li) {
        const Layer& layer = layers_[static_cast<std::size_t>(li)];
        if (!layer.visible) continue;
        for (int cy = 0; cy < cell_h_; ++cy) {
            for (int cx = 0; cx < cell_w_; ++cx) {
                const BoardPlacement& p =
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
                if (p.resource < 0 || p.resource >= static_cast<int>(resources_->items.size())) {
                    continue;
                }
                const AtlasResource& res =
                    resources_->items[static_cast<std::size_t>(p.resource)];
                if (res.kind != 0 || res.shape != 1) continue;
                const int x0 = cx * 16 + 8 - res.w / 2;
                const int y0 = cy * 16 + 16 - res.h;
                const int px = static_cast<int>(std::floor(world_x)) - x0;
                const int py = static_cast<int>(std::floor(world_y)) - y0;
                if (px < 0 || py < 0 || px >= res.w || py >= res.h) continue;
                if (res.sheet < 0 || res.sheet >= static_cast<int>(resources_->sheets.size()))
                    continue;
                const ResourceSheet& sheet =
                    resources_->sheets[static_cast<std::size_t>(res.sheet)];
                const int sx = res.ax + px;
                const int sy = res.ay + py;
                if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) {
                    continue;
                }
                if (sheet.atlas[(static_cast<std::size_t>(sy) * sheet.atlas_w + sx) *
                                          4 +
                                      3] >= 96) {
                    return {li, cx, cy, p.resource};
                }
            }
        }
    }
    const int cx = static_cast<int>(std::floor(world_x / 16.0f));
    const int cy = static_cast<int>(std::floor(world_y / 16.0f));
    for (int li = static_cast<int>(layers_.size()) - 1; li >= 0; --li) {
        const Layer& layer = layers_[static_cast<std::size_t>(li)];
        if (!layer.visible) continue;
        if (cx < 0 || cy < 0 || cx >= cell_w_ || cy >= cell_h_) continue;
        const BoardPlacement& p =
            layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
        if (p.resource >= 0) return {li, cx, cy, p.resource};
    }
    return {-1, cx, cy, -1};
}

void WorldBoard::clear_stamps()
{
    push_full_snapshot();
    for (Layer& layer : layers_) {
        layer.cells.assign(static_cast<std::size_t>(cell_w_) * cell_h_, BoardPlacement{});
    }
    rebuild();
    ++content_version_;
}

void WorldBoard::place_light(float x, float y, float radius, float intensity, float warm)
{
    if (lights_.size() >= 32) lights_.erase(lights_.begin());
    SceneLight l;
    l.x = x;
    l.y = y;
    l.radius = radius;
    l.intensity = intensity;
    l.warm = warm;
    lights_.push_back(l);
    ++lights_version_;
}

void WorldBoard::remove_light_near(float x, float y, float max_dist)
{
    int best = -1;
    float best_d = max_dist;
    for (std::size_t i = 0; i < lights_.size(); ++i) {
        const float dx = lights_[i].x - x;
        const float dy = lights_[i].y - y;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d < best_d) {
            best_d = d;
            best = static_cast<int>(i);
        }
    }
    if (best >= 0) {
        lights_.erase(lights_.begin() + best);
        ++lights_version_;
    }
}

void WorldBoard::clear_lights()
{
    if (lights_.empty()) return;
    lights_.clear();
    ++lights_version_;
}

void WorldBoard::set_lights(const std::vector<SceneLight>& lights)
{
    lights_ = lights;
    if (lights_.size() > 32) lights_.resize(32);
    ++lights_version_;
}

void WorldBoard::paint_normal(float world_x, float world_y, float radius, float nx, float ny)
{
    const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
    const int size = std::max(1, static_cast<int>(std::lround(radius)));
    const int start = -((size - 1) / 2);
    const int cx = static_cast<int>(std::floor(world_x));
    const int cy = static_cast<int>(std::floor(world_y));
    for (int by = 0; by < size; ++by) {
        for (int bx = 0; bx < size; ++bx) {
            const int x = cx + start + bx;
            const int y = cy + start + by;
            if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
            const float w = 1.0f;
            const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
            float ox = normals_[i] / 255.0f * 2.0f - 1.0f;
            float oy = normals_[i + 1] / 255.0f * 2.0f - 1.0f;
            float oz = normals_[i + 2] / 255.0f * 2.0f - 1.0f;
            ox = ox * (1.0f - w) + nx * w;
            oy = oy * (1.0f - w) + ny * w;
            oz = oz * (1.0f - w) + nz * w;
            const float inv = 1.0f / std::sqrt(ox * ox + oy * oy + oz * oz + 1.0e-6f);
            ox *= inv;
            oy *= inv;
            oz *= inv;
            const int ex = static_cast<int>(std::lround((ox * 0.5f + 0.5f) * 255.0f));
            const int ey = static_cast<int>(std::lround((oy * 0.5f + 0.5f) * 255.0f));
            const int ez = static_cast<int>(std::lround((oz * 0.5f + 0.5f) * 255.0f));
            write_normal(x, y, ex, ey, ez);
            normal_overlay_[i + 0] = static_cast<std::uint8_t>(std::clamp(ex, 0, 255));
            normal_overlay_[i + 1] = static_cast<std::uint8_t>(std::clamp(ey, 0, 255));
            normal_overlay_[i + 2] = static_cast<std::uint8_t>(std::clamp(ez, 0, 255));
            normal_overlay_[i + 3] = 255;
        }
    }
    ++normals_version_;
}

void WorldBoard::erase_normal(float world_x, float world_y, float radius)
{
    const int size = std::max(1, static_cast<int>(std::lround(radius)));
    const int start = -((size - 1) / 2);
    const int cx = static_cast<int>(std::floor(world_x));
    const int cy = static_cast<int>(std::floor(world_y));
    for (int by = 0; by < size; ++by) {
        for (int bx = 0; bx < size; ++bx) {
            const int x = cx + start + bx;
            const int y = cy + start + by;
            if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
            const std::size_t i = (static_cast<std::size_t>(y) * width_ + x) * 4;
            normal_overlay_[i + 0] = 0;
            normal_overlay_[i + 1] = 0;
            normal_overlay_[i + 2] = 0;
            normal_overlay_[i + 3] = 0;
        }
    }
    const int r = std::max(1, (size - 1) / 2 + size);
    rebuild_region(cx - r - 1, cy - r - 1, cx + r + 2, cy + r + 2);
    ++normals_version_;
}

WorldBoard::FullSnapshot WorldBoard::capture_snapshot() const
{
    FullSnapshot s;
    s.width = width_;
    s.height = height_;
    s.cell_w = cell_w_;
    s.cell_h = cell_h_;
    s.layers = layers_;
    s.lights = lights_;
    s.normal_overlay = normal_overlay_;
    s.active_layer = active_layer_;
    return s;
}

void WorldBoard::restore_snapshot(const FullSnapshot& s)
{
    width_ = s.width;
    height_ = s.height;
    cell_w_ = s.cell_w;
    cell_h_ = s.cell_h;
    layers_ = s.layers;
    lights_ = s.lights;
    normal_overlay_ = s.normal_overlay;
    active_layer_ = s.active_layer;
    albedo_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    masks_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    normals_.assign(static_cast<std::size_t>(width_) * height_ * 4, 0);
    if (normal_overlay_.size() != albedo_.size()) {
        normal_overlay_.assign(albedo_.size(), 0);
    }
    rebuild();
    ++content_version_;
    ++lights_version_;
}

void WorldBoard::push_full_snapshot()
{
    HistoryOp op;
    op.full = true;
    op.snapshot = capture_snapshot();
    undo_.push_back(std::move(op));
    if (undo_.size() > 16) undo_.erase(undo_.begin());
    redo_.clear();
}

void WorldBoard::push_cell_op(std::vector<CellChange> changes)
{
    HistoryOp op;
    op.cells = std::move(changes);
    undo_.push_back(std::move(op));
    if (undo_.size() > 128) undo_.erase(undo_.begin());
    redo_.clear();
}

void WorldBoard::apply_cell(const CellChange& change, bool forward)
{
    if (change.layer < 0 || change.layer >= static_cast<int>(layers_.size())) return;
    if (change.cx < 0 || change.cy < 0 || change.cx >= cell_w_ || change.cy >= cell_h_) return;
    layers_[static_cast<std::size_t>(change.layer)]
        .cells[static_cast<std::size_t>(change.cy) * cell_w_ + change.cx] =
        forward ? change.after : change.before;
}

bool WorldBoard::undo()
{
    if (undo_.empty()) return false;
    HistoryOp op = std::move(undo_.back());
    undo_.pop_back();
    if (op.full) {
        restore_snapshot(op.snapshot);
    } else {
        for (auto it = op.cells.rbegin(); it != op.cells.rend(); ++it) {
            apply_cell(*it, false);
        }
        rebuild_region_for_changes(op.cells);
        ++content_version_;
    }
    redo_.push_back(std::move(op));
    return true;
}

bool WorldBoard::redo()
{
    if (redo_.empty()) return false;
    HistoryOp op = std::move(redo_.back());
    redo_.pop_back();
    if (op.full) {
        restore_snapshot(op.snapshot);
    } else {
        for (const CellChange& c : op.cells) apply_cell(c, true);
        rebuild_region_for_changes(op.cells);
        ++content_version_;
    }
    undo_.push_back(std::move(op));
    return true;
}

bool WorldBoard::save_document(const std::string& path) const
{
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << "world 1\n";
    out << "size " << width_ << ' ' << height_ << ' ' << cell_w_ << ' ' << cell_h_ << '\n';
    out << "base " << base_.mode << ' ' << base_.r << ' ' << base_.g << ' ' << base_.b << ' '
        << base_.r2 << ' ' << base_.g2 << ' ' << base_.b2 << ' ' << base_.checker << '\n';
    out << "layers " << layers_.size() << '\n';
    for (const Layer& layer : layers_) {
        int count = 0;
        for (const BoardPlacement& p : layer.cells) {
            if (p.resource >= 0) ++count;
        }
        out << "layer " << layer.name << ' ' << (layer.visible ? 1 : 0) << ' ' << cell_w_ << ' '
            << cell_h_ << ' ' << count << '\n';
        for (int cy = 0; cy < cell_h_; ++cy) {
            for (int cx = 0; cx < cell_w_; ++cx) {
                const BoardPlacement& p =
                    layer.cells[static_cast<std::size_t>(cy) * cell_w_ + cx];
                if (p.resource < 0) continue;
                out << cx << ' ' << cy << ' ' << p.resource << ' '
                    << (p.options.override_attrs ? 1 : 0) << ' ' << p.options.height << ' '
                    << (p.options.occ ? 1 : 0) << ' ' << (p.options.water ? 1 : 0) << ' '
                    << (p.options.veg ? 1 : 0) << '\n';
            }
        }
    }
    out << "lights " << lights_.size() << '\n';
    for (const SceneLight& l : lights_) {
        out << l.x << ' ' << l.y << ' ' << l.radius << ' ' << l.intensity << ' ' << l.warm
            << '\n';
    }
    return true;
}

bool WorldBoard::load_document(const std::string& path, std::string& error)
{
    std::ifstream in(path);
    if (!in) {
        error = "cannot open " + path;
        return false;
    }
    std::string magic;
    int version = 0;
    if (!(in >> magic >> version) || magic != "world" || version != 1) {
        error = "bad document header";
        return false;
    }
    int nw = 0, nh = 0, cw = 0, ch = 0;
    std::string key;
    if (!(in >> key) || key != "size" || !(in >> nw >> nh >> cw >> ch)) {
        error = "bad document size";
        return false;
    }
    if (nw <= 0 || nh <= 0 || nw > 2040 || nh > 2040 || cw <= 0 || ch <= 0) {
        error = "unsupported document size";
        return false;
    }
    BoardBase base;
    if (!(in >> key) || key != "base" ||
        !(in >> base.mode >> base.r >> base.g >> base.b >> base.r2 >> base.g2 >> base.b2 >>
          base.checker)) {
        error = "bad document base";
        return false;
    }
    int layer_count = 0;
    if (!(in >> key) || key != "layers" || !(in >> layer_count) || layer_count <= 0 ||
        layer_count > 64) {
        error = "bad document layers";
        return false;
    }
    std::vector<Layer> new_layers;
    for (int li = 0; li < layer_count; ++li) {
        Layer layer;
        int visible = 1, lw = 0, lh = 0, count = 0;
        if (!(in >> key) || key != "layer" ||
            !(in >> layer.name >> visible >> lw >> lh >> count)) {
            error = "bad document layer";
            return false;
        }
        layer.visible = visible != 0;
        layer.cells.assign(static_cast<std::size_t>(cw) * ch, BoardPlacement{});
        for (int i = 0; i < count; ++i) {
            int cx = 0, cy = 0, res = -1, override_flag = 0;
            float height = 0.5f;
            int occ = 0, water = 0, veg = 0;
            in >> cx >> cy >> res >> override_flag >> height >> occ >> water >> veg;
            if (!in) {
                error = "bad document cell";
                return false;
            }
            if (cx < 0 || cy < 0 || cx >= cw || cy >= ch || res < 0) continue;
            BoardPlacement p;
            p.resource = res;
            p.options.override_attrs = override_flag != 0;
            p.options.height = height;
            p.options.occ = occ != 0;
            p.options.water = water != 0;
            p.options.veg = veg != 0;
            layer.cells[static_cast<std::size_t>(cy) * cw + cx] = p;
        }
        new_layers.push_back(std::move(layer));
    }
    int light_count = 0;
    if (!(in >> key) || key != "lights" || !(in >> light_count) || light_count < 0 ||
        light_count > 32) {
        error = "bad document lights";
        return false;
    }
    std::vector<SceneLight> new_lights;
    for (int i = 0; i < light_count; ++i) {
        SceneLight l;
        if (!(in >> l.x >> l.y >> l.radius >> l.intensity >> l.warm)) {
            error = "bad document light";
            return false;
        }
        new_lights.push_back(l);
    }
    push_full_snapshot();
    width_ = nw;
    height_ = nh;
    cell_w_ = cw;
    cell_h_ = ch;
    base_ = base;
    layers_ = std::move(new_layers);
    lights_ = std::move(new_lights);
    normal_overlay_.assign(static_cast<std::size_t>(nw) * nh * 4, 0);
    active_layer_ = 0;
    albedo_.assign(static_cast<std::size_t>(nw) * nh * 4, 0);
    masks_.assign(static_cast<std::size_t>(nw) * nh * 4, 0);
    normals_.assign(static_cast<std::size_t>(nw) * nh * 4, 0);
    rebuild();
    ++content_version_;
    ++normals_version_;
    ++lights_version_;
    return true;
}
} // namespace xstudio
