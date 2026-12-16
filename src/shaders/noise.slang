// 程序化噪声：屏幕空间一个 quad 上按 uv 算 参数全部走 push constant
//
// push 布局与 graphics::NoisePush 逐字段一致（6 个 vec4 = 96 字节）
// 顶点着色器把逻辑矩形映射到 NDC（和 UI 管线的 scale/translate 同一套）
// 片元着色器：核心噪声（Value / Perlin / Simplex / Worley / 白噪）+ 合成（fBm 等）
//            + 域扭曲 + 对比度 + 显示着色（灰度 / 热力 / 等高线 / 起伏 / RGB）

struct VSInput {
    float3 inPos;
    float3 inNormal;
    float4 inColor;
    float2 inTexCoord;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float2 uv;
};

// 与 graphics::NoisePush 一一对应
struct PushConstants
{
    float4 rect;     // 画布矩形 x y w h（逻辑像素）
    float4 viewport; // 逻辑宽高（xy）
    float4 field;    // scale, lacunarity, gain, warp
    float4 offset;   // offset.xy, contrast, bias
    uint4 flags;     // 0=type 1=compose 2=display 3=octaves
    float4 extra;    // 0=seed 1=time 2=tileable 3=contour spacing
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    float2 t = input.inPos.xy * 0.5 + 0.5;
    float2 logical = pc.rect.xy + t * pc.rect.zw;
    float2 ndc = logical * (2.0 / max(pc.viewport.xy, float2(1.0, 1.0))) - 1.0;
    output.pos = float4(ndc, 0.0, 1.0);
    output.uv = t;
    return output;
}

// ── 哈希：整数位运算 不依赖 sin 的精度 跨驱动更一致 ───────────────
uint hash_u(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint hash2(int2 cell, uint seed) {
    uint a = uint(cell.x) * 1597334677u;
    uint b = uint(cell.y) * 3812015801u;
    return hash_u(a ^ b ^ (seed * 2798796415u) ^ 0x9e3779b9u);
}

float hash_unit(int2 cell, uint seed) {
    return float(hash2(cell, seed) & 0x00ffffffu) / 16777216.0;
}

float2 hash_vec2(int2 cell, uint seed) {
    uint h = hash2(cell, seed);
    return float2(float(h & 0xffffu), float((h >> 16) & 0xffffu)) / 65535.0;
}

float2 hash_gradient(int2 cell, uint seed) {
    float angle = float(hash2(cell, seed) & 0xffffu) * (6.28318530718 / 65536.0);
    return float2(cos(angle), sin(angle));
}

// 平铺：period > 0 时把格点索引折回 [0, period)
int wrap_one(int v, int period) {
    if (period <= 0) return v;
    int m = v % period;
    return m < 0 ? m + period : m;
}

int2 wrap_cell(int2 cell, int period) {
    return int2(wrap_one(cell.x, period), wrap_one(cell.y, period));
}

float2 fade_quintic(float2 f) {
    return f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
}

// ── 核心噪声：全部归一到约 [-1, 1] ──────────────────────────────
float value_noise(float2 p, uint seed, int period) {
    float2 i = floor(p);
    float2 f = p - i;
    int2 c = int2(i);
    float2 u = fade_quintic(f);
    float v00 = hash_unit(wrap_cell(c + int2(0, 0), period), seed) * 2.0 - 1.0;
    float v10 = hash_unit(wrap_cell(c + int2(1, 0), period), seed) * 2.0 - 1.0;
    float v01 = hash_unit(wrap_cell(c + int2(0, 1), period), seed) * 2.0 - 1.0;
    float v11 = hash_unit(wrap_cell(c + int2(1, 1), period), seed) * 2.0 - 1.0;
    float a = lerp(v00, v10, u.x);
    float b = lerp(v01, v11, u.x);
    return lerp(a, b, u.y);
}

float perlin_noise(float2 p, uint seed, int period) {
    float2 i = floor(p);
    float2 f = p - i;
    int2 c = int2(i);
    float2 u = fade_quintic(f);
    float n00 = dot(hash_gradient(wrap_cell(c + int2(0, 0), period), seed), f - float2(0.0, 0.0));
    float n10 = dot(hash_gradient(wrap_cell(c + int2(1, 0), period), seed), f - float2(1.0, 0.0));
    float n01 = dot(hash_gradient(wrap_cell(c + int2(0, 1), period), seed), f - float2(0.0, 1.0));
    float n11 = dot(hash_gradient(wrap_cell(c + int2(1, 1), period), seed), f - float2(1.0, 1.0));
    float a = lerp(n00, n10, u.x);
    float b = lerp(n01, n11, u.x);
    return lerp(a, b, u.y) * 1.41421356;
}

float simplex_noise(float2 p, uint seed, int period) {
    const float F2 = 0.366025403784;
    const float G2 = 0.211324865405;
    float s = (p.x + p.y) * F2;
    float2 i = floor(p + s);
    float2 d0 = p - (i - (i.x + i.y) * G2);
    int2 ii = int2(i);
    int2 step = d0.x > d0.y ? int2(1, 0) : int2(0, 1);
    float2 d1 = d0 - float2(step) + G2;
    float2 d2 = d0 - 1.0 + 2.0 * G2;

    float2 g0 = hash_gradient(wrap_cell(ii, period), seed);
    float2 g1 = hash_gradient(wrap_cell(ii + step, period), seed);
    float2 g2 = hash_gradient(wrap_cell(ii + 1, period), seed);

    float a0 = max(0.5 - dot(d0, d0), 0.0);
    float a1 = max(0.5 - dot(d1, d1), 0.0);
    float a2 = max(0.5 - dot(d2, d2), 0.0);
    float n = a0 * a0 * a0 * a0 * dot(g0, d0)
            + a1 * a1 * a1 * a1 * dot(g1, d1)
            + a2 * a2 * a2 * a2 * dot(g2, d2);
    return saturate(n * 35.0 + 0.5) * 2.0 - 1.0;
}

// 返回 (F1, F2)：到最近/次近特征点的距离
float2 worley_f1f2(float2 p, uint seed, int period) {
    float2 i = floor(p);
    float2 f = p - i;
    int2 cell = int2(i);
    float f1 = 1.0e9;
    float f2 = 1.0e9;
    for (int j = -1; j <= 1; ++j) {
        for (int k = -1; k <= 1; ++k) {
            int2 neighbor = cell + int2(k, j);
            float2 feature = hash_vec2(wrap_cell(neighbor, period), seed);
            float2 diff = float2(k, j) + feature - f;
            float d = length(diff);
            if (d < f1) {
                f2 = f1;
                f1 = d;
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    return float2(f1, f2);
}

float noise_base(uint type, float2 p, uint seed, int period) {
    if (type == 0u) return value_noise(p, seed, period);
    if (type == 1u) return perlin_noise(p, seed, period);
    if (type == 2u) return simplex_noise(p, seed, period);
    if (type == 3u) {
        float f1 = worley_f1f2(p, seed, period).x;
        return 1.0 - 2.0 * saturate(f1);
    }
    if (type == 4u) {
        float2 w = worley_f1f2(p, seed, period);
        return 1.0 - 2.0 * saturate(w.y - w.x);
    }
    return hash_unit(int2(floor(p)), seed) * 2.0 - 1.0;
}

// 域扭曲 + 核心噪声 + 分形合成 + 对比度：返回 [0, 1]
float eval_noise(float2 p, uint type, uint compose, int octaves, float lacunarity, float gain,
                 float warp, float contrast, float bias, uint seed, int period)
{
    // 域扭曲：用另外两个 seed 的噪声推坐标（单位：格）
    if (warp > 0.0) {
        float wx = noise_base(type, p + float2(5.2, 1.3), seed ^ 0x51edu, period);
        float wy = noise_base(type, p + float2(1.7, 9.2), seed ^ 0xa73bu, period);
        p += float2(wx, wy) * warp * 2.0;
    }

    float value = 0.0;
    if (compose == 0u) {
        value = noise_base(type, p, seed, period) * 0.5 + 0.5;
    } else {
        float sum = 0.0;
        float amp = 1.0;
        float freq = 1.0;
        for (int i = 0; i < octaves; ++i) {
            float2 pp = p * freq;
            int layer_period = 0;
            if (period > 0) {
                // 平铺时每层频率取整、周期同步放大 边缘才无缝
                float fi = max(1.0, floor(freq + 0.5));
                pp = p * fi;
                layer_period = period * int(fi);
            }
            float n = noise_base(type, pp, seed + uint(i) * 0x9e3779b9u, layer_period);
            if (compose == 2u) {
                sum += amp * abs(n);
            } else if (compose == 3u) {
                sum += amp * (1.0 - abs(n));
            } else {
                sum += amp * n;
            }
            amp *= gain;
            freq *= lacunarity;
        }
        // 不按 Σamp 归一：高八度是「加细节」而不是把整体反差摊薄
        // sum 范围约 ±Σamp（gain 0.5 时 ±2） 统一乘 0.5 后落到 [0,1]
        if (compose == 1u) value = saturate(sum * 0.5 + 0.5);
        else value = saturate(sum * 0.5);
    }

    return saturate((value - 0.5) * contrast + 0.5 + bias);
}

// 给定噪声值画色带：深蓝 → 蓝 → 青 → 黄 → 白
float3 heat_ramp(float t) {
    float3 c0 = float3(0.02, 0.03, 0.14);
    float3 c1 = float3(0.10, 0.28, 0.80);
    float3 c2 = float3(0.16, 0.80, 0.74);
    float3 c3 = float3(1.00, 0.86, 0.18);
    float3 c4 = float3(1.00, 1.00, 1.00);
    if (t < 0.25) return lerp(c0, c1, t / 0.25);
    if (t < 0.50) return lerp(c1, c2, (t - 0.25) / 0.25);
    if (t < 0.75) return lerp(c2, c3, (t - 0.50) / 0.25);
    return lerp(c3, c4, (t - 0.75) / 0.25);
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    uint type = pc.flags.x;
    uint compose = pc.flags.y;
    uint display = pc.flags.z;
    int octaves = max(int(pc.flags.w), 1);
    float scale = max(pc.field.x, 1.0e-4);
    float lacunarity = pc.field.y;
    float gain = pc.field.z;
    float warp = pc.field.w;
    float contrast = pc.offset.z;
    float bias = pc.offset.w;
    uint seed = uint(max(pc.extra.x, 0.0));
    float time = pc.extra.y;
    int period = pc.extra.z > 0.5 ? max(1, int(floor(scale + 0.5))) : 0;

    float2 p = vertIn.uv * scale + pc.offset.xy + float2(time * 0.35, time * 0.21);
    float v = eval_noise(p, type, compose, octaves, lacunarity, gain, warp, contrast, bias, seed, period);

    float3 col = float3(v, v, v);

    if (display == 1u) {
        col = heat_ramp(v);
    } else if (display == 2u) {
        float stripe = max(pc.extra.w, 1.0);
        float f = v * stripe;
        float d = abs(frac(f - 0.5) - 0.5);
        float w = max(fwidth(f), 1.0e-4);
        float line = saturate(1.0 - d / w);
        float3 base = float3(v, v, v) * 0.42;
        col = lerp(base, float3(1.0, 0.93, 0.72), line);
    } else if (display == 3u) {
        // 起伏：用屏幕空间差分求高度场法线 再打一次方向光
        float eps = max(max(fwidth(p.x), fwidth(p.y)), 1.0e-3);
        float hx = eval_noise(p + float2(eps, 0.0), type, compose, octaves, lacunarity, gain,
                              warp, contrast, bias, seed, period);
        float hy = eval_noise(p + float2(0.0, eps), type, compose, octaves, lacunarity, gain,
                              warp, contrast, bias, seed, period);
        float3 normal = normalize(float3(-(hx - v) / eps, -(hy - v) / eps, 1.0));
        float lit = saturate(dot(normal, normalize(float3(-0.55, -0.65, 0.55))));
        float3 albedo = lerp(float3(0.20, 0.24, 0.32), float3(0.95, 0.90, 0.80), v);
        col = albedo * (0.20 + 0.85 * lit);
    } else if (display == 4u) {
        float r = eval_noise(p, type, compose, octaves, lacunarity, gain, warp, contrast, bias,
                             seed + 101u, period);
        float g = eval_noise(p, type, compose, octaves, lacunarity, gain, warp, contrast, bias,
                             seed + 202u, period);
        float b = eval_noise(p, type, compose, octaves, lacunarity, gain, warp, contrast, bias,
                             seed + 303u, period);
        col = float3(r, g, b);
    }

    return float4(col, 1.0);
}
