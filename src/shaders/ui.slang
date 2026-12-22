struct VSInput {
    float2 inPos;
    float4 inColor;
    float2 inTexCoord;
    // 解析形状：half = 未含圆角的外半尺寸；extra = (radius, thickness)
    float2 inHalf;
    float2 inExtra;
    // 图元种类：0 sprite/text 1 圆角矩形 2 圆角环 3 MTSDF 图集 4 胶囊 5 椭圆 6 圆弧 7 三角形
    uint inKind;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float4 fragColor;
    float2 fragTexCoord;
    float2 fragHalf;
    float2 fragExtra;
    float2 fragWorld;
    nointerpolation uint fragKind;
};

// 相机 UBO（binding 0）只由 scene3d.slang 使用；2D 管线不读它

struct PushConstants
{
    float2 scale;
    float2 translate;
    float time;
    // 1 / pixel_scale：物理像素 → 逻辑像素 只用于 fwidth 退化时的 AA 兜底宽度
    float inv_pixel_scale;
    // 纹理槽序号：索引 textures[] 数组
    uint textureIndex;
    // 最多 4 层嵌套圆角裁剪
    uint clipCount;
    float4 clipRects[4];
    float clipRadii[4];
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    output.pos = float4(input.inPos * pc.scale + pc.translate, 0.0, 1.0);
    output.fragColor = input.inColor;
    output.fragTexCoord = input.inTexCoord;
    output.fragHalf = input.inHalf;
    output.fragExtra = input.inExtra;
    output.fragWorld = input.inPos;
    output.fragKind = input.inKind;
    return output;
}

// 纹理数组：一个描述符集装下所有槽 着色器按 push constant 的槽序号动态索引
// 槽位：0 白  1 字体图集  2 占位棋盘  3.. 用户图片
[[vk::binding(1)]] Sampler2D textures[256];

float4 sample_texture(uint index, float2 uv) {
    return textures[index].Sample(uv);
}

// ── SDF 图元 ──────────────────────────────────────────────────────
//
// 与 CPU 侧 box 几何一一对应：圆角矩形 / 圆角环 / MTSDF 图集
// 覆盖率都按「1 物理像素」过渡：fwidth 给的是每屏幕像素的距离变化
// 顶点已经是逻辑坐标 投影会把逻辑像素放大到物理像素 所以换 DPI 不需要
// 额外参数
//
// 但 fwidth 在部分驱动上会退化为 0（quad 边缘的 helper invocation 被 mask 时）
// 除以 0 会变成硬边 所以兜底一个「半个物理像素」：pc.inv_pixel_scale 把物理像素
// 换算回逻辑像素（= 1 / pixel_scale） 这样高 DPI 下兜底仍是半个物理像素而不是
// 半个逻辑像素 实测：去掉兜底会改变 0.7% 的像素（最大 120 灰阶）

float sd_rounded_box(float2 p, float2 half, float r) {
    float2 q = abs(p) - half + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float4 apply_clip(float4 color, VSOutput v) {
    if (pc.clipCount == 0u) return color;
    float coverage = 1.0;
    for (uint i = 0u; i < pc.clipCount && i < 4u; ++i) {
        const float4 r = pc.clipRects[i];
        const float2 half = r.zw * 0.5;
        const float2 center = r.xy + half;
        const float radius = min(pc.clipRadii[i], min(half.x, half.y));
        const float d = sd_rounded_box(v.fragWorld - center, half, radius);
        const float w = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
        coverage = min(coverage, saturate(0.5 - d / w));
    }
    return color * coverage;
}

// 三通道取中位数（MSDF 重建）；HLSL 没有内置 median
float msdf_median(float3 c) {
    return max(min(c.r, c.g), min(max(c.r, c.g), c.b));
}

// 预乘管线：覆盖率要同时乘进 rgb 与 a 否则半透明边缘会发亮
float4 premultiply_coverage(float4 color, float coverage) {
    return float4(color.rgb * coverage, color.a * coverage);
}

float cross2(float2 a, float2 b) { return a.x * b.y - a.y * b.x; }

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    if (vertIn.fragKind == 0u) {
        float4 color = vertIn.fragColor * sample_texture(pc.textureIndex, vertIn.fragTexCoord);
        return apply_clip(color, vertIn);
    }

    // MTSDF 图集：RGB 是 MSDF（保尖角） A 是真 SDF（像素单位 用于描边/发光）
    if (vertIn.fragKind == 3u) {
        float4 tex = sample_texture(pc.textureIndex, vertIn.fragTexCoord);

        // 填充：三通道取中位数重建距离 0.5 = 边界
        float sd = msdf_median(tex.rgb);
        float w = max(fwidth(sd), 1e-5);
        float coverage = 1.0 - smoothstep(0.5 - w, 0.5 + w, sd);

        // 描边 / 外扩：用 A 通道的真 SDF
        // 烘培时 A = 0.5 + d_px / px_range 所以 (A - 0.5) * px_range 就是
        // 像素单位的带符号距离（负 = 内部） outline_px 直接是目标外扩量
        // 内部用 MSDF（尖角不圆）、外扩用真 SDF（轮廓平滑）——这就是 MTSDF
        float outline_px = vertIn.fragExtra.y;
        if (outline_px > 0.0) {
            float sd_px = (tex.a - 0.5) * vertIn.fragExtra.x;
            float ow = max(fwidth(sd_px), 1e-5);
            float outline = 1.0 - smoothstep(outline_px - ow, outline_px + ow, sd_px);
            coverage = max(coverage, outline);
        }
        return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
    }

    // 解析形状：uv 是局部坐标（像素） half/radius/thickness 来自顶点
    float2 p = vertIn.fragTexCoord;
    if (vertIn.fragKind == 4u) {
        // 胶囊/圆帽线段：fragHalf.x = 线段半长 fragExtra.x = 半径
        const float2 q = abs(p) - float2(vertIn.fragHalf.x, 0.0);
        const float d = length(max(q, 0.0)) - vertIn.fragExtra.x;
        const float width = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
        const float coverage = saturate(0.5 - d / width);
        return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
    }
        if (vertIn.fragKind == 5u) {
        // 椭圆/椭圆环：fragHalf=(rx,ry) fragExtra.y=环厚度(0=实心)
        const float2 p = vertIn.fragTexCoord;
        const float2 r = max(vertIn.fragHalf, float2(0.001, 0.001));
        const float2 pr = p / r;
        const float2 r2 = r * r;
        const float2 pr2 = p / r2;
        const float k0 = length(pr);
        const float k1 = length(pr2);
        float d = k0 * (k0 - 1.0) / max(k1, 1.0e-6);
        const float t = max(vertIn.fragExtra.y, 0.0);
        if (t > 0.0) {
            const float2 ir = max(r - float2(t, t), float2(0.001, 0.001));
            const float2 ipr = p / ir;
            const float2 ir2 = ir * ir;
            const float2 ipr2 = p / ir2;
            const float ik0 = length(ipr);
            const float ik1 = length(ipr2);
            const float di = ik0 * (ik0 - 1.0) / max(ik1, 1.0e-6);
            d = max(d, -di);
        }
        const float width = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
        const float coverage = saturate(0.5 - d / width);
        return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
    }
    if (vertIn.fragKind == 6u) {
        // 圆弧：fragHalf=(半径,厚度) fragExtra=(起始角,终止角)
        const float2 p = vertIn.fragTexCoord;
        const float radius = max(vertIn.fragHalf.x, 0.001);
        const float thickness = max(vertIn.fragHalf.y, 0.0);
        const float len = length(p);
        float d = abs(len - radius) - thickness * 0.5;
        const float a0 = vertIn.fragExtra.x;
        const float span = vertIn.fragExtra.y - a0;
        if (span < 6.283185307179586 - 0.001) {
            const float two_pi = 6.283185307179586;
            float ang = atan2(p.y, p.x);
            float dangle = ang - a0;
            while (dangle < 0.0) dangle += two_pi;
            while (dangle >= two_pi) dangle -= two_pi;
            const float angular = dangle <= span
                                      ? min(dangle, span - dangle) * len
                                      : -min(dangle - span, two_pi - dangle) * len;
            d = max(d, -angular);
        }
        const float width = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
        const float coverage = saturate(0.5 - d / width);
        return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
    }

        if (vertIn.fragKind == 7u) {
        // 三角形 SDF：uv 是相对顶点 A 的局部坐标 half=B-A extra=C-A
        const float2 p = vertIn.fragTexCoord;
        const float2 b = vertIn.fragHalf;
        const float2 c = vertIn.fragExtra;
        const float2 e1v = b;
        const float2 e2v = c - b;
        const float2 e3v = -c;
        float e0 = cross2(e1v, p) / max(length(e1v), 1.0e-5);
        float e1 = cross2(e2v, p - b) / max(length(e2v), 1.0e-5);
        float e2 = cross2(e3v, p - c) / max(length(e3v), 1.0e-5);
        if (cross2(b, c) < 0.0) {
            e0 = -e0;
            e1 = -e1;
            e2 = -e2;
        }
        const float d = -min(e0, min(e1, e2));
        const float width = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
        const float coverage = saturate(0.5 - d / width);
        return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
    }

    float d = sd_rounded_box(p, vertIn.fragHalf, vertIn.fragExtra.x);
    if (vertIn.fragKind == 2u) {
        float thickness = max(vertIn.fragExtra.y, 0.0);
        float2 inner_half = vertIn.fragHalf - thickness;
        float inner_radius = max(vertIn.fragExtra.x - thickness, 0.0);
        float inner = sd_rounded_box(p, inner_half, inner_radius);
        d = max(d, -inner);
    }

    float width = max(fwidth(d), 0.5 * pc.inv_pixel_scale);
    float coverage = saturate(0.5 - d / width);
    return apply_clip(premultiply_coverage(vertIn.fragColor, coverage), vertIn);
}
