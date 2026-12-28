#pragma once

#include "project.hpp"

#include <cstdint>
#include <filesystem>
#include <string>

namespace xel::model
{
// 资源表操作：id 自增且不复用
std::uint32_t ensure_resource(Project& project, ResourceType type, const std::string& path);
ResourceRef* find_resource(Project& project, std::uint32_t id);
const ResourceRef* find_resource(const Project& project, std::uint32_t id);

// 项目文件写入时把项目目录内绝对路径规范成相对路径
std::string normalize_resource_path(const std::string& project_path, const std::string& path);
// 读取/运行时按项目所在目录把相对引用解析成可用路径
std::string resolve_resource_path(const std::string& project_path, const std::string& stored_path);
} // namespace xel::model
