#pragma once

#include "font_atlas.hpp"

#include <string>
#include <vector>

namespace xel::graphics
{
struct FontCandidate
{
    std::string path;
    int face_index = 0;
    std::string family;
};

// 返回按优先级排好序的候选字体列表：环境变量覆盖 -> 系统字体目录扫描 -> 固定预设
// COSINE_CJK_FONT_FACE 独立生效 会覆盖所有候选的 face index
std::vector<FontCandidate> find_font_candidates();
FontCandidate find_cjk_font();

struct FontAtlasBuildOptions
{
    std::string font_path;
    int face_index = 0;
    int pixel_size = 16;
    int atlas_size = 2048;
    std::string coverage_file;
    std::vector<char32_t> extra_codepoints;
};

bool build_font_atlas(const FontAtlasBuildOptions& options, FontAtlas& out, std::string* error = nullptr);
} // namespace xel::graphics
