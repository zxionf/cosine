#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace dep_graph
{
enum class NodeKind
{
    Source,
    Header,
};

enum class EdgeStatus
{
    Project,
    External,
    Unresolved,
};

struct IncludeEdge
{
    int from = -1;
    int to = -1;
    std::string raw;
    int line = 0;
    bool quoted = true;
    bool conditional = false;
    bool semantic_unused = false;
    bool structural_candidate = false;
    EdgeStatus status = EdgeStatus::Project;
};

struct FileNode
{
    int id = -1;
    std::string rel_path;
    std::string abs_path;
    std::string directory;
    NodeKind kind = NodeKind::Source;
    int scc = -1;
    bool in_cycle = false;
    int outgoing = 0;
    int incoming = 0;
    int semantic_unused = 0;
};

struct SemanticUnusedHit
{
    std::string rel_path;
    int line = 0;
    std::string raw;
    std::string backend;
};

struct AnalysisOptions
{
    std::filesystem::path root = ".";
    std::filesystem::path build_dir = "build";
    std::vector<std::string> excludes;
};

struct AnalysisStats
{
    int files = 0;
    int headers = 0;
    int sources = 0;
    int project_edges = 0;
    int external_edges = 0;
    int unresolved = 0;
    int conditional = 0;
    int structural_candidates = 0;
    int cycles = 0;
    int unused_hits = 0;
    int orphan_headers = 0;
};

struct AnalysisResult
{
    std::vector<FileNode> nodes;
    std::vector<IncludeEdge> edges;
    std::vector<std::vector<int>> cycles;
    std::vector<SemanticUnusedHit> unused_hits;
    AnalysisStats stats;
    std::vector<std::string> notes;
    bool ok = true;
};

std::vector<std::string> default_excludes();
std::filesystem::path default_project_root();
bool glob_match(std::string_view pattern, std::string_view text);
bool matches_exclude(const std::string& rel_path, const std::vector<std::string>& patterns);

AnalysisResult analyze(
    const AnalysisOptions& options,
    const std::function<void(const std::string&)>& progress = {});

void apply_semantic_hits(AnalysisResult& result, const std::vector<SemanticUnusedHit>& hits);

// 图查询辅助：只包含项目内边
std::vector<std::vector<int>> build_adjacency(const AnalysisResult& result);
std::vector<int> transitive_impact(const AnalysisResult& result, int start);
} // namespace dep_graph
