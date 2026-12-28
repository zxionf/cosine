#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace xel::platform
{
struct Extent
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

enum class Cursor
{
    Arrow,
    ResizeEW,
    ResizeNS,
    ResizeNWSE,
    ResizeNESW,
};

enum class SystemTheme
{
    Unknown,
    Light,
    Dark,
};

struct FileFilter
{
    std::string label;
    // Win32 风格通配符串 例如 "*.cos;*.txt"
    std::string patterns;
};

struct FileDialogOptions
{
    std::string title;
    std::string initial_directory;
    std::string default_name;
    std::string default_extension;
    std::vector<FileFilter> filters;
};

struct FileDialogResult
{
    bool supported = false;
    bool accepted = false;
    std::string path;
};

enum class WindowBackendPreference
{
    Auto,
    Glfw,
    Win32,
};

const char* window_backend_name(WindowBackendPreference preference);
} // namespace xel::platform
