#pragma once

#include <string>
#include <string_view>

namespace code_editor
{
bool read_text_file(const std::string& path, std::string& out, std::string* error = nullptr);
bool write_text_file(const std::string& path, std::string_view text,
                     std::string* error = nullptr);

bool open_text_dialog(std::string& path);
bool save_text_dialog(std::string& path, const std::string& suggested_name);

bool clipboard_get_text(std::string& out);
bool clipboard_set_text(std::string_view text);
} // namespace code_editor
