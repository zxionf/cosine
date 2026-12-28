#pragma once

#include "document/document.hpp"

#include <filesystem>
#include <string>

namespace xel::editor
{
struct RecoveryInfo
{
    bool present = false;
    std::string original_path;
};

// 自动保存与崩溃恢复：恢复文件是有效 .cosine + 原始路径 sidecar
class AutosaveManager
{
public:
    explicit AutosaveManager(std::filesystem::path recovery_path,
                             float interval_seconds = 30.0f);

    void set_interval(float seconds);
    float interval() const { return interval_; }
    const std::filesystem::path& recovery_path() const { return recovery_path_; }
    std::filesystem::path metadata_path() const;
    bool has_recovery_file() const;
    float elapsed() const { return elapsed_; }
    const std::string& last_error() const { return last_error_; }

    // 脏文档按间隔自动写恢复文件 不修改 Document 的 dirty 状态
    void tick(float dt, const Document& document);
    bool save(const Document& document, std::string* error = nullptr);
    bool read_info(RecoveryInfo& out, std::string* error = nullptr) const;
    // 成功时 adopt 到 Document 并标记 dirty 失败不改动 Document
    bool recover(Document& document, std::string* error = nullptr);
    bool clear(std::string* error = nullptr);

private:
    std::filesystem::path recovery_path_;
    float interval_ = 30.0f;
    float elapsed_ = 0.0f;
    std::string last_error_;
};
} // namespace xel::editor
