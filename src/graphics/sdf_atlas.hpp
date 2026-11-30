#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xel::graphics
{
class SdfAtlas
{
public:
    struct Icon
    {
        std::string name;
        int col = 0;
        int row = 0;
    };

    bool load(const std::string& png_path, const std::string& json_path, std::string* error = nullptr);
    // 测试用：直接给像素与元数据跳过文件 IO
    bool adopt(int width, int height, int cell, int margin, float px_range,
               std::vector<unsigned char> rgba, std::vector<Icon> icons);

    bool valid() const { return width_ > 0 && height_ > 0 && cell_ > 0; }
    int width() const { return width_; }
    int height() const { return height_; }
    int cell() const { return cell_; }
    // 图集烘焙时的距离范围（像素）；描边/发光需要它，AA 本身不需要
    float px_range() const { return px_range_; }
    int margin() const { return margin_; }
    uint64_t revision() const { return revision_; }
    const std::vector<unsigned char>& pixels() const { return pixels_; }
    const std::vector<Icon>& icons() const { return icons_; }

    int icon_count() const { return static_cast<int>(icons_.size()); }
    int icon_index(std::string_view name) const;

    bool icon_uv(int index, glm::vec4& uv) const;

private:
    int width_ = 0;
    int height_ = 0;
    int cell_ = 0;
    int margin_ = 0;
    float px_range_ = 0.0f;
    std::vector<unsigned char> pixels_;
    std::vector<Icon> icons_;
    uint64_t revision_ = 0;
};
} // namespace xel::graphics
