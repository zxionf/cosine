#include "document/autosave.hpp"

#include "model/serialize.hpp"

#include <fstream>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace xel::editor
{
namespace
{
bool write_text_atomic(const std::filesystem::path& path, const std::string& text,
                       std::string* error)
{
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            if (error != nullptr) *error = "cannot create autosave directory: " + ec.message();
            return false;
        }
    }
    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error != nullptr) *error = "cannot write autosave metadata: " + path.string();
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            ec.clear();
            std::filesystem::remove(temp, ec);
            if (error != nullptr) *error = "autosave metadata write failed: " + path.string();
            return false;
        }
    }
#if defined(_WIN32)
    if (!MoveFileExA(temp.string().c_str(), path.string().c_str(), MOVEFILE_REPLACE_EXISTING)) {
        const DWORD code = GetLastError();
        std::error_code temp_ec;
        std::filesystem::remove(temp, temp_ec);
        if (error != nullptr) *error = "autosave metadata replace failed: error " +
                                       std::to_string(code);
        return false;
    }
#else
    ec.clear();
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::error_code temp_ec;
        std::filesystem::remove(temp, temp_ec);
        if (error != nullptr) *error = "autosave metadata replace failed: " + ec.message();
        return false;
    }
#endif
    return true;
}
} // namespace

AutosaveManager::AutosaveManager(std::filesystem::path recovery_path, float interval_seconds)
: recovery_path_(std::move(recovery_path)), interval_(interval_seconds)
{
    if (interval_ < 0.1f) interval_ = 0.1f;
}

void AutosaveManager::set_interval(float seconds)
{
    interval_ = seconds < 0.1f ? 0.1f : seconds;
    elapsed_ = 0.0f;
}

std::filesystem::path AutosaveManager::metadata_path() const
{
    return std::filesystem::path(recovery_path_.string() + ".meta");
}

bool AutosaveManager::has_recovery_file() const
{
    std::error_code ec;
    return std::filesystem::is_regular_file(recovery_path_, ec);
}

void AutosaveManager::tick(float dt, const Document& document)
{
    if (!(dt > 0.0f) || !document.dirty()) {
        elapsed_ = 0.0f;
        return;
    }
    elapsed_ += dt;
    if (elapsed_ < interval_) return;
    std::string error;
    if (!save(document, &error)) last_error_ = error;
    else last_error_.clear();
    elapsed_ = 0.0f;
}

bool AutosaveManager::save(const Document& document, std::string* error)
{
    std::string local_error;
    if (recovery_path_.empty()) {
        local_error = "autosave path is empty";
        if (error != nullptr) *error = local_error;
        return false;
    }
    model::Project copy = document.project();
    copy.selected_node = document.selected();
    // 原项目路径为空时保持资源原路径；否则资源相对路径以原项目目录为基准
    if (!model::save_project_file_for_base(recovery_path_.string(), copy,
                                           document.path(), &local_error)) {
        last_error_ = local_error;
        if (error != nullptr) *error = local_error;
        return false;
    }
    const std::string meta = "original_path=" + document.path() + "\n";
    if (!write_text_atomic(metadata_path(), meta, &local_error)) {
        std::error_code ec;
        std::filesystem::remove(recovery_path_, ec);
        last_error_ = local_error;
        if (error != nullptr) *error = local_error;
        return false;
    }
    last_error_.clear();
    if (error != nullptr) error->clear();
    return true;
}

bool AutosaveManager::read_info(RecoveryInfo& out, std::string* error) const
{
    out = RecoveryInfo{};
    std::error_code ec;
    if (!std::filesystem::is_regular_file(recovery_path_, ec)) {
        if (error != nullptr) *error = "no recovery file: " + recovery_path_.string();
        return false;
    }
    out.present = true;
    std::ifstream meta(metadata_path(), std::ios::binary);
    if (meta) {
        std::string line;
        while (std::getline(meta, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            constexpr const char* prefix = "original_path=";
            if (line.rfind(prefix, 0) == 0) {
                out.original_path = line.substr(std::char_traits<char>::length(prefix));
                break;
            }
        }
    }
    if (error != nullptr) error->clear();
    return true;
}

bool AutosaveManager::recover(Document& document, std::string* error)
{
    std::string local_error;
    if (!has_recovery_file()) {
        local_error = "no recovery file: " + recovery_path_.string();
        if (error != nullptr) *error = local_error;
        return false;
    }
    model::Project project;
    if (!model::load_project_file(recovery_path_.string(), project, &local_error)) {
        if (error != nullptr) *error = local_error;
        return false;
    }
    RecoveryInfo info;
    read_info(info, nullptr);
    document.adopt(std::move(project), info.original_path);
    // 恢复的是尚未保存的修改 保持 dirty 直到用户显式保存
    document.touch();
    if (error != nullptr) error->clear();
    return true;
}

bool AutosaveManager::clear(std::string* error)
{
    std::error_code ec;
    std::filesystem::remove(recovery_path_, ec);
    if (ec) {
        if (error != nullptr) *error = "cannot remove recovery file: " + ec.message();
        return false;
    }
    ec.clear();
    std::filesystem::remove(metadata_path(), ec);
    if (ec) {
        if (error != nullptr) *error = "cannot remove recovery metadata: " + ec.message();
        return false;
    }
    elapsed_ = 0.0f;
    last_error_.clear();
    if (error != nullptr) error->clear();
    return true;
}
} // namespace xel::editor
