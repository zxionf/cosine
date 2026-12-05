#include "settings_io.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace xel::editor
{
namespace
{
bool read_bool(const std::string& value) { return value == "1" || value == "true"; }

float read_float(const std::string& value) { return static_cast<float>(std::atof(value.c_str())); }

int read_int(const std::string& value) { return std::atoi(value.c_str()); }
} // namespace


std::filesystem::path settings_path()
{
    if (const char* dir = std::getenv("COSINE_CONFIG_DIR")) {
        return std::filesystem::path(dir) / "settings.txt";
    }
#ifdef _WIN32
    if (const char* appdata = std::getenv("APPDATA")) {
        return std::filesystem::path(appdata) / "cosine" / "settings.txt";
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        return std::filesystem::path(xdg) / "cosine" / "settings.txt";
    }
    if (const char* home = std::getenv("HOME")) {
        return std::filesystem::path(home) / ".config" / "cosine" / "settings.txt";
    }
#endif
    return std::filesystem::path("cosine-settings.txt");
}

bool load_settings(const std::filesystem::path& path, EditorSettings& settings)
{
    std::ifstream in(path);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line.front() == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);

        if (key == "rounded") settings.rounded_style = read_bool(value);
        else if (key == "light") settings.light_theme = read_bool(value);
        else if (key == "text_size") settings.ui_text_size = read_float(value);
        else if (key == "focus_policy") settings.focus_policy = read_int(value);
        else if (key == "density") settings.density = read_int(value);
        else if (key == "transition") settings.transition = read_int(value);
        else if (key == "transition_ms") settings.transition_custom_ms = read_float(value);
        else if (key == "scroll_mode") settings.scroll_mode = read_int(value);
        else if (key == "pixel_snap") settings.pixel_snap = read_bool(value);
        else if (key == "show_ruler") settings.show_ruler = read_bool(value);
        else if (key == "export_directory") settings.export_directory = value;
        else if (key == "recent") {
            if (settings.recent_files.size() < 8) settings.recent_files.push_back(value);
        }
        else if (key == "tree_width") settings.tree_width = read_float(value);
        else if (key == "property_width") settings.property_width = read_float(value);
        else if (key == "timeline_ratio") settings.timeline_ratio = read_float(value);
    }
    return true;
}

bool save_settings(const std::filesystem::path& path, const EditorSettings& settings)
{
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;

    out << "# cosine editor settings\n";
    out << "rounded=" << (settings.rounded_style ? 1 : 0) << '\n';
    out << "light=" << (settings.light_theme ? 1 : 0) << '\n';
    out << "text_size=" << settings.ui_text_size << '\n';
    out << "focus_policy=" << settings.focus_policy << '\n';
    out << "density=" << settings.density << '\n';
    out << "transition=" << settings.transition << '\n';
    out << "transition_ms=" << settings.transition_custom_ms << '\n';
    out << "scroll_mode=" << settings.scroll_mode << '\n';
    out << "pixel_snap=" << (settings.pixel_snap ? 1 : 0) << '\n';
    out << "show_ruler=" << (settings.show_ruler ? 1 : 0) << '\n';
    out << "export_directory=" << settings.export_directory << '\n';
    for (const std::string& recent : settings.recent_files) {
        out << "recent=" << recent << '\n';
    }
    out << "tree_width=" << settings.tree_width << '\n';
    out << "property_width=" << settings.property_width << '\n';
    out << "timeline_ratio=" << settings.timeline_ratio << '\n';
    return static_cast<bool>(out);
}
} // namespace xel::editor
