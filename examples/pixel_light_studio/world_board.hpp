// 可编辑世界文档：分层网格 + 底板 + 像素法线覆盖 + 灯火
#pragma once

#include "resource_map.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace xstudio
{
struct BoardBase
{
    int mode = 0; // 0=单色 1=棋盘网格
    float r = 0.20f;
    float g = 0.22f;
    float b = 0.26f;
    float r2 = 0.27f;
    float g2 = 0.29f;
    float b2 = 0.33f;
    int checker = 32;
};

struct StampOptions
{
    bool override_attrs = false;
    float height = 0.5f;
    bool occ = false;
    bool water = false;
    bool veg = false;
};

struct BillboardInstance
{
    int resource = -1;
    int cell_x = 0;
    int cell_y = 0;
    float height_norm = 0.5f;
};

struct BoardPlacement
{
    int resource = -1;
    StampOptions options;
};

struct MapPick
{
    int layer = -1;
    int cell_x = 0;
    int cell_y = 0;
    int resource = -1;
};

class WorldBoard
{
public:
    void init(int width, int height, const ResourceAtlas* resources);
    void reset_test_board();
    void load_layers(int width_tiles, int height_tiles,
                          const std::vector<StudioMapLayer>& layers);

    const BoardBase& base() const { return base_; }
    void set_base(const BoardBase& base);

    int active_layer() const { return active_layer_; }
    void set_active_layer(int layer);
    int layer_count() const { return static_cast<int>(layers_.size()); }
    const std::string& layer_name(int layer) const;
    bool layer_visible(int layer) const;
    void set_layer_visible(int layer, bool visible);

    void stamp(int resource_index, int cell_x, int cell_y, const StampOptions& options);
    void erase_cell(int cell_x, int cell_y);
    void clear_stamps();
    void place_at(int layer, int cell_x, int cell_y, int resource,
                  const StampOptions& options);
    void remove_at(int layer, int cell_x, int cell_y);
    void move_placement(int layer, int from_x, int from_y, int to_x, int to_y);
    void set_placement_options(int layer, int cell_x, int cell_y,
                               const StampOptions& options);
    BoardPlacement placement_at(int layer, int cell_x, int cell_y) const;
    MapPick pick(float world_x, float world_y) const;

    void place_light(float x, float y, float radius, float intensity, float warm);
    void remove_light_near(float x, float y, float max_dist);
    void clear_lights();
    void set_lights(const std::vector<SceneLight>& lights);
    void paint_normal(float world_x, float world_y, float radius, float nx, float ny);
    void erase_normal(float world_x, float world_y, float radius);

    int width() const { return width_; }
    int height() const { return height_; }
    int tile_width() const { return cell_w_; }
    int tile_height() const { return cell_h_; }
    const std::vector<std::uint8_t>& albedo() const { return albedo_; }
    const std::vector<std::uint8_t>& masks() const { return masks_; }
    const std::vector<std::uint8_t>& normals() const { return normals_; }
    const std::vector<SceneLight>& lights() const { return lights_; }
    const std::vector<BillboardInstance>& billboards() const { return billboards_; }

    std::uint32_t content_version() const { return content_version_; }
    std::uint32_t normals_version() const { return normals_version_; }
    std::uint32_t lights_version() const { return lights_version_; }

    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    bool undo();
    bool redo();
    bool save_document(const std::string& path) const;
    bool load_document(const std::string& path, std::string& error);

private:
    struct Layer
    {
        std::string name;
        bool visible = true;
        std::vector<BoardPlacement> cells;
    };

    struct CellChange
    {
        int layer = 0;
        int cx = 0;
        int cy = 0;
        BoardPlacement before;
        BoardPlacement after;
    };

    struct FullSnapshot
    {
        int width = 0;
        int height = 0;
        int cell_w = 0;
        int cell_h = 0;
        std::vector<Layer> layers;
        std::vector<SceneLight> lights;
        std::vector<std::uint8_t> normal_overlay;
        int active_layer = 0;
    };

    struct HistoryOp
    {
        bool full = false;
        FullSnapshot snapshot;
        std::vector<CellChange> cells;
    };

    FullSnapshot capture_snapshot() const;
    void restore_snapshot(const FullSnapshot& snapshot);
    void push_full_snapshot();
    void push_cell_op(std::vector<CellChange> changes);
    void apply_cell(const CellChange& change, bool forward);

    void base_pixel(int x, int y, int& r, int& g, int& b) const;
    void fill_base();
    void fill_base_region(int x0, int y0, int x1, int y1);
    bool placement_bounds(int resource, int cell_x, int cell_y, int& x0, int& y0, int& x1,
                          int& y1) const;
    void apply_placement(int resource, int cell_x, int cell_y, const StampOptions& options,
                         int clip_x0, int clip_y0, int clip_x1, int clip_y1);
    void rebuild();
    void rebuild_region(int x0, int y0, int x1, int y1);
    void rebuild_region_for_changes(const std::vector<CellChange>& changes);
    void rebuild_billboards();
    void write_pixel(int x, int y, int r, int g, int b, int height, int occ, int water, int veg);
    void write_normal(int x, int y, int nx, int ny, int nz);

    int width_ = 0;
    int height_ = 0;
    int cell_w_ = 0;
    int cell_h_ = 0;
    const ResourceAtlas* resources_ = nullptr;
    BoardBase base_;
    std::vector<std::uint8_t> albedo_;
    std::vector<std::uint8_t> masks_;
    std::vector<std::uint8_t> normals_;
    std::vector<std::uint8_t> normal_overlay_; // 世界级手绘法线 RGBA alpha 为覆盖标记
    std::vector<Layer> layers_;
    int active_layer_ = 0;
    std::vector<BillboardInstance> billboards_;
    std::vector<SceneLight> lights_;
    std::uint32_t content_version_ = 0;
    std::uint32_t normals_version_ = 0;
    std::uint32_t lights_version_ = 0;
    int test_width_ = 960;
    int test_height_ = 720;
    std::vector<HistoryOp> undo_;
    std::vector<HistoryOp> redo_;
};
} // namespace xstudio
