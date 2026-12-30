#pragma once

#include "analysis.hpp"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dep_graph
{
struct ClangOptions
{
    std::filesystem::path root = ".";
    std::filesystem::path build_dir = "build";
    std::string clang_tidy_path;
    // 需要分析的翻译单元（相对或绝对路径）
    std::vector<std::string> source_files;
    std::shared_ptr<std::atomic_bool> cancel;
    std::function<void(int, int, const std::string&)> progress;
    int jobs = 2;
};

struct ClangSourceResult
{
    std::string source_rel;
    std::vector<SemanticUnusedHit> hits;
    bool cacheable = true;
};

struct ClangResult
{
    bool attempted = false;
    bool ok = false;
    std::string tool_path;
    std::string error;
    std::vector<SemanticUnusedHit> hits;
    std::vector<ClangSourceResult> source_results;
    std::vector<std::string> warnings;
    int processed = 0;
    int skipped = 0;
    bool cancelled = false;
};

// 在 PATH / 环境变量 / Zed / LLVM 常见位置查找 clang-tidy
std::string detect_clang_tidy();

// 解析 clang-tidy 文本输出里的 misc-include-cleaner unused include 诊断
void parse_clang_tidy_output(const std::string& output,
                             const std::filesystem::path& root,
                             std::vector<SemanticUnusedHit>& hits,
                             std::vector<std::string>& warnings);

ClangResult run_clang_tidy(const ClangOptions& options);
} // namespace dep_graph
