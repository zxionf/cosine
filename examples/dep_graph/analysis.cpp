#include "analysis.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <queue>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace dep_graph
{
namespace fs = std::filesystem;

namespace
{
std::string trim_copy(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(begin, end - begin));
}

std::string lower_copy(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string slash_copy(std::string text)
{
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

bool wildcard_segment(std::string_view pattern, std::string_view text)
{
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::string_view::npos;
    std::size_t mark = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::vector<std::string> split_slash(const std::string& text)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t pos = text.find('/', start);
        const std::size_t end = pos == std::string::npos ? text.size() : pos;
        if (end > start) out.push_back(text.substr(start, end - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

bool path_pattern_match(const std::vector<std::string>& pattern,
                        const std::vector<std::string>& path,
                        std::size_t pi,
                        std::size_t ti)
{
    if (pi == pattern.size()) return ti == path.size();
    if (pattern[pi] == "**") {
        if (path_pattern_match(pattern, path, pi + 1, ti)) return true;
        return ti < path.size() && path_pattern_match(pattern, path, pi, ti + 1);
    }
    if (ti == path.size()) return false;
    return wildcard_segment(pattern[pi], path[ti])
        && path_pattern_match(pattern, path, pi + 1, ti + 1);
}

std::string normalize_pattern(const fs::path& root, std::string raw)
{
    raw = trim_copy(raw);
    if (raw.empty() || raw[0] == '#') return {};
    bool negated = false;
    if (raw[0] == '!') {
        negated = true;
        raw = trim_copy(raw.substr(1));
        if (raw.empty()) return {};
    }
    std::replace(raw.begin(), raw.end(), '\\', '/');
    while (raw.size() > 2 && raw[0] == '.' && raw[1] == '/') raw.erase(0, 2);
    while (!raw.empty() && raw.back() == '/') raw.pop_back();
    // 绝对路径落在仓库内时转成相对路径规则 便于 UI 与测试复用
    if (!raw.empty() && (raw[0] == '/' || (raw.size() > 1 && raw[1] == ':'))) {
        std::error_code ec;
        fs::path p = fs::weakly_canonical(fs::path(raw), ec);
        if (!ec) {
            const fs::path rel = fs::relative(p, root, ec);
            if (!ec) {
                const std::string rel_s = slash_copy(rel.generic_string());
                if (!rel_s.empty() && rel_s.rfind("..", 0) != 0) raw = rel_s;
            }
        }
    }
    return negated ? "!" + raw : raw;
}

std::string normalize_line_comment_safe(const std::string& line, bool& block_comment)
{
    std::string out;
    out.reserve(line.size());
    std::size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        const char n = i + 1 < line.size() ? line[i + 1] : '\0';
        if (block_comment) {
            if (c == '*' && n == '/') {
                block_comment = false;
                i += 2;
            } else {
                ++i;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            out.push_back(c);
            ++i;
            while (i < line.size()) {
                const char q = line[i];
                out.push_back(q);
                if (q == '\\' && i + 1 < line.size()) {
                    out.push_back(line[i + 1]);
                    i += 2;
                    continue;
                }
                ++i;
                if (q == quote) break;
            }
            continue;
        }
        if (c == '/' && n == '/') break;
        if (c == '/' && n == '*') {
            block_comment = true;
            i += 2;
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

struct ParsedInclude
{
    int line = 0;
    bool quoted = true;
    bool conditional = false;
    std::string path;
};

std::vector<ParsedInclude> parse_includes(const std::string& text)
{
    std::vector<std::string> raw_lines;
    {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            raw_lines.push_back(line);
        }
    }

    std::vector<std::string> cleaned;
    cleaned.reserve(raw_lines.size());
    bool block = false;
    for (const std::string& line : raw_lines) cleaned.push_back(normalize_line_comment_safe(line, block));

    // 识别头部 include guard：第一个指令是 #ifndef NAME，下一非空指令是 #define NAME
    int guard_line = -1;
    {
        std::size_t idx = 0;
        while (idx < cleaned.size() && trim_copy(cleaned[idx]).empty()) ++idx;
        if (idx < cleaned.size()) {
            const std::string first = trim_copy(cleaned[idx]);
            if (first.rfind("#", 0) == 0) {
                std::string rest = trim_copy(first.substr(1));
                if (rest.rfind("ifndef", 0) == 0) {
                    const std::string guard_name = trim_copy(rest.substr(6));
                    std::size_t next = idx + 1;
                    while (next < cleaned.size() && trim_copy(cleaned[next]).empty()) ++next;
                    if (next < cleaned.size()) {
                        const std::string second = trim_copy(cleaned[next]);
                        if (second.rfind("#", 0) == 0) {
                            std::string def = trim_copy(second.substr(1));
                            if (def.rfind("define", 0) == 0
                                && trim_copy(def.substr(6)) == guard_name) {
                                guard_line = static_cast<int>(idx) + 1;
                            }
                        }
                    }
                }
            }
        }
    }

    std::vector<ParsedInclude> result;
    struct Cond
    {
        bool guard = false;
    };
    std::vector<Cond> conds;

    for (std::size_t i = 0; i < cleaned.size(); ++i) {
        const int line_no = static_cast<int>(i) + 1;
        const std::string line = trim_copy(cleaned[i]);
        if (line.empty() || line[0] != '#') continue;
        std::string rest = trim_copy(line.substr(1));
        std::size_t keyword_end = 0;
        while (keyword_end < rest.size()
               && (std::isalpha(static_cast<unsigned char>(rest[keyword_end]))
                   || rest[keyword_end] == '_')) {
            ++keyword_end;
        }
        const std::string keyword = rest.substr(0, keyword_end);
        rest = trim_copy(rest.substr(keyword_end));

        if (keyword == "if" || keyword == "ifdef" || keyword == "ifndef") {
            conds.push_back(Cond{line_no == guard_line});
        } else if (keyword == "endif") {
            if (!conds.empty()) conds.pop_back();
        } else if (keyword == "include") {
            if (rest.empty()) continue;
            const char open = rest[0];
            if (open != '"' && open != '<') continue;
            const char close = open == '"' ? '"' : '>';
            const std::size_t end = rest.find(close, 1);
            if (end == std::string::npos) continue;
            bool conditional = false;
            for (const Cond& c : conds) {
                if (!c.guard) conditional = true;
            }
            ParsedInclude inc;
            inc.line = line_no;
            inc.quoted = open == '"';
            inc.conditional = conditional;
            inc.path = slash_copy(rest.substr(1, end - 1));
            if (!inc.path.empty()) result.push_back(std::move(inc));
        }
    }
    return result;
}

bool is_header_ext(const std::string& ext)
{
    return ext == ".hpp" || ext == ".h" || ext == ".hh" || ext == ".hxx"
        || ext == ".ipp" || ext == ".inl" || ext == ".tpp";
}

bool is_source_ext(const std::string& ext)
{
    return ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".c"
        || ext == ".m" || ext == ".mm" || ext == ".cppm";
}

std::string read_text_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

namespace
{
struct IncludeRequest
{
    bool quoted = true;
    std::string path;
};

std::optional<fs::path> resolve_include_file(const fs::path& current,
                                             const IncludeRequest& inc,
                                             const std::vector<fs::path>& include_dirs,
                                             const fs::path& root)
{
    std::error_code ec;
    std::vector<fs::path> candidates;
    if (inc.quoted) {
        candidates.push_back(current.parent_path() / inc.path);
        fs::path ancestor = current.parent_path();
        while (ancestor != root && ancestor.has_parent_path()
               && ancestor.parent_path() != ancestor) {
            ancestor = ancestor.parent_path();
            if (ancestor != root) candidates.push_back(ancestor / inc.path);
        }
    }
    for (const fs::path& dir : include_dirs) candidates.push_back(dir / inc.path);
    for (const fs::path& candidate : candidates) {
        if (candidate.empty()) continue;
        if (!fs::exists(candidate, ec) || ec) {
            ec.clear();
            continue;
        }
        const fs::path canon = fs::weakly_canonical(candidate, ec);
        if (ec) {
            ec.clear();
            continue;
        }
        if (fs::is_regular_file(canon, ec) && !ec) return canon;
        ec.clear();
    }
    return std::nullopt;
}
} // namespace

std::filesystem::path default_project_root()
{
    if (const char* env = std::getenv("COSINE_DEP_GRAPH_ROOT")) {
        if (env[0] != '\0') return std::filesystem::path(env);
    }
    std::error_code ec;
    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    if (!ec && std::filesystem::exists(cwd / "src", ec) && !ec
        && std::filesystem::exists(cwd / "examples", ec) && !ec) {
        return cwd;
    }
#if defined(COSINE_SOURCE_DIR)
    const std::filesystem::path source = std::filesystem::path(COSINE_SOURCE_DIR);
    if (std::filesystem::exists(source / "src", ec) && !ec) return source;
#endif
    return ec ? std::filesystem::path(".") : cwd;
}

std::vector<std::string> default_excludes()
{
    return {
        "build*", "cmake-build-*", "out", "dist",
        "_deps", "third_party", "third-party", "external", "vendor", "subprojects",
        ".git", ".zed", ".cache", ".vs", "node_modules",
        "assets", "docs", "scripts", "interpreter", "tools", "examples",
    };
}

bool glob_match(std::string_view pattern, std::string_view text)
{
    return wildcard_segment(pattern, text);
}

bool matches_exclude(const std::string& rel_path, const std::vector<std::string>& patterns)
{
    std::string rel = slash_copy(trim_copy(rel_path));
    while (rel.size() > 2 && rel[0] == '.' && rel[1] == '/') rel.erase(0, 2);
    while (!rel.empty() && rel.back() == '/') rel.pop_back();
    if (rel.empty()) return false;
#if defined(_WIN32)
    rel = lower_copy(rel);
#endif
    const std::vector<std::string> path_segments = split_slash(rel);
    auto matches_one = [&](const std::string& pattern) -> bool {
        const std::string& p = pattern;
        if (p.find('/') != std::string::npos) {
            const auto pat_segments = split_slash(p);
            bool has_wild = false;
            for (const std::string& seg : pat_segments) {
                if (seg.find_first_of("*?") != std::string::npos) has_wild = true;
            }
            if (has_wild) return path_pattern_match(pat_segments, path_segments, 0, 0);
            return rel == p || rel.rfind(p + "/", 0) == 0;
        }
        if (p.find_first_of("*?") != std::string::npos) {
            for (const std::string& seg : path_segments) {
                if (wildcard_segment(p, seg)) return true;
            }
            return false;
        }
        for (const std::string& seg : path_segments) {
            if (seg == p) return true;
        }
        return false;
    };
    // 按顺序求值 最后命中的规则生效；!pattern 表示添加/反排除
    bool excluded = false;
    for (const std::string& raw : patterns) {
        std::string p = slash_copy(trim_copy(raw));
        if (p.empty() || p[0] == '#') continue;
        bool negated = false;
        if (p[0] == '!') {
            negated = true;
            p = trim_copy(p.substr(1));
            if (p.empty()) continue;
        }
        while (p.size() > 2 && p[0] == '.' && p[1] == '/') p.erase(0, 2);
        while (!p.empty() && p.back() == '/') p.pop_back();
        if (p.empty()) continue;
#if defined(_WIN32)
        p = lower_copy(p);
#endif
        if (matches_one(p)) excluded = !negated;
    }
    return excluded;
}

namespace
{
bool may_contain_negated_descendant(const std::string& rel_dir,
                                    const std::vector<std::string>& patterns)
{
    std::string dir = slash_copy(trim_copy(rel_dir));
    while (dir.size() > 2 && dir[0] == '.' && dir[1] == '/') dir.erase(0, 2);
    while (!dir.empty() && dir.back() == '/') dir.pop_back();
    if (dir.empty()) return false;
#if defined(_WIN32)
    dir = lower_copy(dir);
#endif
    for (const std::string& raw : patterns) {
        std::string p = slash_copy(trim_copy(raw));
        if (p.size() < 2 || p[0] != '!') continue;
        p = trim_copy(p.substr(1));
        while (p.size() > 2 && p[0] == '.' && p[1] == '/') p.erase(0, 2);
        while (!p.empty() && p.back() == '/') p.pop_back();
        if (p.empty()) continue;
#if defined(_WIN32)
        p = lower_copy(p);
#endif
        if (p == dir || p.rfind(dir + "/", 0) == 0) return true;
        const std::size_t wild = p.find_first_of("*?");
        if (wild != std::string::npos) {
            const std::size_t slash = p.find('/');
            if (slash == std::string::npos || wild < slash) return true;
            const std::string prefix = p.substr(0, wild);
            if (dir.rfind(prefix, 0) == 0 || prefix.rfind(dir + "/", 0) == 0) return true;
        }
    }
    return false;
}
} // namespace

namespace
{
std::vector<fs::path> collect_include_dirs(const fs::path& root, const fs::path& build_dir)
{
    std::vector<fs::path> dirs;
    auto add = [&](fs::path p) {
        std::error_code ec;
        p = fs::weakly_canonical(p, ec);
        if (ec || !fs::is_directory(p, ec) || ec) return;
        const std::string s = slash_copy(p.generic_string());
        for (const fs::path& existing : dirs) {
            if (slash_copy(existing.generic_string()) == s) return;
        }
        dirs.push_back(p);
    };
    add(root);
    add(root / "src");
    add(root / "src" / "cosine");
    add(root / "interpreter");
    add(root / "test");
    add(build_dir / "generated");
    add(build_dir / "_deps" / "glm-src");
    add(build_dir / "_deps" / "freetype-build" / "include");
    add(build_dir / "_deps" / "freetype-src" / "include");
    add(build_dir / "_deps" / "stb-src");
    // 示例目录很多是单目录 include（如 "scene.hpp"），收集 examples 下全部目录
    std::error_code ec;
    const fs::path examples = root / "examples";
    if (fs::is_directory(examples, ec) && !ec) {
        for (fs::recursive_directory_iterator it(examples, fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec)) {
            if (ec) break;
            if (it->is_directory(ec) && !ec) add(it->path());
        }
    }
    const fs::path interp = root / "interpreter";
    if (fs::is_directory(interp, ec) && !ec) {
        for (fs::recursive_directory_iterator it(interp, fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec)) {
            if (ec) break;
            if (it->is_directory(ec) && !ec) add(it->path());
        }
    }
    return dirs;
}

bool is_project_like_angle(const std::string& path)
{
    static const char* prefixes[] = {
        "ui/", "graphics/", "model/", "platform/", "backend/", "events/",
        "export/", "cosine/", "core/", "xel/",
    };
    for (const char* prefix : prefixes) {
        if (path.rfind(prefix, 0) == 0) return true;
    }
    return path == "xel_application.hpp";
}

std::vector<std::vector<int>> compute_cycles(const std::vector<FileNode>& nodes,
                                             const std::vector<IncludeEdge>& edges,
                                             std::vector<std::vector<int>>& cycles_out)
{
    const int n = static_cast<int>(nodes.size());
    std::vector<std::vector<int>> adj(n);
    std::vector<char> self_loop(static_cast<std::size_t>(n), 0);
    for (const IncludeEdge& e : edges) {
        if (e.status != EdgeStatus::Project || e.from < 0 || e.to < 0) continue;
        adj[static_cast<std::size_t>(e.from)].push_back(e.to);
        if (e.from == e.to) self_loop[static_cast<std::size_t>(e.from)] = 1;
    }
    for (auto& list : adj) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }

    std::vector<int> index(n, -1);
    std::vector<int> low(n, 0);
    std::vector<int> scc_id(n, -1);
    std::vector<char> on_stack(n, 0);
    std::vector<int> stack;
    int next_index = 0;
    int next_scc = 0;
    cycles_out.clear();

    std::function<void(int)> visit = [&](int v) {
        index[static_cast<std::size_t>(v)] = next_index;
        low[static_cast<std::size_t>(v)] = next_index;
        ++next_index;
        stack.push_back(v);
        on_stack[static_cast<std::size_t>(v)] = 1;
        for (const int w : adj[static_cast<std::size_t>(v)]) {
            if (index[static_cast<std::size_t>(w)] == -1) {
                visit(w);
                low[static_cast<std::size_t>(v)] =
                    std::min(low[static_cast<std::size_t>(v)], low[static_cast<std::size_t>(w)]);
            } else if (on_stack[static_cast<std::size_t>(w)]) {
                low[static_cast<std::size_t>(v)] =
                    std::min(low[static_cast<std::size_t>(v)], index[static_cast<std::size_t>(w)]);
            }
        }
        if (low[static_cast<std::size_t>(v)] == index[static_cast<std::size_t>(v)]) {
            std::vector<int> comp;
            while (!stack.empty()) {
                const int w = stack.back();
                stack.pop_back();
                on_stack[static_cast<std::size_t>(w)] = 0;
                scc_id[static_cast<std::size_t>(w)] = next_scc;
                comp.push_back(w);
                if (w == v) break;
            }
            bool cyclic = comp.size() > 1;
            if (!cyclic && comp.size() == 1 && self_loop[static_cast<std::size_t>(comp[0])]) {
                cyclic = true;
            }
            if (cyclic) {
                std::sort(comp.begin(), comp.end());
                cycles_out.push_back(std::move(comp));
            }
            ++next_scc;
        }
    };
    for (int i = 0; i < n; ++i) {
        if (index[static_cast<std::size_t>(i)] == -1) visit(i);
    }
    std::sort(cycles_out.begin(), cycles_out.end());
    return adj;
}

void mark_cycles(std::vector<FileNode>& nodes,
                 const std::vector<std::vector<int>>& cycles)
{
    for (std::size_t i = 0; i < cycles.size(); ++i) {
        for (const int id : cycles[i]) {
            if (id < 0 || id >= static_cast<int>(nodes.size())) continue;
            nodes[static_cast<std::size_t>(id)].in_cycle = true;
            nodes[static_cast<std::size_t>(id)].scc = static_cast<int>(i);
        }
    }
}
} // namespace

AnalysisResult analyze(const AnalysisOptions& options,
                       const std::function<void(const std::string&)>& progress)
{
    AnalysisResult result;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(options.root, ec);
    if (ec || !fs::exists(root)) {
        result.ok = false;
        result.notes.push_back("仓库根目录不存在: " + options.root.generic_string());
        return result;
    }
    const fs::path raw_build = options.build_dir.is_absolute() ? options.build_dir
                                                               : root / options.build_dir;
    const fs::path build_dir = fs::weakly_canonical(raw_build, ec);
    if (ec) {
        ec.clear();
    }

    std::vector<std::string> excludes;
    excludes.reserve(options.excludes.size());
    for (const std::string& pattern : options.excludes) {
        const std::string n = normalize_pattern(root, pattern);
        if (!n.empty()) excludes.push_back(n);
    }

    if (progress) progress("收集源文件...");

    std::vector<std::pair<std::string, fs::path>> files;
    auto collect = [&](const fs::path& dir) {
        std::error_code iter_ec;
        std::vector<fs::path> pending{dir};
        while (!pending.empty()) {
            const fs::path current = pending.back();
            pending.pop_back();
            std::error_code dir_ec;
            fs::directory_iterator it(current, fs::directory_options::skip_permission_denied, dir_ec);
            if (dir_ec) continue;
            for (const fs::directory_entry& entry : it) {
                std::error_code entry_ec;
                const bool is_file = entry.is_regular_file(entry_ec);
                if (entry_ec) {
                    entry_ec.clear();
                    continue;
                }
                const bool is_dir = !is_file && entry.is_directory(entry_ec);
                if (entry_ec || (!is_file && !is_dir)) {
                    entry_ec.clear();
                    continue;
                }
                const fs::path abs = entry.path();
                const fs::path rel_path = abs.lexically_relative(root);
                const std::string rel = slash_copy(rel_path.generic_string());
                if (rel.empty() || rel.rfind("..", 0) == 0) continue;
                if (matches_exclude(rel, excludes)) {
                    if (!is_dir || !may_contain_negated_descendant(rel, excludes)) continue;
                }
                if (is_dir) {
                    pending.push_back(abs);
                    continue;
                }
                const std::string ext = lower_copy(entry.path().extension().string());
                if (!is_header_ext(ext) && !is_source_ext(ext)) continue;
                files.emplace_back(rel, abs);
            }
        }
    };
    collect(root);
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });

    std::unordered_map<std::string, int> id_by_rel;
    result.nodes.reserve(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::string& rel = files[i].first;
        const fs::path& abs = files[i].second;
        FileNode node;
        node.id = static_cast<int>(i);
        node.rel_path = rel;
        node.abs_path = slash_copy(abs.generic_string());
        node.directory = slash_copy(fs::relative(abs.parent_path(), root, ec).generic_string());
        const std::string ext = lower_copy(abs.extension().string());
        node.kind = is_header_ext(ext) ? NodeKind::Header : NodeKind::Source;
        result.nodes.push_back(node);
        id_by_rel[rel] = node.id;
    }

    const auto include_dirs = collect_include_dirs(root, build_dir);
    std::unordered_map<std::string, std::optional<fs::path>> include_cache;

    for (const FileNode& node : result.nodes) {
        if (progress) progress("解析 " + node.rel_path);
        const std::string text = read_text_file(fs::path(node.abs_path));
        const std::vector<ParsedInclude> includes = parse_includes(text);
        for (const ParsedInclude& inc : includes) {
            IncludeEdge edge;
            edge.from = node.id;
            edge.raw = inc.path;
            edge.line = inc.line;
            edge.quoted = inc.quoted;
            edge.conditional = inc.conditional;
            IncludeRequest req{inc.quoted, inc.path};
            const bool project_angle = !inc.quoted && is_project_like_angle(inc.path);
            std::optional<fs::path> found;
            if (inc.quoted || project_angle) {
                const std::string cache_key = node.directory + "|" + (inc.quoted ? "q|" : "a|")
                    + inc.path;
                const auto cached = include_cache.find(cache_key);
                if (cached != include_cache.end()) {
                    found = cached->second;
                } else {
                    found = resolve_include_file(fs::path(node.abs_path), req, include_dirs, root);
                    include_cache.emplace(cache_key, found);
                }
            }
            if (found.has_value()) {
                const std::string abs_s = slash_copy(found->generic_string());
                std::error_code rel_ec;
                const fs::path rel_path = fs::relative(*found, root, rel_ec);
                const std::string rel = rel_ec ? std::string{} : slash_copy(rel_path.generic_string());
                const bool inside = !rel_ec && !rel.empty() && rel.rfind("..", 0) != 0;
                if (inside && !matches_exclude(rel, excludes)) {
                    const auto it = id_by_rel.find(rel);
                    if (it != id_by_rel.end()) {
                        edge.status = EdgeStatus::Project;
                        edge.to = it->second;
                    } else {
                        edge.status = EdgeStatus::External;
                    }
                } else {
                    edge.status = EdgeStatus::External;
                }
            } else if (!inc.quoted && !is_project_like_angle(inc.path)) {
                edge.status = EdgeStatus::External;
            } else {
                edge.status = EdgeStatus::Unresolved;
            }
            result.edges.push_back(std::move(edge));
        }
    }

    // 统计 + 结构分析
    AnalysisStats& stats = result.stats;
    stats.files = static_cast<int>(result.nodes.size());
    for (FileNode& node : result.nodes) {
        if (node.kind == NodeKind::Header) ++stats.headers;
        else ++stats.sources;
    }
    for (IncludeEdge& edge : result.edges) {
        if (edge.status == EdgeStatus::Project && edge.to >= 0) {
            ++stats.project_edges;
            ++result.nodes[static_cast<std::size_t>(edge.from)].outgoing;
            ++result.nodes[static_cast<std::size_t>(edge.to)].incoming;
        } else if (edge.status == EdgeStatus::External) {
            ++stats.external_edges;
        } else {
            ++stats.unresolved;
        }
        if (edge.conditional) ++stats.conditional;
    }

    std::vector<std::vector<int>> cycles;
    const std::vector<std::vector<int>> adj =
        compute_cycles(result.nodes, result.edges, cycles);
    result.cycles = cycles;
    mark_cycles(result.nodes, cycles);
    stats.cycles = static_cast<int>(cycles.size());

    for (const FileNode& node : result.nodes) {
        if (node.kind == NodeKind::Header && node.incoming == 0) ++stats.orphan_headers;
    }

    // 结构候选：A 同时直接 include C，且另一个直接 include B 已经传递包含 C
    if (!result.edges.empty()) {
        const int n = static_cast<int>(result.nodes.size());
        std::vector<std::vector<unsigned char>> reach(
            static_cast<std::size_t>(n), std::vector<unsigned char>(static_cast<std::size_t>(n), 0));
        for (int i = 0; i < n; ++i) {
            std::queue<int> q;
            reach[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = 1;
            q.push(i);
            while (!q.empty()) {
                const int v = q.front();
                q.pop();
                for (const int w : adj[static_cast<std::size_t>(v)]) {
                    if (reach[static_cast<std::size_t>(i)][static_cast<std::size_t>(w)]) continue;
                    reach[static_cast<std::size_t>(i)][static_cast<std::size_t>(w)] = 1;
                    q.push(w);
                }
            }
            reach[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = 0;
        }
        std::vector<std::vector<int>> edges_by_from(static_cast<std::size_t>(n));
        for (int i = 0; i < static_cast<int>(result.edges.size()); ++i) {
            const IncludeEdge& edge = result.edges[static_cast<std::size_t>(i)];
            if (edge.status != EdgeStatus::Project || edge.to < 0) continue;
            if (edge.from < 0 || edge.from >= n) continue;
            edges_by_from[static_cast<std::size_t>(edge.from)].push_back(i);
        }
        for (const std::vector<int>& group : edges_by_from) {
            for (const int index : group) {
                IncludeEdge& edge = result.edges[static_cast<std::size_t>(index)];
                const int c = edge.to;
                for (const int other_index : group) {
                    if (other_index == index) continue;
                    const int b = result.edges[static_cast<std::size_t>(other_index)].to;
                    if (b == c || b < 0) continue;
                    if (reach[static_cast<std::size_t>(b)][static_cast<std::size_t>(c)]) {
                        edge.structural_candidate = true;
                        ++stats.structural_candidates;
                        break;
                    }
                }
            }
        }
    }

    if (progress) progress("分析完成");
    return result;
}

void apply_semantic_hits(AnalysisResult& result,
                         const std::vector<SemanticUnusedHit>& hits)
{
    auto has_hit = [&](const SemanticUnusedHit& hit) {
        for (const SemanticUnusedHit& existing : result.unused_hits) {
            if (existing.rel_path == hit.rel_path && existing.line == hit.line
                && existing.raw == hit.raw) {
                return true;
            }
        }
        return false;
    };
    for (const SemanticUnusedHit& hit : hits) {
        bool matched = false;
        for (IncludeEdge& edge : result.edges) {
            if (edge.from < 0 || edge.from >= static_cast<int>(result.nodes.size())) continue;
            if (result.nodes[static_cast<std::size_t>(edge.from)].rel_path != hit.rel_path) continue;
            if (edge.line != hit.line) continue;
            if (edge.raw != hit.raw && !hit.raw.empty()) continue;
            if (!edge.semantic_unused) {
                edge.semantic_unused = true;
                ++result.nodes[static_cast<std::size_t>(edge.from)].semantic_unused;
            }
            matched = true;
            break;
        }
        if (!matched) {
            // 行号命中但 raw 可能有引号/尖括号差异时放宽按行号匹配
            for (IncludeEdge& edge : result.edges) {
                if (edge.from < 0 || edge.from >= static_cast<int>(result.nodes.size())) continue;
                if (result.nodes[static_cast<std::size_t>(edge.from)].rel_path != hit.rel_path) continue;
                if (edge.line != hit.line) continue;
                if (!edge.semantic_unused) {
                    edge.semantic_unused = true;
                    ++result.nodes[static_cast<std::size_t>(edge.from)].semantic_unused;
                }
                break;
            }
        }
        if (!has_hit(hit)) result.unused_hits.push_back(hit);
    }
    result.stats.unused_hits = static_cast<int>(result.unused_hits.size());
}

std::vector<std::vector<int>> build_adjacency(const AnalysisResult& result)
{
    std::vector<std::vector<int>> adj(result.nodes.size());
    for (const IncludeEdge& e : result.edges) {
        if (e.status != EdgeStatus::Project || e.from < 0 || e.to < 0) continue;
        adj[static_cast<std::size_t>(e.from)].push_back(e.to);
    }
    for (auto& list : adj) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    return adj;
}

std::vector<int> transitive_impact(const AnalysisResult& result, int start)
{
    if (start < 0 || start >= static_cast<int>(result.nodes.size())) return {};
    const auto adj = build_adjacency(result);
    std::vector<unsigned char> seen(result.nodes.size(), 0);
    std::queue<int> q;
    for (const int next : adj[static_cast<std::size_t>(start)]) {
        if (seen[static_cast<std::size_t>(next)]) continue;
        seen[static_cast<std::size_t>(next)] = 1;
        q.push(next);
    }
    seen[static_cast<std::size_t>(start)] = 1;
    while (!q.empty()) {
        const int v = q.front();
        q.pop();
        for (const int next : adj[static_cast<std::size_t>(v)]) {
            if (seen[static_cast<std::size_t>(next)]) continue;
            seen[static_cast<std::size_t>(next)] = 1;
            q.push(next);
        }
    }
    std::vector<int> out;
    for (std::size_t i = 0; i < seen.size(); ++i) {
        if (seen[i] && static_cast<int>(i) != start) out.push_back(static_cast<int>(i));
    }
    return out;
}
} // namespace dep_graph
