#include "resources.hpp"

#include <algorithm>
#include <system_error>

namespace xel::model
{
std::uint32_t ensure_resource(Project& project, ResourceType type, const std::string& path)
{
    if (path.empty()) return 0;
    for (const ResourceRef& ref : project.resources) {
        if (ref.type == type && ref.path == path && ref.id != 0) return ref.id;
    }
    std::uint32_t next_id = 1;
    for (const ResourceRef& ref : project.resources) {
        next_id = std::max(next_id, ref.id + 1);
    }
    ResourceRef ref;
    ref.id = next_id;
    ref.type = type;
    ref.path = path;
    project.resources.push_back(ref);
    return ref.id;
}

ResourceRef* find_resource(Project& project, std::uint32_t id)
{
    if (id == 0) return nullptr;
    for (ResourceRef& ref : project.resources) {
        if (ref.id == id) return &ref;
    }
    return nullptr;
}

const ResourceRef* find_resource(const Project& project, std::uint32_t id)
{
    if (id == 0) return nullptr;
    for (const ResourceRef& ref : project.resources) {
        if (ref.id == id) return &ref;
    }
    return nullptr;
}

std::string normalize_resource_path(const std::string& project_path, const std::string& path)
{
    if (path.empty() || project_path.empty()) return path;
    const std::filesystem::path stored(path);
    if (!stored.is_absolute()) return stored.lexically_normal().generic_string();
    const std::filesystem::path project_file = std::filesystem::absolute(project_path);
    const std::filesystem::path base = project_file.parent_path();
    std::error_code ec;
    const std::filesystem::path relative = std::filesystem::relative(stored, base, ec);
    if (ec || relative.empty()) return path;
    const std::string relative_text = relative.lexically_normal().generic_string();
    if (relative_text == ".." || relative_text.rfind("../", 0) == 0) return path;
    return relative_text;
}

std::string resolve_resource_path(const std::string& project_path, const std::string& stored_path)
{
    if (stored_path.empty() || project_path.empty()) return stored_path;
    const std::filesystem::path stored(stored_path);
    if (stored.is_absolute()) return stored.lexically_normal().string();
    const std::filesystem::path base = std::filesystem::absolute(project_path).parent_path();
    return (base / stored).lexically_normal().string();
}
} // namespace xel::model
