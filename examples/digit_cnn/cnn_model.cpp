#include "cnn_model.hpp"

#include "platform/asset_path.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xdigit
{
namespace
{
constexpr float kMean = 0.1307f;
constexpr float kStd = 0.3081f;
constexpr std::size_t oW1 = 0;
constexpr std::size_t oB1 = oW1 + 8 * 9;
constexpr std::size_t oW2 = oB1 + 8;
constexpr std::size_t oB2 = oW2 + 16 * 8 * 9;
constexpr std::size_t oW3 = oB2 + 16;
constexpr std::size_t oB3 = oW3 + 32 * 784;
constexpr std::size_t oW4 = oB3 + 32;
constexpr std::size_t oB4 = oW4 + 10 * 32;

std::uint32_t read_u32_le(const char* p)
{
    const auto* u = reinterpret_cast<const unsigned char*>(p);
    return static_cast<std::uint32_t>(u[0]) | (static_cast<std::uint32_t>(u[1]) << 8) |
           (static_cast<std::uint32_t>(u[2]) << 16) | (static_cast<std::uint32_t>(u[3]) << 24);
}

float relu(float x) { return x > 0.0f ? x : 0.0f; }
} // namespace

bool CnnModel::load(const std::string& relative, std::string& error)
{
    std::vector<char> bytes;
    if (!xel::backend::read_asset(relative, bytes)) {
        error = "cannot read " + relative;
        loaded_ = false;
        return false;
    }
    if (bytes.size() != 16 + static_cast<std::size_t>(kParamCount) * sizeof(float) ||
        std::memcmp(bytes.data(), "CSCNN1", 6) != 0) {
        error = "invalid model file " + relative;
        loaded_ = false;
        return false;
    }
    const std::uint32_t version = read_u32_le(bytes.data() + 8);
    const std::uint32_t count = read_u32_le(bytes.data() + 12);
    if (version != 1 || count != static_cast<std::uint32_t>(kParamCount)) {
        error = "unsupported model file " + relative;
        loaded_ = false;
        return false;
    }
    params_.resize(kParamCount);
    std::memcpy(params_.data(), bytes.data() + 16, params_.size() * sizeof(float));
    source_ = relative;
    loaded_ = true;
    error.clear();
    return true;
}

CnnOutput CnnModel::infer(const std::array<float, kPixelCount>& raw_01) const
{
    CnnOutput out;
    if (!loaded_) return out;

    std::array<float, kPixelCount> input{};
    for (int i = 0; i < kPixelCount; ++i) input[i] = (raw_01[i] - kMean) / kStd;

    const float* w1 = params_.data() + oW1;
    const float* b1 = params_.data() + oB1;
    std::array<float, kConv1Out * 28 * 28> conv1{};
    for (int co = 0; co < kConv1Out; ++co) {
        for (int y = 0; y < 28; ++y) {
            for (int x = 0; x < 28; ++x) {
                float sum = b1[co];
                for (int ky = 0; ky < 3; ++ky) {
                    const int iy = y + ky - 1;
                    if (iy < 0 || iy >= 28) continue;
                    for (int kx = 0; kx < 3; ++kx) {
                        const int ix = x + kx - 1;
                        if (ix < 0 || ix >= 28) continue;
                        sum += w1[co * 9 + ky * 3 + kx] * input[iy * 28 + ix];
                    }
                }
                conv1[(co * 28 + y) * 28 + x] = relu(sum);
            }
        }
    }
    std::array<float, kConv1Out * 14 * 14> pool1{};
    for (int co = 0; co < kConv1Out; ++co) {
        for (int py = 0; py < 14; ++py) {
            for (int px = 0; px < 14; ++px) {
                float best = 0.0f;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const float v = conv1[(co * 28 + py * 2 + dy) * 28 + px * 2 + dx];
                        if (dy == 0 && dx == 0) best = v;
                        else best = std::max(best, v);
                    }
                }
                pool1[(co * 14 + py) * 14 + px] = best;
            }
        }
    }

    const float* w2 = params_.data() + oW2;
    const float* b2 = params_.data() + oB2;
    std::array<float, kConv2Out * 14 * 14> conv2{};
    for (int co = 0; co < kConv2Out; ++co) {
        for (int y = 0; y < 14; ++y) {
            for (int x = 0; x < 14; ++x) {
                float sum = b2[co];
                for (int ci = 0; ci < kConv1Out; ++ci) {
                    for (int ky = 0; ky < 3; ++ky) {
                        const int iy = y + ky - 1;
                        if (iy < 0 || iy >= 14) continue;
                        for (int kx = 0; kx < 3; ++kx) {
                            const int ix = x + kx - 1;
                            if (ix < 0 || ix >= 14) continue;
                            const int widx = ((co * kConv1Out + ci) * 3 + ky) * 3 + kx;
                            sum += w2[widx] * pool1[(ci * 14 + iy) * 14 + ix];
                        }
                    }
                }
                conv2[(co * 14 + y) * 14 + x] = relu(sum);
            }
        }
    }
    std::array<float, kPool2Count> pool2{};
    for (int co = 0; co < kConv2Out; ++co) {
        for (int py = 0; py < 7; ++py) {
            for (int px = 0; px < 7; ++px) {
                float best = 0.0f;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const float v = conv2[(co * 14 + py * 2 + dy) * 14 + px * 2 + dx];
                        if (dy == 0 && dx == 0) best = v;
                        else best = std::max(best, v);
                    }
                }
                pool2[(co * 7 + py) * 7 + px] = best;
            }
        }
    }

    const float* w3 = params_.data() + oW3;
    const float* b3 = params_.data() + oB3;
    std::array<float, kHidden> hidden{};
    for (int j = 0; j < kHidden; ++j) {
        float sum = b3[j];
        for (int i = 0; i < kPool2Count; ++i) sum += w3[j * kPool2Count + i] * pool2[i];
        hidden[j] = relu(sum);
    }
    const float* w4 = params_.data() + oW4;
    const float* b4 = params_.data() + oB4;
    std::array<float, kClasses> logits{};
    float max_logit = -1.0e30f;
    for (int k = 0; k < kClasses; ++k) {
        float sum = b4[k];
        for (int j = 0; j < kHidden; ++j) sum += w4[k * kHidden + j] * hidden[j];
        logits[k] = sum;
        max_logit = std::max(max_logit, sum);
    }
    float total = 0.0f;
    for (int k = 0; k < kClasses; ++k) {
        out.probabilities[k] = std::exp(logits[k] - max_logit);
        total += out.probabilities[k];
    }
    for (int k = 0; k < kClasses; ++k) out.probabilities[k] /= total;
    out.digit = 0;
    for (int k = 1; k < kClasses; ++k) {
        if (out.probabilities[k] > out.probabilities[out.digit]) out.digit = k;
    }
    out.confidence = out.probabilities[out.digit];
    for (int i = 0; i < kPool1Count; ++i) out.pool1[i] = pool1[i];
    for (int co = 0; co < kConv2Out; ++co) {
        for (int i = 0; i < kPool2Size * kPool2Size; ++i) {
            out.pool2[co * kPool2Size * kPool2Size + i] = pool2[co * kPool2Size * kPool2Size + i];
        }
    }
    out.valid = true;
    return out;
}

bool CnnModel::load_samples(const std::string& relative, std::vector<DigitSample>& out,
                            std::string& error)
{
    std::vector<char> bytes;
    if (!xel::backend::read_asset(relative, bytes)) {
        error = "cannot read " + relative;
        return false;
    }
    if (bytes.size() < 16 || std::memcmp(bytes.data(), "CSSMP1", 6) != 0) {
        error = "invalid samples file " + relative;
        return false;
    }
    const std::uint32_t version = read_u32_le(bytes.data() + 8);
    const std::uint32_t count = read_u32_le(bytes.data() + 12);
    const std::size_t stride = 1 + kPixelCount;
    if (version != 1 || count == 0 || bytes.size() != 16 + static_cast<std::size_t>(count) * stride) {
        error = "unsupported samples file " + relative;
        return false;
    }
    out.clear();
    out.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const char* p = bytes.data() + 16 + static_cast<std::size_t>(i) * stride;
        DigitSample sample;
        sample.label = static_cast<unsigned char>(p[0]);
        std::memcpy(sample.pixels.data(), p + 1, kPixelCount);
        out.push_back(sample);
    }
    error.clear();
    return true;
}
} // namespace xdigit
