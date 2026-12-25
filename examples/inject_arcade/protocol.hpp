#ifndef COSINE_INJECT_ARCADE_PROTOCOL_HPP
#define COSINE_INJECT_ARCADE_PROTOCOL_HPP

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <cstdint>

namespace inject_arcade
{
constexpr std::uint32_t kMagic = 0x41524331u; // ARC1
constexpr std::uint32_t kVersion = 1;
constexpr const wchar_t* kSharedMemoryName = L"Local\\CosineInjectArcadeState_v1";

enum GameMode : LONG
{
    kModeOff = 0,
    kModeSnake = 1,
    kMode2048 = 2,
};

struct SharedState
{
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    volatile LONG mode = kModeOff;
    volatile LONG paused = 0;
    volatile LONG restart_requested = 0;
    volatile LONG eject_requested = 0;
    volatile LONG payload_ready = 0;
    DWORD controller_pid = 0;
    DWORD target_pid = 0;
};

inline const wchar_t* mode_name(LONG mode)
{
    switch (mode) {
        case kModeOff:
            return L"off";
        case kModeSnake:
            return L"snake";
        case kMode2048:
            return L"2048";
        default:
            return L"unknown";
    }
}
}

#endif
