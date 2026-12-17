// digit_cnn 训练工具：纯 C++20 读 MNIST IDX 训练同构网络并导出权重
// 用法：cnn_train [data_dir] [output_bin] [epochs] [train_limit]

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr int kConv1Out = 8;
constexpr int kConv2Out = 16;
constexpr int kHidden = 32;
constexpr int kClasses = 10;
constexpr int kImage = 28;
constexpr float kMean = 0.1307f;
constexpr float kStd = 0.3081f;

constexpr std::size_t kW1 = kConv1Out * 1 * 9;
constexpr std::size_t kB1 = kConv1Out;
constexpr std::size_t kW2 = kConv2Out * kConv1Out * 9;
constexpr std::size_t kB2 = kConv2Out;
constexpr std::size_t kW3 = kHidden * 784;
constexpr std::size_t kB3 = kHidden;
constexpr std::size_t kW4 = kClasses * kHidden;
constexpr std::size_t kB4 = kClasses;
constexpr std::size_t kTotal = kW1 + kB1 + kW2 + kB2 + kW3 + kB3 + kW4 + kB4;

struct Dataset
{
    std::vector<std::uint8_t> images;
    std::vector<std::uint8_t> labels;
    int count = 0;
};

std::uint32_t read_u32_be(const std::uint8_t* p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

bool load_dataset(const std::filesystem::path& dir, const std::string& image_name,
                  const std::string& label_name, Dataset& out)
{
    std::ifstream images(dir / image_name, std::ios::binary);
    std::ifstream labels(dir / label_name, std::ios::binary);
    if (!images || !labels) {
        std::fprintf(stderr, "missing dataset file in %s\n", dir.string().c_str());
        return false;
    }
    std::vector<std::uint8_t> image_bytes((std::istreambuf_iterator<char>(images)), {});
    std::vector<std::uint8_t> label_bytes((std::istreambuf_iterator<char>(labels)), {});
    if (image_bytes.size() < 16 || label_bytes.size() < 8) return false;
    if (read_u32_be(image_bytes.data()) != 0x00000803u) return false;
    if (read_u32_be(label_bytes.data()) != 0x00000801u) return false;
    const int count = static_cast<int>(read_u32_be(image_bytes.data() + 4));
    const int rows = static_cast<int>(read_u32_be(image_bytes.data() + 8));
    const int cols = static_cast<int>(read_u32_be(image_bytes.data() + 12));
    if (count <= 0 || rows != kImage || cols != kImage) return false;
    const std::size_t expected = 16 + static_cast<std::size_t>(count) * kImage * kImage;
    if (image_bytes.size() < expected) return false;
    if (label_bytes.size() < 8 + static_cast<std::size_t>(count)) return false;
    out.images.assign(image_bytes.begin() + 16, image_bytes.begin() + expected);
    out.labels.assign(label_bytes.begin() + 8, label_bytes.begin() + 8 + count);
    out.count = count;
    return true;
}

struct Trainer
{
    std::vector<float> params;
    std::vector<float> grads;

    // 单样本缓冲
    std::array<float, kConv1Out * 28 * 28> conv1{};
    std::array<float, kConv1Out * 14 * 14> pool1{};
    std::array<std::uint16_t, kConv1Out * 14 * 14> arg1{};
    std::array<float, kConv2Out * 14 * 14> conv2{};
    std::array<float, kConv2Out * 7 * 7> pool2{};
    std::array<std::uint16_t, kConv2Out * 7 * 7> arg2{};
    std::array<float, kHidden> hidden{};
    std::array<float, kClasses> logits{};
    std::array<float, kClasses> probs{};

    // 反向传播缓冲
    std::array<float, kConv1Out * 28 * 28> dconv1{};
    std::array<float, kConv1Out * 14 * 14> dpool1{};
    std::array<float, kConv2Out * 14 * 14> dconv2{};
    std::array<float, kConv2Out * 7 * 7> dpool2{};
    std::array<float, kHidden> dhidden{};
    std::array<float, kHidden> pre1{};
    std::array<float, kClasses> dlogits{};

    void init(std::uint32_t seed)
    {
        params.assign(kTotal, 0.0f);
        grads.assign(kTotal, 0.0f);
        std::mt19937 rng(seed);
        auto normal = [&](std::size_t offset, std::size_t count, float scale) {
            std::normal_distribution<float> dist(0.0f, 1.0f);
            for (std::size_t i = 0; i < count; ++i) params[offset + i] = dist(rng) * scale;
        };
        std::size_t off = 0;
        normal(off, kW1, std::sqrt(2.0f / 9.0f)); off += kW1;
        off += kB1;
        normal(off, kW2, std::sqrt(2.0f / 72.0f)); off += kW2;
        off += kB2;
        normal(off, kW3, std::sqrt(2.0f / 784.0f)); off += kW3;
        off += kB3;
        normal(off, kW4, std::sqrt(2.0f / static_cast<float>(kHidden))); off += kW4;
        off += kB4;
        (void)off;
    }

    static constexpr std::size_t oW1 = 0;
    static constexpr std::size_t oB1 = oW1 + kW1;
    static constexpr std::size_t oW2 = oB1 + kB1;
    static constexpr std::size_t oB2 = oW2 + kW2;
    static constexpr std::size_t oW3 = oB2 + kB2;
    static constexpr std::size_t oB3 = oW3 + kW3;
    static constexpr std::size_t oW4 = oB3 + kB3;
    static constexpr std::size_t oB4 = oW4 + kW4;

    static float relu(float x) { return x > 0.0f ? x : 0.0f; }

    void forward(const float* input)
    {
        const float* w1 = params.data() + oW1;
        const float* b1 = params.data() + oB1;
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
                            sum += w1[(co * 9) + ky * 3 + kx] * input[iy * 28 + ix];
                        }
                    }
                    conv1[(co * 28 + y) * 28 + x] = relu(sum);
                }
            }
        }
        for (int co = 0; co < kConv1Out; ++co) {
            for (int py = 0; py < 14; ++py) {
                for (int px = 0; px < 14; ++px) {
                    float best = -1.0f;
                    int best_index = 0;
                    for (int dy = 0; dy < 2; ++dy) {
                        for (int dx = 0; dx < 2; ++dx) {
                            const int idx = (co * 28 + py * 2 + dy) * 28 + px * 2 + dx;
                            const float v = conv1[idx];
                            if (v > best) {
                                best = v;
                                best_index = idx;
                            }
                        }
                    }
                    const int pidx = (co * 14 + py) * 14 + px;
                    pool1[pidx] = best;
                    arg1[pidx] = static_cast<std::uint16_t>(best_index);
                }
            }
        }

        const float* w2 = params.data() + oW2;
        const float* b2 = params.data() + oB2;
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
        for (int co = 0; co < kConv2Out; ++co) {
            for (int py = 0; py < 7; ++py) {
                for (int px = 0; px < 7; ++px) {
                    float best = -1.0f;
                    int best_index = 0;
                    for (int dy = 0; dy < 2; ++dy) {
                        for (int dx = 0; dx < 2; ++dx) {
                            const int idx = (co * 14 + py * 2 + dy) * 14 + px * 2 + dx;
                            const float v = conv2[idx];
                            if (v > best) {
                                best = v;
                                best_index = idx;
                            }
                        }
                    }
                    const int pidx = (co * 7 + py) * 7 + px;
                    pool2[pidx] = best;
                    arg2[pidx] = static_cast<std::uint16_t>(best_index);
                }
            }
        }

        const float* w3 = params.data() + oW3;
        const float* b3 = params.data() + oB3;
        for (int j = 0; j < kHidden; ++j) {
            float sum = b3[j];
            for (int i = 0; i < 784; ++i) sum += w3[j * 784 + i] * pool2[i];
            pre1[j] = sum;
            hidden[j] = relu(sum);
        }
        const float* w4 = params.data() + oW4;
        const float* b4 = params.data() + oB4;
        float max_logit = -1.0e30f;
        for (int k = 0; k < kClasses; ++k) {
            float sum = b4[k];
            for (int j = 0; j < kHidden; ++j) sum += w4[k * kHidden + j] * hidden[j];
            logits[k] = sum;
            max_logit = std::max(max_logit, sum);
        }
        float total = 0.0f;
        for (int k = 0; k < kClasses; ++k) {
            probs[k] = std::exp(logits[k] - max_logit);
            total += probs[k];
        }
        for (int k = 0; k < kClasses; ++k) probs[k] /= total;
    }

    void backward(const float* input, int label, float* g)
    {
        const float* w2 = params.data() + oW2;
        const float* w3 = params.data() + oW3;
        const float* w4 = params.data() + oW4;
        float* gw1 = g + oW1;
        float* gb1 = g + oB1;
        float* gw2 = g + oW2;
        float* gb2 = g + oB2;
        float* gw3 = g + oW3;
        float* gb3 = g + oB3;
        float* gw4 = g + oW4;
        float* gb4 = g + oB4;

        for (int k = 0; k < kClasses; ++k) dlogits[k] = probs[k] - (k == label ? 1.0f : 0.0f);
        for (int k = 0; k < kClasses; ++k) {
            gb4[k] += dlogits[k];
            for (int j = 0; j < kHidden; ++j) gw4[k * kHidden + j] += dlogits[k] * hidden[j];
        }
        std::array<float, kHidden> dpre1{};
        for (int j = 0; j < kHidden; ++j) {
            float sum = 0.0f;
            for (int k = 0; k < kClasses; ++k) sum += dlogits[k] * w4[k * kHidden + j];
            dpre1[j] = pre1[j] > 0.0f ? sum : 0.0f;
            gb3[j] += dpre1[j];
            for (int i = 0; i < 784; ++i) {
                gw3[j * 784 + i] += dpre1[j] * pool2[i];
            }
        }
        dpool2.fill(0.0f);
        for (int i = 0; i < 784; ++i) {
            float sum = 0.0f;
            for (int j = 0; j < kHidden; ++j) sum += dpre1[j] * w3[j * 784 + i];
            dpool2[i] = sum;
        }
        dconv2.fill(0.0f);
        for (int i = 0; i < kConv2Out * 7 * 7; ++i) {
            const int idx = arg2[i];
            dconv2[idx] += dpool2[i];
        }
        dpool1.fill(0.0f);
        for (int co = 0; co < kConv2Out; ++co) {
            for (int y = 0; y < 14; ++y) {
                for (int x = 0; x < 14; ++x) {
                    const int idx = (co * 14 + y) * 14 + x;
                    if (conv2[idx] <= 0.0f) continue;
                    const float d = dconv2[idx];
                    if (d == 0.0f) continue;
                    gb2[co] += d;
                    for (int ci = 0; ci < kConv1Out; ++ci) {
                        for (int ky = 0; ky < 3; ++ky) {
                            const int iy = y + ky - 1;
                            if (iy < 0 || iy >= 14) continue;
                            for (int kx = 0; kx < 3; ++kx) {
                                const int ix = x + kx - 1;
                                if (ix < 0 || ix >= 14) continue;
                                const int widx = ((co * kConv1Out + ci) * 3 + ky) * 3 + kx;
                                const int pidx = (ci * 14 + iy) * 14 + ix;
                                gw2[widx] += d * pool1[pidx];
                                dpool1[pidx] += d * w2[widx];
                            }
                        }
                    }
                }
            }
        }
        dconv1.fill(0.0f);
        for (int i = 0; i < kConv1Out * 14 * 14; ++i) {
            const int idx = arg1[i];
            dconv1[idx] += dpool1[i];
        }
        for (int co = 0; co < kConv1Out; ++co) {
            for (int y = 0; y < 28; ++y) {
                for (int x = 0; x < 28; ++x) {
                    const int idx = (co * 28 + y) * 28 + x;
                    if (conv1[idx] <= 0.0f) continue;
                    const float d = dconv1[idx];
                    if (d == 0.0f) continue;
                    gb1[co] += d;
                    for (int ky = 0; ky < 3; ++ky) {
                        const int iy = y + ky - 1;
                        if (iy < 0 || iy >= 28) continue;
                        for (int kx = 0; kx < 3; ++kx) {
                            const int ix = x + kx - 1;
                            if (ix < 0 || ix >= 28) continue;
                            gw1[(co * 9) + ky * 3 + kx] += d * input[iy * 28 + ix];
                        }
                    }
                }
            }
        }
    }

    int predict(const float* input)
    {
        forward(input);
        int best = 0;
        for (int k = 1; k < kClasses; ++k) {
            if (probs[k] > probs[best]) best = k;
        }
        return best;
    }
};

void normalize_image(const std::uint8_t* src, float* dst)
{
    for (int i = 0; i < 28 * 28; ++i) {
        dst[i] = (static_cast<float>(src[i]) / 255.0f - kMean) / kStd;
    }
}

bool write_samples(const std::filesystem::path& path, const Dataset& test)
{
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const char magic[8] = {'C', 'S', 'S', 'M', 'P', '1', '\0', '\0'};
    out.write(magic, 8);
    const std::uint32_t version = 1;
    const std::uint32_t count = 10;
    out.write(reinterpret_cast<const char*>(&version), sizeof(version));
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));
    for (int label = 0; label < 10; ++label) {
        int found = -1;
        for (int i = 0; i < test.count; ++i) {
            if (test.labels[static_cast<std::size_t>(i)] == label) {
                found = i;
                break;
            }
        }
        if (found < 0) return false;
        const std::uint8_t byte = static_cast<std::uint8_t>(label);
        out.write(reinterpret_cast<const char*>(&byte), 1);
        out.write(reinterpret_cast<const char*>(test.images.data() +
                                                 static_cast<std::size_t>(found) * 784),
                  784);
    }
    return static_cast<bool>(out);
}

bool write_model(const std::filesystem::path& path, const std::vector<float>& params)
{
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const char magic[8] = {'C', 'S', 'C', 'N', 'N', '1', '\0', '\0'};
    out.write(magic, 8);
    const std::uint32_t version = 1;
    const std::uint32_t count = static_cast<std::uint32_t>(params.size());
    out.write(reinterpret_cast<const char*>(&version), sizeof(version));
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));
    out.write(reinterpret_cast<const char*>(params.data()),
              static_cast<std::streamsize>(params.size() * sizeof(float)));
    return static_cast<bool>(out);
}
} // namespace

int main(int argc, char** argv)
{
    std::filesystem::path data_dir = argc > 1 ? argv[1] : "build/_mnist";
    std::filesystem::path output = argc > 2 ? argv[2] : "assets/cnn/mnist_cnn.bin";
    const int epochs = argc > 3 ? std::atoi(argv[3]) : 4;
    int train_limit = argc > 4 ? std::atoi(argv[4]) : 60000;

    Dataset train;
    Dataset test;
    if (!load_dataset(data_dir, "train-images-idx3-ubyte", "train-labels-idx1-ubyte", train) ||
        !load_dataset(data_dir, "t10k-images-idx3-ubyte", "t10k-labels-idx1-ubyte", test)) {
        std::fprintf(stderr, "failed to load MNIST from %s\n", data_dir.string().c_str());
        return 1;
    }
    train_limit = std::clamp(train_limit, 1, train.count);
    std::printf("train %d (limit %d)  test %d  params %zu  total bytes %zu\n", train.count,
                train_limit, test.count, kTotal, kTotal * sizeof(float) + 16);

    Trainer trainer;
    trainer.init(1234);
    std::vector<int> order(static_cast<std::size_t>(train_limit));
    for (int i = 0; i < train_limit; ++i) order[i] = i;
    std::mt19937 rng(5678);
    std::vector<float> adam_m(kTotal, 0.0f);
    std::vector<float> adam_v(kTotal, 0.0f);
    std::array<float, 784> input{};
    constexpr int kBatch = 16;
    const float lr = 0.0012f;
    const float beta1 = 0.9f;
    const float beta2 = 0.999f;
    const float eps = 1.0e-8f;
    long long step = 0;

    for (int epoch = 1; epoch <= epochs; ++epoch) {
        std::shuffle(order.begin(), order.end(), rng);
        const float epoch_lr = lr * (epoch <= 4 ? 1.0f : (epoch <= 8 ? 0.5f : 0.25f));
        int batch_count = 0;
        std::fill(trainer.grads.begin(), trainer.grads.end(), 0.0f);
        for (int pos = 0; pos < train_limit; ++pos) {
            const int index = order[pos];
            const std::uint8_t* src =
                train.images.data() + static_cast<std::size_t>(index) * 28 * 28;
            normalize_image(src, input.data());
            trainer.forward(input.data());
            trainer.backward(input.data(), train.labels[index], trainer.grads.data());
            ++batch_count;
            if (batch_count < kBatch && pos + 1 < train_limit) continue;

            ++step;
            const float scale = 1.0f / static_cast<float>(batch_count);
            const float b1c = 1.0f - std::pow(beta1, static_cast<float>(step));
            const float b2c = 1.0f - std::pow(beta2, static_cast<float>(step));
            for (std::size_t i = 0; i < kTotal; ++i) {
                const float g = trainer.grads[i] * scale;
                adam_m[i] = beta1 * adam_m[i] + (1.0f - beta1) * g;
                adam_v[i] = beta2 * adam_v[i] + (1.0f - beta2) * g * g;
                const float m_hat = adam_m[i] / b1c;
                const float v_hat = adam_v[i] / b2c;
                trainer.params[i] -= epoch_lr * m_hat / (std::sqrt(v_hat) + eps);
            }
            std::fill(trainer.grads.begin(), trainer.grads.end(), 0.0f);
            batch_count = 0;
        }

        int correct = 0;
        for (int i = 0; i < test.count; ++i) {
            const std::uint8_t* src =
                test.images.data() + static_cast<std::size_t>(i) * 28 * 28;
            normalize_image(src, input.data());
            if (trainer.predict(input.data()) == test.labels[i]) ++correct;
        }
        std::printf("epoch %d/%d  test accuracy %.2f%% (%d/%d)\n", epoch, epochs,
                    100.0 * static_cast<double>(correct) / static_cast<double>(test.count), correct,
                    test.count);
        std::fflush(stdout);
    }

    int correct = 0;
    for (int i = 0; i < test.count; ++i) {
        normalize_image(test.images.data() + static_cast<std::size_t>(i) * 28 * 28, input.data());
        if (trainer.predict(input.data()) == test.labels[i]) ++correct;
    }
    if (!write_model(output, trainer.params)) {
        std::fprintf(stderr, "failed to write %s\n", output.string().c_str());
        return 1;
    }
    const std::filesystem::path samples_path = output.parent_path() / "digit_samples.bin";
    if (!write_samples(samples_path, test)) {
        std::fprintf(stderr, "failed to write %s\n", samples_path.string().c_str());
        return 1;
    }
    std::printf("wrote %s  accuracy %.2f%%  samples %s\n", output.string().c_str(),
                100.0 * static_cast<double>(correct) / static_cast<double>(test.count),
                samples_path.string().c_str());
    return 0;
}
