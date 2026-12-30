#include "font_atlas_builder.hpp"
#include "font_face.hpp"
#include "core/utf8.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_set>
#include <utility>

namespace
{
std::vector<char32_t> common_punctuation()
{
    const std::string text = "，。！？：；“”‘’（）【】《》、…—·￥";
    std::vector<char32_t> out;
    std::size_t index = 0;
    while (index < text.size()) {
        out.push_back(xel::graphics::utf8_decode(text, index));
    }
    return out;
}

std::vector<char32_t> read_coverage_file(const std::string& path, std::vector<char32_t> existing)
{
    if (path.empty()) return existing;

    std::ifstream file(path, std::ios::binary);
    if (!file) return existing;

    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::size_t index = 0;
    while (index < content.size()) {
        const char32_t codepoint = xel::graphics::utf8_decode(content, index);
        if (codepoint >= 32) existing.push_back(codepoint);
    }
    return existing;
}

std::vector<char32_t> build_coverage(const xel::graphics::FontAtlasBuildOptions& options)
{
    std::vector<char32_t> codepoints;
    for (char32_t c = 32; c < 127; ++c) codepoints.push_back(c);

    const auto punctuation = common_punctuation();
    codepoints.insert(codepoints.end(), punctuation.begin(), punctuation.end());
    codepoints.insert(codepoints.end(), options.extra_codepoints.begin(), options.extra_codepoints.end());
    codepoints = read_coverage_file(options.coverage_file, std::move(codepoints));

    std::unordered_set<char32_t> seen;
    std::vector<char32_t> unique;
    unique.reserve(codepoints.size());
    for (char32_t codepoint : codepoints) {
        if (seen.insert(codepoint).second) unique.push_back(codepoint);
    }
    return unique;
}
} // namespace

namespace
{
std::string lower_ascii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

int candidate_score(const std::string& filename)
{
    const std::string name = lower_ascii(filename);
    struct Rule { const char* token; int score; };
    static constexpr Rule rules[] = {
        {"msyh", 10}, {"msjh", 12}, {"simhei", 20}, {"simsun", 24},
        {"deng", 28}, {"simkai", 30}, {"simfang", 32},
        {"notosanscjk", 40}, {"notoserifcjk", 42}, {"sourcehansans", 44},
        {"sourcehanserif", 46}, {"wqy", 50}, {"arialuni", 60},
    };
    for (const auto& rule : rules) {
        if (name.find(rule.token) != std::string::npos) return rule.score;
    }
    if (name.find("cjk") != std::string::npos || name.find("han") != std::string::npos) {
        return 70;
    }
    return -1;
}

std::string candidate_family(const std::string& filename)
{
    const std::string name = lower_ascii(std::filesystem::path(filename).filename().string());
    if (name.find("msyh") != std::string::npos) return "Microsoft YaHei";
    if (name.find("simhei") != std::string::npos) return "SimHei";
    if (name.find("simsun") != std::string::npos) return "SimSun";
    if (name.find("deng") != std::string::npos) return "DengXian";
    if (name.find("noto") != std::string::npos) return "Noto Sans CJK";
    if (name.find("sourcehan") != std::string::npos) return "Source Han Sans";
    if (name.find("wqy") != std::string::npos) return "WenQuanYi";
    return "system font";
}

void append_scanned_candidates(const std::filesystem::path& dir,
                               std::vector<xel::graphics::FontCandidate>& out,
                               std::size_t max_scan = 120)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return;
    std::vector<std::pair<int, std::string>> found;
    std::size_t scanned = 0;
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end;
         !ec && it != end && scanned < max_scan; it.increment(ec), ++scanned) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = lower_ascii(it->path().extension().string());
        if (ext != ".ttc" && ext != ".ttf" && ext != ".otf") continue;
        const std::string filename = it->path().filename().string();
        const int score = candidate_score(filename);
        if (score >= 0) found.emplace_back(score, it->path().string());
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second < b.second;
    });
    for (const auto& [score, path] : found) {
        (void)score;
        out.push_back({path, 0, candidate_family(path)});
    }
}
} // namespace

namespace xel::graphics
{
std::vector<FontCandidate> find_font_candidates()
{
    std::vector<FontCandidate> candidates;
    int face_override = -1;
    if (const char* face = std::getenv("COSINE_CJK_FONT_FACE"); face && *face) {
        face_override = std::max(0, std::atoi(face));
    }

    std::error_code ec;
    if (const char* env = std::getenv("COSINE_CJK_FONT"); env && *env) {
        FontCandidate candidate{env, face_override >= 0 ? face_override : 0, "COSINE_CJK_FONT"};
        if (std::filesystem::exists(candidate.path, ec)) candidates.push_back(std::move(candidate));
    }

#ifdef _WIN32
    std::vector<FontCandidate> presets = {
        {"C:/Windows/Fonts/msyh.ttc", 0, "Microsoft YaHei"},
        {"C:/Windows/Fonts/msyhbd.ttc", 0, "Microsoft YaHei Bold"},
        {"C:/Windows/Fonts/simhei.ttf", 0, "SimHei"},
        {"C:/Windows/Fonts/simsun.ttc", 0, "SimSun"},
        {"C:/Windows/Fonts/msjh.ttc", 0, "Microsoft JhengHei"},
        {"C:/Windows/Fonts/Deng.ttf", 0, "DengXian"},
    };
    std::filesystem::path fonts_dir = "C:/Windows/Fonts";
    if (const char* windir = std::getenv("WINDIR"); windir && *windir) {
        fonts_dir = std::filesystem::path(windir) / "Fonts";
    }
    presets[0].path = (fonts_dir / "msyh.ttc").string();
    presets[1].path = (fonts_dir / "msyhbd.ttc").string();
    presets[2].path = (fonts_dir / "simhei.ttf").string();
    presets[3].path = (fonts_dir / "simsun.ttc").string();
    presets[4].path = (fonts_dir / "msjh.ttc").string();
    presets[5].path = (fonts_dir / "Deng.ttf").string();
#else
    std::vector<FontCandidate> presets = {
        {"/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", 2, "Noto Sans CJK"},
        {"/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc", 2, "Noto Sans CJK"},
        {"/usr/share/fonts/adobe-source-han-sans/SourceHanSansCN-Regular.otf", 0, "Source Han Sans"},
        {"/usr/share/fonts/wenquanyi/wqy-zenhei/wqy-zenhei.ttc", 0, "WenQuanYi"},
        {"/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", 2, "Noto Sans CJK"},
    };
#endif
    for (auto candidate : presets) {
        if (face_override >= 0) candidate.face_index = face_override;
        if (std::filesystem::exists(candidate.path, ec)) candidates.push_back(std::move(candidate));
    }

#ifdef _WIN32
    append_scanned_candidates(fonts_dir, candidates);
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local) {
        append_scanned_candidates(std::filesystem::path(local) / "Microsoft/Windows/Fonts", candidates);
    }
#else
    append_scanned_candidates("/usr/share/fonts", candidates, 240);
    append_scanned_candidates("/usr/local/share/fonts", candidates, 120);
    if (const char* home = std::getenv("HOME"); home && *home) {
        append_scanned_candidates(std::filesystem::path(home) / ".fonts", candidates, 80);
    }
#endif

    std::vector<FontCandidate> unique;
    for (auto& candidate : candidates) {
        const bool duplicate = std::any_of(unique.begin(), unique.end(), [&](const FontCandidate& c) {
            return c.path == candidate.path && c.face_index == candidate.face_index;
        });
        if (!duplicate) unique.push_back(std::move(candidate));
    }
    return unique;
}

FontCandidate find_cjk_font()
{
    const auto candidates = find_font_candidates();
    return candidates.empty() ? FontCandidate{} : candidates.front();
}

bool build_font_atlas(const FontAtlasBuildOptions& options, FontAtlas& out, std::string* error)
{
    if (options.font_path.empty()) {
        if (error) *error = "font path is empty";
        return false;
    }
    if (options.atlas_size < 64 || options.pixel_size <= 0) {
        if (error) *error = "invalid atlas size or pixel size";
        return false;
    }

    FontFace face;
    if (!face.load(options.font_path, options.face_index, options.pixel_size)) {
        if (error) *error = "failed to open font: " + options.font_path;
        return false;
    }

    out.begin_generated(options.atlas_size, face.metrics(), true, options.pixel_size);

    out.set_glyph_loader([&face](FontAtlas& atlas, char32_t codepoint, int pixel_size) {
        return face.add_glyph(atlas, codepoint, pixel_size);
    });

    const auto coverage = build_coverage(options);
    for (char32_t codepoint : coverage) {
        (void)face.add_glyph(out, codepoint);
    }

    if (!out.valid()) {
        if (error) *error = "font atlas is empty";
        return false;
    }
    return true;
}
} // namespace xel::graphics
