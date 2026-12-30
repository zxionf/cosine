#pragma once

#include <glm/glm.hpp>

#include <cstdio>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <cstddef>

namespace gdemo
{
inline const glm::vec4 kInk{0.88f, 0.90f, 0.94f, 1.0f};
inline const glm::vec4 kMuted{0.58f, 0.62f, 0.70f, 1.0f};
inline const glm::vec4 kPanel{0.14f, 0.15f, 0.19f, 1.0f};
inline const glm::vec4 kBlue{0.36f, 0.62f, 1.00f, 1.00f};
inline const glm::vec4 kGreen{0.36f, 0.84f, 0.58f, 1.00f};
inline const glm::vec4 kOrange{1.00f, 0.62f, 0.30f, 1.00f};
inline const glm::vec4 kPink{0.95f, 0.40f, 0.66f, 1.00f};
inline const glm::vec4 kViolet{0.62f, 0.48f, 1.00f, 1.00f};
inline const glm::vec4 kCyan{0.32f, 0.82f, 0.86f, 1.00f};
inline const glm::vec4 kYellow{0.98f, 0.84f, 0.36f, 1.00f};
inline const glm::vec4 kDarkInk{0.05f, 0.06f, 0.08f, 0.92f};

inline const glm::vec4 kPalette[7] = {kBlue, kGreen, kOrange, kPink, kViolet, kCyan, kYellow};
inline const char* const kPaletteNames[7] = {"blue", "green", "orange", "pink",
                                            "violet", "cyan", "yellow"};

// 每页自用的不透明底板色（避免网格线穿过内容被误读）
inline const glm::vec4 kBackdrop{0.10f, 0.11f, 0.14f, 1.0f};

inline std::string label(const char* prefix, float value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s %.1f", prefix, static_cast<double>(value));
    return buffer;
}

inline std::string count_label(const char* prefix, int value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s %d", prefix, value);
    return buffer;
}

inline std::string format_bytes(uint64_t bytes)
{
    char buffer[32];
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buffer, sizeof(buffer), "%.1f MB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        std::snprintf(buffer, sizeof(buffer), "%llu KB",
                      static_cast<unsigned long long>(bytes / 1024ull));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buffer;
}

inline std::string format_ratio(float value)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(value));
    return buffer;
}

// 在 [0, 1] 上均匀采样 count + 1 个点
inline std::vector<glm::vec2> sample(int count, const std::function<glm::vec2(float)>& curve)
{
    std::vector<glm::vec2> points;
    points.reserve(static_cast<std::size_t>(count) + 1);
    for (int i = 0; i <= count; ++i) {
        points.push_back(curve(static_cast<float>(i) / static_cast<float>(count)));
    }
    return points;
}

inline glm::vec2 quadratic(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, float t)
{
    const float u = 1.0f - t;
    return u * u * p0 + 2.0f * u * t * p1 + t * t * p2;
}

inline glm::vec2 cubic(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float t)
{
    const float u = 1.0f - t;
    const float uu = u * u;
    const float tt = t * t;
    return uu * u * p0 + 3.0f * uu * t * p1 + 3.0f * u * tt * p2 + tt * t * p3;
}
} // namespace gdemo
