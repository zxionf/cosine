#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace xdigit
{
constexpr int kImageSize = 28;
constexpr int kPixelCount = kImageSize * kImageSize;
constexpr int kConv1Out = 8;
constexpr int kConv2Out = 16;
constexpr int kHidden = 32;
constexpr int kClasses = 10;
constexpr int kPool1Size = 14;
constexpr int kPool2Size = 7;
constexpr int kPool1Count = kConv1Out * kPool1Size * kPool1Size;
constexpr int kPool2Count = kConv2Out * kPool2Size * kPool2Size;
constexpr int kParamCount = 80 + 1168 + 25120 + 330;

struct DigitSample
{
    int label = 0;
    std::array<std::uint8_t, kPixelCount> pixels{};
};

struct CnnOutput
{
    bool valid = false;
    int digit = 0;
    float confidence = 0.0f;
    std::array<float, kClasses> probabilities{};
    std::array<float, kPool1Count> pool1{};
    std::array<float, kPool2Count> pool2{};
};

class CnnModel
{
public:
    bool load(const std::string& relative, std::string& error);
    bool loaded() const { return loaded_; }
    std::string source() const { return source_; }

    CnnOutput infer(const std::array<float, kPixelCount>& raw_01) const;

    static bool load_samples(const std::string& relative, std::vector<DigitSample>& out,
                             std::string& error);

private:
    std::vector<float> params_;
    std::string source_;
    bool loaded_ = false;
};
} // namespace xdigit
