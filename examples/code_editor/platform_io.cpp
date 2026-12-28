#include "platform_io.hpp"

#include "platform/platform.hpp"

#include <fstream>
#include <sstream>

namespace code_editor
{
bool read_text_file(const std::string& path, std::string& out, std::string* error)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error) *error = "Cannot open file: " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad()) {
        if (error) *error = "Failed to read file: " + path;
        return false;
    }
    out = buffer.str();
    return true;
}

bool write_text_file(const std::string& path, std::string_view text, std::string* error)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error) *error = "Cannot write file: " + path;
        return false;
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file.good()) {
        if (error) *error = "Failed to write file: " + path;
        return false;
    }
    return true;
}

bool open_text_dialog(std::string& path)
{
    xel::platform::FileDialogOptions options;
    options.title = "Open XEL script";
    options.filters = {{"XEL Scripts (*.xel)", "*.xel"}, {"All Files (*.*)", "*.*"}};
    const auto result = xel::platform::open_file_dialog(options);
    if (!result.accepted || result.path.empty()) return false;
    path = result.path;
    return true;
}

bool save_text_dialog(std::string& path, const std::string& suggested_name)
{
    xel::platform::FileDialogOptions options;
    options.title = "Save XEL script";
    options.default_name = suggested_name;
    options.default_extension = "xel";
    options.filters = {{"XEL Scripts (*.xel)", "*.xel"}, {"All Files (*.*)", "*.*"}};
    const auto result = xel::platform::save_file_dialog(options);
    if (!result.accepted || result.path.empty()) return false;
    path = result.path;
    return true;
}

bool clipboard_get_text(std::string& out)
{
    return xel::platform::clipboard_get_text(out);
}

bool clipboard_set_text(std::string_view text)
{
    return xel::platform::clipboard_set_text(text);
}
} // namespace code_editor
