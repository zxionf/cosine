#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace xel::backend
{
struct AssetLocation
{
    std::string relative;
    std::filesystem::path path;
    bool found = false;
    std::vector<std::filesystem::path> searched;
};

// 按 COSINE_ASSET_DIR、可执行文件旁 assets/、构建期注入目录的顺序查找
AssetLocation find_asset(const std::string& relative);

// 兼容旧调用：返回找到的路径；找不到时返回第一个候选路径
std::filesystem::path asset_path(const std::string& relative);

// 找不到时抛 runtime_error 包含搜索目录与修复提示
std::filesystem::path require_asset(const std::string& relative);

std::string format_asset_error(const AssetLocation& location);

// 资源字节读取：默认走上面的文件系统搜索路径
// 平台可以注入自己的实现（安卓用 AAssetManager 读 APK 里的 assets/）
// 注入后不再查文件系统 relative 形如 "shaders/ui.slang.spv" / "fonts/default8.png"
using AssetReader = std::function<bool(const std::string& relative, std::vector<char>& out)>;
void set_asset_reader(AssetReader reader);

// 读不到返回 false out 清空
bool read_asset(const std::string& relative, std::vector<char>& out);

// 读不到时抛 runtime_error
std::vector<char> require_asset_bytes(const std::string& relative);
} // namespace xel::backend
