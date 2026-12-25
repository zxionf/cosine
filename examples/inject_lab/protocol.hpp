#ifndef COSINE_INJECT_LAB_PROTOCOL_HPP
#define COSINE_INJECT_LAB_PROTOCOL_HPP

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <cstdint>

namespace inject_lab
{
constexpr std::uint32_t kMagic = 0x43494C31u; // CIL1
constexpr std::uint32_t kVersion = 1;
constexpr const wchar_t* kSharedMemoryName = L"Local\\CosineInjectLabState_v1";
constexpr const wchar_t* kOverlayClass = L"CosineInjectLabOverlay_v1";
constexpr const wchar_t* kOverlayTitle = L"CosineInjectLabOverlay";

enum EffectMode : LONG
{
    kModeOff = 0,
    kModeDodge = 1,
    kModeQuake = 2,
    kModeJelly = 3,
    kModeRainbow = 4,
};

struct SharedState
{
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    volatile LONG mode = kModeDodge;
    volatile LONG overlay_visible = 1;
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
        case kModeDodge:
            return L"dodge";
        case kModeQuake:
            return L"quake";
        case kModeJelly:
            return L"jelly";
        case kModeRainbow:
            return L"rainbow";
        default:
            return L"unknown";
    }
}
}

#endif
