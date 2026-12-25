// inject_arcade_payload：把记事本文本区变成文字游戏机
// 只依赖 Win32 / GDI 不依赖 cosine src

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "protocol.hpp"

#include <richedit.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

namespace
{
HMODULE g_module = nullptr;

struct TimerPeriod
{
    bool active = false;

    TimerPeriod()
    {
        active = timeBeginPeriod(1) == TIMERR_NOERROR;
    }

    ~TimerPeriod()
    {
        if (active) timeEndPeriod(1);
    }
};

double now_seconds()
{
    static LARGE_INTEGER freq{};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(freq.QuadPart);
}

bool is_cloaked(HWND hwnd)
{
    return false;
}

struct FindWindowData
{
    DWORD pid = 0;
    HWND best = nullptr;
    long long best_area = 0;
};

BOOL CALLBACK enum_target_window(HWND hwnd, LPARAM param)
{
    auto* data = reinterpret_cast<FindWindowData*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != data->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex_style & WS_EX_TOOLWINDOW) != 0) return TRUE;
    if (is_cloaked(hwnd)) return TRUE;
    RECT r{};
    if (!GetWindowRect(hwnd, &r)) return TRUE;
    const long long w = r.right - r.left;
    const long long h = r.bottom - r.top;
    if (w < 120 || h < 80) return TRUE;
    const long long area = w * h;
    if (data->best == nullptr || area > data->best_area) {
        data->best = hwnd;
        data->best_area = area;
    }
    return TRUE;
}

HWND find_main_window(DWORD pid)
{
    FindWindowData data;
    data.pid = pid;
    EnumWindows(enum_target_window, reinterpret_cast<LPARAM>(&data));
    return data.best;
}

struct FindEditData
{
    HWND found = nullptr;
};

BOOL CALLBACK enum_child_window(HWND child, LPARAM param)
{
    auto* data = reinterpret_cast<FindEditData*>(param);
    wchar_t cls[128]{};
    if (GetClassNameW(child, cls, static_cast<int>(std::size(cls))) > 0) {
        if (std::wcscmp(cls, L"RichEditD2DPT") == 0) {
            data->found = child;
            return FALSE;
        }
        if (std::wcsstr(cls, L"RichEdit") != nullptr && data->found == nullptr) {
            data->found = child;
        }
    }
    return TRUE;
}

HWND find_edit_window(HWND main)
{
    FindEditData data;
    if (main != nullptr) EnumChildWindows(main, enum_child_window, reinterpret_cast<LPARAM>(&data));
    return data.found;
}

bool target_is_foreground(HWND target)
{
    if (target == nullptr) return false;
    const HWND foreground = GetForegroundWindow();
    if (foreground == nullptr) return false;
    return foreground == target || GetAncestor(foreground, GA_ROOT) == target;
}

std::wstring get_edit_text(HWND edit)
{
    if (edit == nullptr || !IsWindow(edit)) return {};
    LRESULT len = SendMessageW(edit, WM_GETTEXTLENGTH, 0, 0);
    if (len < 0) len = GetWindowTextLengthW(edit);
    if (len > 512 * 1024) len = 512 * 1024;
    std::wstring text(static_cast<std::size_t>(len) + 2, L'\0');
    const LRESULT copied = SendMessageW(edit, WM_GETTEXT, static_cast<WPARAM>(len + 1),
                                        reinterpret_cast<LPARAM>(text.data()));
    const std::size_t count = copied > 0 ? static_cast<std::size_t>(copied) : 0;
    text.resize(std::min(count, text.size()));
    return text;
}

bool set_edit_text(HWND edit, const std::wstring& text)
{
    if (edit == nullptr || !IsWindow(edit)) return false;
    return SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str())) != 0;
}

void mark_edit_clean(HWND edit)
{
    if (edit == nullptr || !IsWindow(edit)) return;
    SendMessageW(edit, EM_SETMODIFY, FALSE, 0);
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
}

void append_text(std::wstring& out, const wchar_t* fmt, ...)
{
    wchar_t buffer[1024]{};
    va_list args;
    va_start(args, fmt);
    vswprintf(buffer, 1024, fmt, args);
    va_end(args);
    out += buffer;
}

struct GameState
{
    LONG mode = inject_arcade::kModeOff;
    bool active = false;
    bool paused = false;
    bool game_over = false;
    double elapsed = 0.0;
    double move_accum = 0.0;
    unsigned int seed = 0xC0FFEEu;
    int score = 0;
    int best = 0;
    int pending[8]{};
    int pending_count = 0;
    HWND target = nullptr;
    HWND edit = nullptr;
    std::wstring original_text;
    bool has_snapshot = false;
    bool font_changed = false;
    bool has_original_format = false;
    CHARFORMAT2W original_format{};
    CHARFORMAT2W mono_format{};

    // snake
    static constexpr int kSnakeW = 30;
    static constexpr int kSnakeH = 14;
    int snake_x[kSnakeW * kSnakeH]{};
    int snake_y[kSnakeW * kSnakeH]{};
    int snake_len = 0;
    int snake_dir = 1;
    int snake_pending_dir = 1;
    int food_x = 0;
    int food_y = 0;
    double snake_step = 0.135;

    // 2048
    int grid[4][4]{};
};

GameState g_game;
inject_arcade::SharedState* g_state = nullptr;
HHOOK g_keyboard_hook = nullptr;
TimerPeriod* g_timer_period = nullptr;

unsigned int next_random()
{
    g_game.seed ^= g_game.seed << 13;
    g_game.seed ^= g_game.seed >> 17;
    g_game.seed ^= g_game.seed << 5;
    return g_game.seed;
}

int random_range(int lo, int hi)
{
    if (hi <= lo) return lo;
    return lo + static_cast<int>(next_random() % static_cast<unsigned int>(hi - lo));
}

bool snake_contains(int x, int y)
{
    for (int i = 0; i < g_game.snake_len; ++i) {
        if (g_game.snake_x[i] == x && g_game.snake_y[i] == y) return true;
    }
    return false;
}

void spawn_food()
{
    for (int tries = 0; tries < 500; ++tries) {
        const int x = random_range(0, GameState::kSnakeW);
        const int y = random_range(0, GameState::kSnakeH);
        if (!snake_contains(x, y)) {
            g_game.food_x = x;
            g_game.food_y = y;
            return;
        }
    }
    g_game.food_x = 0;
    g_game.food_y = 0;
}

void reset_snake()
{
    g_game.snake_len = 4;
    const int cx = GameState::kSnakeW / 2;
    const int cy = GameState::kSnakeH / 2;
    for (int i = 0; i < g_game.snake_len; ++i) {
        g_game.snake_x[i] = cx - i;
        g_game.snake_y[i] = cy;
    }
    g_game.snake_dir = 1;
    g_game.snake_pending_dir = 1;
    g_game.food_x = 2;
    g_game.food_y = 2;
    spawn_food();
    g_game.game_over = false;
    g_game.move_accum = 0.0;
    g_game.score = 0;
    g_game.paused = false;
}

void add_random_tile()
{
    int empty_x[16]{};
    int empty_y[16]{};
    int count = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            if (g_game.grid[y][x] == 0) {
                empty_x[count] = x;
                empty_y[count] = y;
                ++count;
            }
        }
    }
    if (count == 0) return;
    const int pick = random_range(0, count);
    g_game.grid[empty_y[pick]][empty_x[pick]] = random_range(0, 10) == 0 ? 4 : 2;
}

void reset_2048()
{
    std::memset(g_game.grid, 0, sizeof(g_game.grid));
    add_random_tile();
    add_random_tile();
    g_game.game_over = false;
    g_game.move_accum = 0.0;
    g_game.score = 0;
    g_game.paused = false;
}

void reset_game(LONG mode)
{
    g_game.seed = static_cast<unsigned int>(GetTickCount64() ^ (GetCurrentProcessId() << 8));
    g_game.pending_count = 0;
    g_game.score = 0;
    if (mode == inject_arcade::kModeSnake) {
        reset_snake();
    } else if (mode == inject_arcade::kMode2048) {
        reset_2048();
    }
    g_game.elapsed = 0.0;
}

bool apply_snake_move()
{
    int dir = g_game.snake_dir;
    if (g_game.snake_pending_dir != g_game.snake_dir) {
        const int next = g_game.snake_pending_dir;
        const bool opposite = (g_game.snake_dir == 0 && next == 2) ||
                              (g_game.snake_dir == 2 && next == 0) ||
                              (g_game.snake_dir == 1 && next == 3) ||
                              (g_game.snake_dir == 3 && next == 1);
        if (!opposite && next != g_game.snake_dir) dir = next;
    }
    g_game.snake_dir = dir;
    g_game.snake_pending_dir = dir;
    int nx = g_game.snake_x[0];
    int ny = g_game.snake_y[0];
    if (dir == 0) --ny;
    if (dir == 1) ++nx;
    if (dir == 2) ++ny;
    if (dir == 3) --nx;
    if (nx < 0 || nx >= GameState::kSnakeW || ny < 0 || ny >= GameState::kSnakeH) {
        g_game.game_over = true;
        return true;
    }
    if (snake_contains(nx, ny)) {
        g_game.game_over = true;
        return true;
    }
    const bool ate = nx == g_game.food_x && ny == g_game.food_y;
    if (ate) {
        if (g_game.snake_len < GameState::kSnakeW * GameState::kSnakeH) ++g_game.snake_len;
        for (int i = g_game.snake_len - 1; i > 0; --i) {
            g_game.snake_x[i] = g_game.snake_x[i - 1];
            g_game.snake_y[i] = g_game.snake_y[i - 1];
        }
    } else {
        for (int i = g_game.snake_len - 1; i > 0; --i) {
            g_game.snake_x[i] = g_game.snake_x[i - 1];
            g_game.snake_y[i] = g_game.snake_y[i - 1];
        }
    }
    g_game.snake_x[0] = nx;
    g_game.snake_y[0] = ny;
    if (ate) {
        g_game.score += 10;
        g_game.best = std::max(g_game.best, g_game.score);
        spawn_food();
    }
    return ate;
}

bool grid_move(int dir, bool& moved)
{
    moved = false;
    auto slide_line = [&](int* line) {
        int values[4]{};
        int count = 0;
        for (int i = 0; i < 4; ++i) {
            if (line[i] != 0) values[count++] = line[i];
        }
        int merged[4]{};
        int merged_count = 0;
        for (int i = 0; i < count; ++i) {
            if (i + 1 < count && values[i] == values[i + 1] && values[i] != 0) {
                const int value = values[i] * 2;
                merged[merged_count++] = value;
                g_game.score += value;
                g_game.best = std::max(g_game.best, g_game.score);
                ++i;
            } else {
                merged[merged_count++] = values[i];
            }
        }
        for (int i = 0; i < 4; ++i) {
            const int value = i < merged_count ? merged[i] : 0;
            if (line[i] != value) moved = true;
            line[i] = value;
        }
    };
    if (dir == 0 || dir == 2) {
        for (int x = 0; x < 4; ++x) {
            int line[4]{};
            for (int i = 0; i < 4; ++i) {
                const int y = dir == 0 ? i : 3 - i;
                line[i] = g_game.grid[y][x];
            }
            slide_line(line);
            for (int i = 0; i < 4; ++i) {
                const int y = dir == 0 ? i : 3 - i;
                g_game.grid[y][x] = line[i];
            }
        }
    } else {
        for (int y = 0; y < 4; ++y) {
            int line[4]{};
            for (int i = 0; i < 4; ++i) {
                const int x = dir == 3 ? i : 3 - i;
                line[i] = g_game.grid[y][x];
            }
            slide_line(line);
            for (int i = 0; i < 4; ++i) {
                const int x = dir == 3 ? i : 3 - i;
                g_game.grid[y][x] = line[i];
            }
        }
    }
    if (moved) add_random_tile();
    bool any_move = false;
    for (int y = 0; y < 4 && !any_move; ++y) {
        for (int x = 0; x < 4 && !any_move; ++x) {
            if (g_game.grid[y][x] == 0) any_move = true;
            else if (x + 1 < 4 && g_game.grid[y][x] == g_game.grid[y][x + 1]) any_move = true;
            else if (y + 1 < 4 && g_game.grid[y][x] == g_game.grid[y + 1][x]) any_move = true;
        }
    }
    if (!any_move) g_game.game_over = true;
    return moved;
}

std::wstring render_game()
{
    std::wstring out;
    if (g_game.mode == inject_arcade::kModeSnake) {
        append_text(out, L" ARCADE NOTEPAD  ::  SNAKE\n");
        append_text(out, L" Score: %04d   Length: %02d   Best: %04d%ls%ls\n", g_game.score,
                    g_game.snake_len, g_game.best, g_game.paused ? L"   [PAUSED]" : L"",
                    g_game.game_over ? L"   [GAME OVER]" : L"");
        out += L" +";
        for (int x = 0; x < GameState::kSnakeW; ++x) out += L"---";
        out += L"+\n";
        for (int y = 0; y < GameState::kSnakeH; ++y) {
            out += L" | ";
            for (int x = 0; x < GameState::kSnakeW; ++x) {
                wchar_t cell = L' ';
                if (x == g_game.food_x && y == g_game.food_y) cell = L'*';
                else if (g_game.snake_x[0] == x && g_game.snake_y[0] == y) cell = L'@';
                else if (snake_contains(x, y)) cell = L'o';
                if (cell == L' ') out += L" . ";
                else if (cell == L'o') out += L" o ";
                else if (cell == L'@') out += L" @ ";
                else out += L" * ";
            }
            out += L" |\n";
        }
        out += L" +";
        for (int x = 0; x < GameState::kSnakeW; ++x) out += L"---";
        out += L"+\n";
        out += L" Arrow/WASD move   P pause   R restart   Esc exit\n";
        if (g_game.game_over) out += L" *** GAME OVER - press R to restart or Esc to exit ***\n";
        else if (g_game.paused) out += L" *** PAUSED - press P to continue ***\n";
        else out += L" eat * to grow\n";
    } else {
        append_text(out, L" ARCADE NOTEPAD  ::  2048\n");
        append_text(out, L" Score: %05d   Best: %05d%ls%ls\n", g_game.score, g_game.best,
                    g_game.paused ? L"   [PAUSED]" : L"",
                    g_game.game_over ? L"   [GAME OVER]" : L"");
        out += L" +------+------+------+------+\n";
        for (int y = 0; y < 4; ++y) {
            out += L" |";
            for (int x = 0; x < 4; ++x) {
                if (g_game.grid[y][x] == 0) out += L"      |";
                else {
                    wchar_t cell[16]{};
                    swprintf(cell, 16, L"%5d |", g_game.grid[y][x]);
                    out += cell;
                }
            }
            out += L"\n +------+------+------+------+\n";
        }
        out += L" Arrow/WASD move   P pause   R restart   Esc exit\n";
        if (g_game.game_over) out += L" *** GAME OVER - press R to restart or Esc to exit ***\n";
        else if (g_game.paused) out += L" *** PAUSED - press P to continue ***\n";
        else out += L" merge equal numbers\n";
    }
    return out;
}

void render_if_active()
{
    if (!g_game.active || g_game.edit == nullptr || !IsWindow(g_game.edit)) return;
    const std::wstring frame = render_game();
    set_edit_text(g_game.edit, frame);
    if (g_game.font_changed) {
        SendMessageW(g_game.edit, EM_SETCHARFORMAT, SCF_ALL,
                     reinterpret_cast<LPARAM>(&g_game.mono_format));
        SendMessageW(g_game.edit, EM_SETCHARFORMAT, SCF_DEFAULT,
                     reinterpret_cast<LPARAM>(&g_game.mono_format));
    }
    SendMessageW(g_game.edit, EM_SETMODIFY, FALSE, 0);
}

void build_mono_format(CHARFORMAT2W& fmt)
{
    std::memset(&fmt, 0, sizeof(fmt));
    fmt.cbSize = sizeof(fmt);
    fmt.dwMask = CFM_FACE | CFM_SIZE | CFM_CHARSET;
    fmt.yHeight = 220;
    fmt.bCharSet = DEFAULT_CHARSET;
    fmt.bPitchAndFamily = FIXED_PITCH | FF_MODERN;
    wcsncpy(fmt.szFaceName, L"Consolas", LF_FACESIZE);
    fmt.szFaceName[LF_FACESIZE - 1] = L'\0';
}

void apply_monospace_font(HWND edit)
{
    if (edit == nullptr || !IsWindow(edit) || g_game.font_changed) return;
    CHARFORMAT2W original{};
    original.cbSize = sizeof(original);
    SendMessageW(edit, EM_GETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&original));
    g_game.original_format = original;
    g_game.has_original_format = true;
    build_mono_format(g_game.mono_format);
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&g_game.mono_format));
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&g_game.mono_format));
    g_game.font_changed = true;
}

void restore_font(HWND edit)
{
    if (!g_game.font_changed) return;
    if (edit != nullptr && IsWindow(edit) && g_game.has_original_format) {
        CHARFORMAT2W original = g_game.original_format;
        original.cbSize = sizeof(original);
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&original));
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&original));
    }
    g_game.font_changed = false;
    g_game.has_original_format = false;
}

void deactivate_game()
{
    if (g_keyboard_hook != nullptr) {
        UnhookWindowsHookEx(g_keyboard_hook);
        g_keyboard_hook = nullptr;
    }
    if (g_game.active) {
        if (g_game.edit != nullptr && IsWindow(g_game.edit) && g_game.has_snapshot) {
            set_edit_text(g_game.edit, g_game.original_text);
            mark_edit_clean(g_game.edit);
        }
        restore_font(g_game.edit);
    }
    g_game.original_text.clear();
    g_game.has_snapshot = false;
    g_game.active = false;
    g_game.mode = inject_arcade::kModeOff;
    g_game.paused = false;
    g_game.game_over = false;
    g_game.pending_count = 0;
}

void activate_game(LONG mode)
{
    if (mode == inject_arcade::kModeOff || g_game.target == nullptr || !IsWindow(g_game.target)) {
        return;
    }
    if (g_game.edit == nullptr || !IsWindow(g_game.edit)) {
        g_game.edit = find_edit_window(g_game.target);
    }
    if (g_game.edit == nullptr) return;
    if (!g_game.active) {
        g_game.original_text = get_edit_text(g_game.edit);
        g_game.has_snapshot = true;
        apply_monospace_font(g_game.edit);
        g_keyboard_hook = SetWindowsHookExW(
            WH_KEYBOARD_LL,
            [](int code, WPARAM wparam, LPARAM lparam) -> LRESULT {
                if (code == HC_ACTION && g_game.active) {
                    const bool key_down = wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN;
                    const bool key_up = wparam == WM_KEYUP || wparam == WM_SYSKEYUP;
                    if ((key_down || key_up) && target_is_foreground(g_game.target)) {
                        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                        const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                        const bool win = (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 ||
                                         (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
                        if (!ctrl && !alt && !win) {
                            auto* info = reinterpret_cast<KBDLLHOOKSTRUCT*>(lparam);
                            const DWORD vk_check = info->vkCode;
                            if (vk_check == VK_CONTROL || vk_check == VK_LCONTROL || vk_check == VK_RCONTROL ||
                                vk_check == VK_MENU || vk_check == VK_LMENU || vk_check == VK_RMENU ||
                                vk_check == VK_LWIN || vk_check == VK_RWIN) {
                                return CallNextHookEx(g_keyboard_hook, code, wparam, lparam);
                            }
                            if (key_down) {
                                const DWORD vk = info->vkCode;
                                if (vk == VK_ESCAPE) {
                                    if (g_state != nullptr) {
                                        InterlockedExchange(&g_state->mode, inject_arcade::kModeOff);
                                    } else {
                                        g_game.mode = inject_arcade::kModeOff;
                                    }
                                    return 1;
                                }
                                if (vk == 'P') {
                                    if (g_state != nullptr) {
                                        const LONG current = InterlockedCompareExchange(&g_state->paused, 0, 0);
                                        InterlockedExchange(&g_state->paused, current == 0 ? 1 : 0);
                                    } else {
                                        g_game.paused = !g_game.paused;
                                    }
                                    return 1;
                                }
                                if (vk == 'R') {
                                    if (g_state != nullptr) {
                                        InterlockedExchange(&g_state->restart_requested, 1);
                                    } else {
                                        g_game.pending_count = 0;
                                    }
                                    return 1;
                                }
                                int dir = -1;
                                if (vk == VK_UP || vk == 'W') dir = 0;
                                else if (vk == VK_RIGHT || vk == 'D') dir = 1;
                                else if (vk == VK_DOWN || vk == 'S') dir = 2;
                                else if (vk == VK_LEFT || vk == 'A') dir = 3;
                                if (dir >= 0) {
                                    if (g_game.pending_count < 8) {
                                        g_game.pending[g_game.pending_count++] = dir;
                                    }
                                    return 1;
                                }
                            }
                            return 1;
                        }
                    }
                }
                return CallNextHookEx(g_keyboard_hook, code, wparam, lparam);
            },
            g_module, 0);
        g_game.mode = mode;
        g_game.active = true;
        g_game.paused = false;
        reset_game(mode);
    } else {
        g_game.mode = mode;
        reset_game(mode);
    }
    if (g_state != nullptr) {
        InterlockedExchange(&g_state->paused, 0);
        InterlockedExchange(&g_state->restart_requested, 0);
    }
    render_if_active();
}

bool pump_messages()
{
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) > 0) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

bool run_payload(HMODULE module)
{
    wchar_t mutex_name[128]{};
    swprintf(mutex_name, 128, L"Local\\CosineInjectArcadePayload_%lu",
             static_cast<unsigned long>(GetCurrentProcessId()));
    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, mutex_name);
    const bool already_running = instance_mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS;
    if (already_running) {
        if (instance_mutex != nullptr) {
            ReleaseMutex(instance_mutex);
            CloseHandle(instance_mutex);
        }
        return true;
    }

    TimerPeriod timer_period;
    g_timer_period = &timer_period;
    Sleep(80);

    inject_arcade::SharedState fallback{};
    fallback.magic = inject_arcade::kMagic;
    fallback.version = inject_arcade::kVersion;
    fallback.mode = inject_arcade::kModeSnake;
    fallback.target_pid = GetCurrentProcessId();

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                      inject_arcade::kSharedMemoryName);
    void* view = nullptr;
    inject_arcade::SharedState* state = &fallback;
    bool mapped_shared = false;
    if (mapping != nullptr) {
        view = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                             sizeof(inject_arcade::SharedState));
        if (view != nullptr) {
            auto* shared = reinterpret_cast<inject_arcade::SharedState*>(view);
            if (shared->magic == inject_arcade::kMagic && shared->version == inject_arcade::kVersion) {
                state = shared;
                mapped_shared = true;
            }
        }
    }
    g_state = state;

    double last_tick = now_seconds();
    double next_target_check = 0.0;
    if (mapped_shared) InterlockedExchange(&state->payload_ready, 1);

    while (true) {
        if (!pump_messages()) break;
        if (mapped_shared && InterlockedCompareExchange(&state->eject_requested, 0, 0) != 0) break;

        LONG desired_mode = InterlockedCompareExchange(&state->mode, 0, 0);
        if (desired_mode < inject_arcade::kModeOff || desired_mode > inject_arcade::kMode2048) {
            desired_mode = inject_arcade::kModeOff;
        }
        const LONG desired_paused = InterlockedCompareExchange(&state->paused, 0, 0);
        const LONG restart = InterlockedCompareExchange(&state->restart_requested, 0, 0);

        const double now = now_seconds();
        const bool target_gone = g_game.target == nullptr || !IsWindow(g_game.target) ||
                                 !IsWindowVisible(g_game.target);
        if (target_gone || now >= next_target_check) {
            const HWND next_target = find_main_window(GetCurrentProcessId());
            next_target_check = now + 0.75;
            if (next_target != g_game.target) {
                deactivate_game();
                g_game.target = next_target;
                g_game.edit = nullptr;
            }
        }

        if (g_game.target == nullptr) {
            Sleep(8);
            continue;
        }
        if (g_game.edit == nullptr || !IsWindow(g_game.edit)) {
            g_game.edit = find_edit_window(g_game.target);
        }

        if (desired_mode != g_game.mode) {
            if (desired_mode == inject_arcade::kModeOff ||
                g_game.target == nullptr || g_game.edit == nullptr) {
                deactivate_game();
                InterlockedExchange(&state->mode, inject_arcade::kModeOff);
            } else {
                activate_game(desired_mode);
            }
        }

        if (!g_game.active) {
            Sleep(8);
            last_tick = now_seconds();
            continue;
        }

        if (g_game.edit == nullptr || !IsWindow(g_game.edit)) {
            deactivate_game();
            continue;
        }

        const bool was_paused = g_game.paused;
        g_game.paused = desired_paused != 0;
        bool need_render = was_paused != g_game.paused;
        if (restart != 0) {
            if (mapped_shared) InterlockedExchange(&state->restart_requested, 0);
            InterlockedExchange(&state->paused, 0);
            reset_game(g_game.mode);
            need_render = true;
        }
        while (g_game.pending_count > 0) {
            const int dir = g_game.pending[0];
            for (int i = 1; i < g_game.pending_count; ++i) g_game.pending[i - 1] = g_game.pending[i];
            --g_game.pending_count;
            if (g_game.mode == inject_arcade::kModeSnake) {
                g_game.snake_pending_dir = dir;
            } else if (g_game.mode == inject_arcade::kMode2048 && !g_game.paused && !g_game.game_over) {
                bool moved = false;
                grid_move(dir, moved);
                if (moved || g_game.game_over) need_render = true;
            }
        }

        const double tick = now_seconds();
        float dt = static_cast<float>(tick - last_tick);
        last_tick = tick;
        dt = std::clamp(dt, 0.0f, 0.1f);
        const bool foreground = target_is_foreground(g_game.target);
        if (g_game.mode == inject_arcade::kModeSnake && foreground && !g_game.paused &&
            !g_game.game_over) {
            g_game.move_accum += dt;
            while (g_game.move_accum >= g_game.snake_step) {
                g_game.move_accum -= g_game.snake_step;
                apply_snake_move();
                need_render = true;
                if (g_game.game_over) break;
            }
        }
        if (need_render) render_if_active();
        Sleep(4);
    }

    deactivate_game();
    if (mapped_shared) InterlockedExchange(&state->payload_ready, 0);
    g_state = nullptr;
    g_timer_period = nullptr;
    if (view != nullptr) UnmapViewOfFile(view);
    if (mapping != nullptr) CloseHandle(mapping);
    if (instance_mutex != nullptr) {
        ReleaseMutex(instance_mutex);
        CloseHandle(instance_mutex);
    }
    return true;
}

DWORD WINAPI payload_thread(LPVOID)
{
    const HMODULE module = g_module;
    run_payload(module);
    FreeLibraryAndExitThread(module, 0);
    return 0;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
        HANDLE thread = CreateThread(nullptr, 0, payload_thread, nullptr, 0, nullptr);
        if (thread != nullptr) CloseHandle(thread);
    }
    return TRUE;
}
