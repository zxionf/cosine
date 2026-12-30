#include "clang_backend.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define dep_popen _popen
#define dep_pclose _pclose
#else
#define dep_popen popen
#define dep_pclose pclose
#endif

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

std::string read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

#if !defined(_WIN32)
std::string shell_quote(const std::string& arg)
{
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out += "'";
    return out;
}
#endif

#if defined(_WIN32)
std::string win_quote_arg(const std::string& arg)
{
    if (arg.empty()) return "\"\"";
    bool need_quote = false;
    for (char c : arg) {
        if (c == ' ' || c == '\t' || c == '"') {
            need_quote = true;
            break;
        }
    }
    if (!need_quote) return arg;
    std::string out = "\"";
    std::size_t backslashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            ++backslashes;
            continue;
        }
        if (c == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
            backslashes = 0;
            continue;
        }
        out.append(backslashes, '\\');
        backslashes = 0;
        out.push_back(c);
    }
    out.append(backslashes * 2, '\\');
    out.push_back('"');
    return out;
}
#endif

bool capture_command(const std::vector<std::string>& args, std::string& output,
                     const std::atomic_bool* cancel = nullptr, bool* cancelled = nullptr)
{
    output.clear();
    if (cancelled != nullptr) *cancelled = false;
    if (args.empty()) return false;
#if defined(_WIN32)
    std::string command;
    for (const std::string& arg : args) {
        if (!command.empty()) command.push_back(' ');
        command += win_quote_arg(arg);
    }
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    HANDLE read_pipe = nullptr;
    HANDLE write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) return false;
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;
    si.hStdInput = nul;
    PROCESS_INFORMATION pi{};
    std::vector<char> mutable_command(command.begin(), command.end());
    mutable_command.push_back('\0');
    const BOOL ok = CreateProcessA(nullptr, mutable_command.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write_pipe);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(read_pipe);
        return false;
    }
    char buffer[4096];
    while (true) {
        if (cancel != nullptr && cancel->load()) {
            TerminateProcess(pi.hProcess, 1);
            if (cancelled != nullptr) *cancelled = true;
            break;
        }
        DWORD available = 0;
        if (!PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &available, nullptr)) break;
        if (available > 0) {
            DWORD read = 0;
            if (!ReadFile(read_pipe, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
            output.append(buffer, buffer + read);
            continue;
        }
        const DWORD wait = WaitForSingleObject(pi.hProcess, 15);
        if (wait == WAIT_OBJECT_0) {
            while (true) {
                DWORD left = 0;
                if (!PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &left, nullptr) || left == 0) break;
                DWORD read = 0;
                if (!ReadFile(read_pipe, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
                output.append(buffer, buffer + read);
            }
            break;
        }
    }
    WaitForSingleObject(pi.hProcess, 2000);
    CloseHandle(read_pipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    if (cancel != nullptr && cancel->load()) {
        if (cancelled != nullptr) *cancelled = true;
        return true;
    }
    std::string command;
    for (const std::string& arg : args) {
        if (!command.empty()) command.push_back(' ');
        command += shell_quote(arg);
    }
    command += " 2>&1";
    FILE* pipe = dep_popen(command.c_str(), "r");
    if (pipe == nullptr) return false;
    char buffer[4096];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
    dep_pclose(pipe);
    if (cancel != nullptr && cancel->load()) {
        if (cancelled != nullptr) *cancelled = true;
    }
    return true;
#endif
}

bool is_executable_candidate(const fs::path& path)
{
    std::error_code ec;
    return fs::exists(path, ec) && !ec && fs::is_regular_file(path, ec) && !ec;
}

void append_executable_candidates_from_path(const std::string& exe_name,
                                            std::vector<fs::path>& out)
{
    const char* path_env = std::getenv("PATH");
    if (path_env == nullptr) return;
    std::string path_text = path_env;
#if defined(_WIN32)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::size_t start = 0;
    while (start <= path_text.size()) {
        const std::size_t pos = path_text.find(sep, start);
        const std::size_t end = pos == std::string::npos ? path_text.size() : pos;
        if (end > start) {
            const std::string dir = path_text.substr(start, end - start);
            out.push_back(fs::path(dir) / exe_name);
        }
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
}

std::string env_string(const char* name)
{
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
}

bool json_parse_string(const std::string& text, std::size_t quote_pos, std::string& out)
{
    if (quote_pos >= text.size() || text[quote_pos] != '"') return false;
    out.clear();
    std::size_t i = quote_pos + 1;
    while (i < text.size()) {
        const char c = text[i++];
        if (c == '"') return true;
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (i >= text.size()) return false;
        const char esc = text[i++];
        switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (i + 4 > text.size()) return false;
                unsigned int value = 0;
                for (int k = 0; k < 4; ++k) {
                    const char h = text[i++];
                    value <<= 4;
                    if (h >= '0' && h <= '9') value |= static_cast<unsigned int>(h - '0');
                    else if (h >= 'a' && h <= 'f') value |= static_cast<unsigned int>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') value |= static_cast<unsigned int>(h - 'A' + 10);
                    else return false;
                }
                if (value < 0x80) out.push_back(static_cast<char>(value));
                else out.push_back('?');
                break;
            }
            default: out.push_back(esc); break;
        }
    }
    return false;
}

std::vector<std::string> split_command_line(const std::string& command)
{
    std::vector<std::string> tokens;
    std::string current;
    bool in_quote = false;
    for (std::size_t i = 0; i < command.size(); ++i) {
        const char c = command[i];
        if (c == '"') {
            in_quote = !in_quote;
            continue;
        }
        if (!in_quote && std::isspace(static_cast<unsigned char>(c))) {
            if (!current.empty()) {
                tokens.push_back(current);
                current.clear();
            }
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) tokens.push_back(current);
    return tokens;
}

std::string compiler_from_compile_commands(const fs::path& build_dir)
{
    const std::string text = read_file(build_dir / "compile_commands.json");
    if (text.empty()) return {};
    std::string command;
    {
        std::size_t pos = text.find("\"command\"");
        if (pos != std::string::npos) {
            pos = text.find(':', pos);
            if (pos != std::string::npos) {
                const std::size_t quote = text.find('"', pos + 1);
                if (quote != std::string::npos) json_parse_string(text, quote, command);
            }
        }
    }
    if (command.empty()) {
        std::size_t pos = text.find("\"arguments\"");
        if (pos != std::string::npos) {
            pos = text.find('[', pos);
            if (pos != std::string::npos) {
                const std::size_t quote = text.find('"', pos + 1);
                if (quote != std::string::npos) json_parse_string(text, quote, command);
            }
        }
    }
    if (command.empty()) return {};
    const std::vector<std::string> tokens = split_command_line(command);
    for (const std::string& token : tokens) {
        const std::string base = lower_copy(fs::path(token).filename().string());
        if (base.rfind("ccache", 0) == 0 || base.rfind("sccache", 0) == 0) continue;
        if (base.find("clang++") != std::string::npos || base.find("clang-cl") != std::string::npos
            || base.find("clang") != std::string::npos || base.find("g++") != std::string::npos
            || base.find("gcc") != std::string::npos || base == "cl.exe" || base == "cl") {
            return token;
        }
    }
    return tokens.empty() ? std::string{} : tokens.front();
}

std::string detect_compiler(const fs::path& root, const fs::path& build_dir)
{
    std::string compiler = compiler_from_compile_commands(build_dir);
    if (!compiler.empty()) return compiler;
    compiler = env_string("CXX");
    if (!compiler.empty()) return compiler;
    // 尝试 PATH 里的 g++ / clang++
    const char* names[] = {
#if defined(_WIN32)
        "g++.exe", "clang++.exe", "cl.exe"
#else
        "g++", "clang++", "c++"
#endif
    };
    for (const char* name : names) {
        std::vector<fs::path> candidates;
        append_executable_candidates_from_path(name, candidates);
        for (const fs::path& candidate : candidates) {
            if (is_executable_candidate(candidate)) return candidate.generic_string();
        }
    }
    (void)root;
    return {};
}

std::vector<std::string> query_compiler_include_dirs(const std::string& compiler)
{
    std::vector<std::string> dirs;
    if (compiler.empty()) return dirs;
    const std::vector<std::string> args = {compiler, "-E", "-x", "c++", "-", "-v"};
    std::string output;
    if (!capture_command(args, output)) return dirs;
    std::istringstream in(output);
    std::string line;
    bool collecting = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find("#include <...> search starts here:") != std::string::npos) {
            collecting = true;
            continue;
        }
        if (!collecting) continue;
        if (line.find("End of search list.") != std::string::npos) break;
        const std::string trimmed = trim_copy(line);
        if (trimmed.empty()) continue;
        std::error_code ec;
        const fs::path p = fs::weakly_canonical(fs::path(trimmed), ec);
        if (ec) continue;
        if (!fs::is_directory(p, ec) || ec) continue;
        const std::string s = slash_copy(p.generic_string());
        // GCC 的 include-fixed / 内置 include / backward 与 clang 自带头有冲突 避开
        if (s.find("/include-fixed") != std::string::npos
            || s.find("/include/c++/backward") != std::string::npos
            || (s.find("/lib/gcc/") != std::string::npos
                && s.find("/include/c++") == std::string::npos)) {
            continue;
        }
        if (std::find(dirs.begin(), dirs.end(), s) == dirs.end()) dirs.push_back(s);
    }
    return dirs;
}

bool parse_location(const std::string& location, std::string& path, int& line)
{
    std::string loc = trim_copy(location);
    const std::size_t col_sep = loc.rfind(':');
    if (col_sep == std::string::npos) return false;
    const std::size_t line_sep = loc.rfind(':', col_sep - 1);
    if (line_sep == std::string::npos || col_sep == 0) return false;
    const std::string col_text = loc.substr(col_sep + 1);
    const std::string line_text = loc.substr(line_sep + 1, col_sep - line_sep - 1);
    if (col_text.empty() || line_text.empty()) return false;
    for (char c : col_text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    for (char c : line_text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    line = std::atoi(line_text.c_str());
    path = loc.substr(0, line_sep);
    return line > 0 && !path.empty();
}

std::string clean_header_name(std::string raw)
{
    raw = trim_copy(raw);
    if (raw.size() >= 2 && ((raw.front() == '<' && raw.back() == '>')
                            || (raw.front() == '"' && raw.back() == '"'))) {
        raw = raw.substr(1, raw.size() - 2);
    }
    return raw;
}
} // namespace

std::string detect_clang_tidy()
{
    const std::string env_path = env_string("COSINE_CLANG_TIDY");
    if (!env_path.empty()) {
        const fs::path p(env_path);
        if (is_executable_candidate(p)) return p.generic_string();
    }
    std::vector<fs::path> candidates;
#if defined(_WIN32)
    const std::string exe = "clang-tidy.exe";
    append_executable_candidates_from_path(exe, candidates);
    const std::string local = env_string("LOCALAPPDATA");
    if (!local.empty()) {
        candidates.push_back(fs::path(local) / "Zed" / "extensions" / "build" / "wasi-sdk"
                             / "bin" / "clang-tidy.exe");
        std::error_code ec;
        const fs::path zed_langs = fs::path(local) / "Zed" / "languages" / "clangd";
        if (fs::is_directory(zed_langs, ec) && !ec) {
            for (const fs::directory_entry& entry : fs::directory_iterator(zed_langs, ec)) {
                if (ec) break;
                if (!entry.is_directory(ec) || ec) continue;
                candidates.push_back(entry.path() / "bin" / "clang-tidy.exe");
                candidates.push_back(entry.path() / "bin" / "clang-tidy");
            }
        }
        const fs::path zed_ext = fs::path(local) / "Zed" / "extensions";
        if (fs::is_directory(zed_ext, ec) && !ec) {
            for (const fs::directory_entry& entry : fs::directory_iterator(zed_ext, ec)) {
                if (ec) break;
                if (!entry.is_directory(ec) || ec) continue;
                candidates.push_back(entry.path() / "build" / "wasi-sdk" / "bin"
                                     / "clang-tidy.exe");
            }
        }
    }
    const std::string pf = env_string("ProgramFiles");
    if (!pf.empty()) {
        candidates.push_back(fs::path(pf) / "LLVM" / "bin" / "clang-tidy.exe");
    }
#else
    const std::string exe = "clang-tidy";
    append_executable_candidates_from_path(exe, candidates);
#endif
    for (const fs::path& candidate : candidates) {
        if (is_executable_candidate(candidate)) return candidate.generic_string();
    }
    return {};
}

void parse_clang_tidy_output(const std::string& output,
                             const std::filesystem::path& root,
                             std::vector<SemanticUnusedHit>& hits,
                             std::vector<std::string>& warnings)
{
    std::error_code root_ec;
    const fs::path root_abs = fs::weakly_canonical(root, root_ec);
    const fs::path base = root_ec ? root : root_abs;
    std::istringstream in(output);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find("is not used directly") == std::string::npos) continue;
        if (line.find("misc-include-cleaner") == std::string::npos) continue;
        std::size_t marker = line.find(": warning: ");
        std::size_t marker_len = 11;
        if (marker == std::string::npos) {
            marker = line.find(": error: ");
            marker_len = 9;
        }
        if (marker == std::string::npos) continue;
        std::string raw_path;
        int line_no = 0;
        if (!parse_location(line.substr(0, marker), raw_path, line_no)) continue;
        std::error_code ec;
        fs::path file_path = fs::path(slash_copy(raw_path));
        if (file_path.is_relative()) file_path = base / file_path;
        const fs::path rel_path = fs::relative(fs::weakly_canonical(file_path, ec), base, ec);
        if (ec) continue;
        const std::string rel = slash_copy(rel_path.generic_string());
        if (rel.empty() || rel.rfind("..", 0) == 0) continue;

        const std::string message = line.substr(marker + marker_len);
        std::string header_name;
        const std::size_t header_pos = message.find("included header ");
        if (header_pos != std::string::npos) {
            const std::size_t begin = header_pos + 16;
            const std::size_t end = message.find(" is not used directly", begin);
            if (end != std::string::npos) {
                header_name = clean_header_name(message.substr(begin, end - begin));
            }
        }
        SemanticUnusedHit hit;
        hit.rel_path = rel;
        hit.line = line_no;
        hit.raw = header_name;
        hit.backend = "clang-tidy";
        bool duplicate = false;
        for (const SemanticUnusedHit& existing : hits) {
            if (existing.rel_path == hit.rel_path && existing.line == hit.line
                && existing.raw == hit.raw) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) hits.push_back(std::move(hit));
    }
    (void)warnings;
}

ClangResult run_clang_tidy(const ClangOptions& options)
{
    ClangResult result;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(options.root, ec);
    if (ec || !fs::exists(root)) {
        result.attempted = true;
        result.error = "仓库根目录不存在";
        return result;
    }
    const fs::path raw_build = options.build_dir.is_absolute() ? options.build_dir
                                                               : root / options.build_dir;
    const fs::path build_dir = fs::weakly_canonical(raw_build, ec);
    if (ec || !fs::exists(build_dir)) {
        result.attempted = true;
        result.error = "找不到 build 目录或 compile_commands.json: " + raw_build.generic_string();
        if (!fs::exists(build_dir / "compile_commands.json", ec)) {
            return result;
        }
    }

    std::string tool = trim_copy(options.clang_tidy_path);
    if (tool.empty()) tool = detect_clang_tidy();
    if (tool.empty()) {
        result.attempted = true;
        result.error = "未找到 clang-tidy（可在界面填写路径或设置 COSINE_CLANG_TIDY）";
        return result;
    }
    const fs::path tool_path(tool);
    if (!is_executable_candidate(tool_path) && tool.find('/') != std::string::npos) {
        result.attempted = true;
        result.error = "clang-tidy 路径不存在: " + tool;
        return result;
    }
    result.tool_path = tool;
    result.attempted = true;

    const std::string compiler = detect_compiler(root, build_dir);
    const std::vector<std::string> include_dirs = query_compiler_include_dirs(compiler);
    if (include_dirs.empty()) {
        result.warnings.push_back("compiler include dirs empty, compiler=" + compiler);
    }
    std::vector<std::string> extra_args;
#if defined(_WIN32)
    const std::string compiler_lower = lower_copy(compiler);
    if (compiler_lower.find("mingw") != std::string::npos
        || compiler_lower.find("g++") != std::string::npos
        || compiler_lower.find("gcc") != std::string::npos) {
        extra_args.push_back("--extra-arg-before=--target=x86_64-w64-windows-gnu");
    }
#endif
    for (const std::string& dir : include_dirs) {
        extra_args.push_back("--extra-arg=-I" + dir);
    }

    const int total = static_cast<int>(options.source_files.size());
    if (options.progress) options.progress(0, total, "启动 clang-tidy");
    if (total == 0) {
        result.ok = true;
        return result;
    }

    std::atomic<int> next_index{0};
    std::atomic<int> processed{0};
    std::atomic<int> skipped{0};
    std::atomic<bool> stop{false};
    std::atomic<bool> cancelled_flag{false};
    std::mutex merge_mutex;

    const int job_count = std::clamp(options.jobs > 0 ? options.jobs : 2, 1, total);
    std::vector<std::thread> workers;
    workers.reserve(static_cast<std::size_t>(job_count));
    for (int worker_id = 0; worker_id < job_count; ++worker_id) {
        workers.emplace_back([&]() {
            while (true) {
                if (stop.load() || (options.cancel && options.cancel->load())) {
                    if (options.cancel && options.cancel->load()) cancelled_flag.store(true);
                    return;
                }
                const int index = next_index.fetch_add(1);
                if (index >= total) return;
                const fs::path source_rel(options.source_files[static_cast<std::size_t>(index)]);
                const fs::path source_abs = source_rel.is_absolute() ? source_rel : root / source_rel;
                const std::string source_text = slash_copy(source_rel.generic_string());
                if (!is_executable_candidate(source_abs)) {
                    skipped.fetch_add(1);
                    const int done = processed.fetch_add(1) + 1;
                    if (options.progress) options.progress(done, total, source_text);
                    continue;
                }
                std::vector<std::string> args = {tool, "-p", build_dir.generic_string(),
                    "--checks=-*,misc-include-cleaner", "--quiet", "--header-filter=.*"};
                args.insert(args.end(), extra_args.begin(), extra_args.end());
                args.push_back(slash_copy(source_abs.generic_string()));
                std::string output;
                bool source_cancelled = false;
                if (!capture_command(args, output,
                                     options.cancel ? options.cancel.get() : nullptr,
                                     &source_cancelled)) {
                    {
                        std::lock_guard<std::mutex> lock(merge_mutex);
                        if (result.error.empty()) result.error = "无法启动 clang-tidy: " + tool;
                    }
                    stop.store(true);
                    return;
                }
                if (source_cancelled || (options.cancel && options.cancel->load())) {
                    cancelled_flag.store(true);
                    stop.store(true);
                    return;
                }
                if (output.find("Compile command not found") != std::string::npos
                    || output.find("Skipping") != std::string::npos) {
                    skipped.fetch_add(1);
                    {
                        std::lock_guard<std::mutex> lock(merge_mutex);
                        if (result.warnings.size() < 16) {
                            result.warnings.push_back("跳过（无编译命令）: " + source_text);
                        }
                    }
                    const int done = processed.fetch_add(1) + 1;
                    if (options.progress) options.progress(done, total, source_text);
                    continue;
                }

                std::vector<SemanticUnusedHit> local_hits;
                std::vector<std::string> local_warnings;
                parse_clang_tidy_output(output, root, local_hits, local_warnings);
                const bool has_error = output.find("error: ") != std::string::npos
                    && output.find("clang-diagnostic-error") != std::string::npos;
                {
                    std::lock_guard<std::mutex> lock(merge_mutex);
                    for (SemanticUnusedHit& hit : local_hits) result.hits.push_back(hit);
                    ClangSourceResult source_result;
                    source_result.source_rel = source_text;
                    source_result.hits = std::move(local_hits);
                    source_result.cacheable = !has_error;
                    result.source_results.push_back(std::move(source_result));
                    if (has_error && result.warnings.size() < 16) {
                        result.warnings.push_back("解析告警: " + source_text);
                    }
                }
                const int done = processed.fetch_add(1) + 1;
                if (options.progress) options.progress(done, total, source_text);
            }
        });
    }
    for (std::thread& worker : workers) worker.join();

    result.processed = processed.load();
    result.skipped = skipped.load();
    result.cancelled = cancelled_flag.load() || (options.cancel && options.cancel->load());
    result.ok = result.error.empty() && !result.cancelled;
    if (options.progress) {
        options.progress(result.processed, total,
                         result.cancelled ? "unused 分析已取消" : "unused 分析完成");
    }
    return result;
}
} // namespace dep_graph
