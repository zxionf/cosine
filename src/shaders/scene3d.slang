struct VSInput {
    float3 inPos;
    float3 inNormal;
    float4 inColor;
    float2 inTexCoord;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float3 worldPos;
    float3 worldNormal;
    float4 fragColor;
    float2 uv;
};

// 前 96 字节与 graphics::SceneCamera 一一对应
struct CameraUniform {
    float4x4 viewProj;
    float4 cameraPos;
    float4 lightDir;
};
[[vk::binding(0)]] ConstantBuffer<CameraUniform> camera;

// 与 graphics::ScenePush 一一对应
struct PushConstants
{
    float4x4 model;
    float4 tint;
    // x = graphics::ShadeMode  y = 深度窗口近端  z = 深度窗口远端
    float4 debug;
    // x = 纹理槽序号  y = 法线贴图槽序号  z = 环境光  w = 漫反射强度
    float4 texture;
    // x = 法线贴图强度  y = 1 时用错误的 mat3(model) 变换法线（演示对比）
    // z = 光照模型 (LightModel)  w = 高光指数
    float4 shading;
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

// 纹理数组（与 ui.slang 共用同一份描述符集）
[[vk::binding(1)]] Sampler2D textures[256];

// 矩阵用 mul(矩阵, 向量)：GLM 的 column-major 内存 + Slang 默认布局由此得到数学上的 M * v
[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    float4 world = mul(pc.model, float4(input.inPos, 1.0));
    output.pos = mul(camera.viewProj, world);
    output.worldPos = world.xyz;
    // 法线变换 = 逆转置矩阵：对 3x3(model) 的列用叉积（伴随矩阵的列） 归一化后行列式约掉
    // shading.y != 0 退回错误的 mul(mat3(model), n) 仅作演示对比
    float3x3 m = (float3x3)pc.model;
    float3 c0 = mul(m, float3(1.0, 0.0, 0.0));
    float3 c1 = mul(m, float3(0.0, 1.0, 0.0));
    float3 c2 = mul(m, float3(0.0, 0.0, 1.0));
    float3 nCorrect = cross(c1, c2) * input.inNormal.x
                    + cross(c2, c0) * input.inNormal.y
                    + cross(c0, c1) * input.inNormal.z;
    float3 nRaw = pc.shading.y > 0.5 ? mul(m, input.inNormal) : nCorrect;
    output.worldNormal = normalize(nRaw);
    output.fragColor = input.inColor * pc.tint;
    output.uv = input.inTexCoord;
    return output;
}

// 深度色带：蓝 → 青 → 绿 → 黄 → 红
float3 depth_ramp(float t) {
    const float3 c0 = float3(0.10, 0.15, 0.60);
    const float3 c1 = float3(0.10, 0.72, 0.86);
    const float3 c2 = float3(0.36, 0.86, 0.36);
    const float3 c3 = float3(0.98, 0.86, 0.26);
    const float3 c4 = float3(0.95, 0.25, 0.20);
    float s = saturate(t) * 4.0;
    if (s < 1.0) return lerp(c0, c1, s);
    if (s < 2.0) return lerp(c1, c2, s - 1.0);
    if (s < 3.0) return lerp(c2, c3, s - 2.0);
    return lerp(c3, c4, s - 3.0);
}

// uv 棋盘 + 抗锯齿格线 每 1.0 uv 一条暗线方便数格子
float3 uv_debug(float2 uv) {
    float2 cells = uv * 8.0;
    float checker = frac((floor(cells.x) + floor(cells.y)) * 0.5) * 2.0;
    float3 color = lerp(float3(0.22, 0.26, 0.34), float3(0.88, 0.92, 0.98), checker);

    float2 w = max(fwidth(cells), float2(1e-5, 1e-5));
    float2 d = abs(frac(cells - 0.5) - 0.5) / w;
    float line = saturate(1.0 - min(d.x, d.y) / 1.5);
    // 每 1.0 uv（= 8 格）的边界再压一道粗线 用来找接缝
    float2 big = abs(frac(uv - 0.5) - 0.5) * 8.0 / w;
    float major = saturate(1.0 - min(big.x, big.y) / 2.5);
    color = lerp(color, float3(0.55, 0.60, 0.70), line * 0.8);
    return lerp(color, float3(1.0, 0.35, 0.85), major);
}

// 法线贴图：用屏幕导数构造切线基（不需要顶点切线属性）
// 与常见切线空间贴图一致：xy = 切向扰动 z = 1
float3 normal_map_perturb(VSOutput vertIn, float3 N, float strength) {
    float3 nSample = textures[uint(pc.texture.y + 0.5)].Sample(vertIn.uv).xyz * 2.0 - 1.0;
    float3 dp1 = ddx(vertIn.worldPos);
    float3 dp2 = ddy(vertIn.worldPos);
    float2 duv1 = ddx(vertIn.uv);
    float2 duv2 = ddy(vertIn.uv);
    float3 dp2perp = cross(dp2, N);
    float3 dp1perp = cross(N, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = rsqrt(max(dot(T, T), dot(B, B)));
    T *= invmax;
    B *= invmax;
    float3 mapped = normalize(float3(nSample.xy * strength, nSample.z));
    return normalize(T * mapped.x + B * mapped.y + N * mapped.z);
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    uint mode = uint(pc.debug.x + 0.5);

    if (mode == 1) return vertIn.fragColor; // 线框：不参与光照

    if (mode == 2) {
        // 世界法线 翻转能一眼看出（颜色对不上）
        return float4(normalize(vertIn.worldNormal) * 0.5 + 0.5, 1.0);
    }

    if (mode == 3) {
        // 线性视线距离 映射到 [near, far] 窗口后走色带
        float dist = distance(vertIn.worldPos, camera.cameraPos.xyz);
        float t = (dist - pc.debug.y) / max(pc.debug.z - pc.debug.y, 1e-3);
        return float4(depth_ramp(t), 1.0);
    }

    if (mode == 4) return float4(uv_debug(vertIn.uv), 1.0);

    // 0 = Lambert 系列：乘上纹理（默认是 1×1 白 乘上去不变）
    float3 normal = normalize(vertIn.worldNormal);
    uint lightModel = uint(pc.shading.z + 0.5);
    if (lightModel == 5u) {
        // Flat：屏幕导数求面法线 靠顶点法线定朝向
        float3 faceNormal = normalize(cross(ddy(vertIn.worldPos), ddx(vertIn.worldPos)));
        if (dot(faceNormal, normal) < 0.0) faceNormal = -faceNormal;
        normal = faceNormal;
    }
    // 有法线贴图且强度 > 0 时扰动法线
    float strength = pc.shading.x;
    if (uint(pc.texture.y + 0.5) != 0u && strength > 0.0) {
        normal = normal_map_perturb(vertIn, normal, strength);
    }
    float3 toLight = normalize(camera.lightDir.xyz);
    float3 toView = normalize(camera.cameraPos.xyz - vertIn.worldPos);
    float ndotl = dot(normal, toLight);
    float diffuse = saturate(ndotl);
    float3 specularColor = float3(0.0, 0.0, 0.0);
    float specStrength = pc.debug.w;
    float shininess = max(pc.shading.w, 1.0);

    if (lightModel == 1u) {
        // Half-Lambert：把背面映射到 0..1 不死黑
        diffuse = ndotl * 0.5 + 0.5;
    } else if (lightModel == 4u) {
        // Toon：3 阶色阶
        diffuse = floor(diffuse * 3.0) / 3.0;
    } else if (lightModel == 2u) {
        // Phong：反射向量与视线的夹角高光
        float3 R = reflect(-toLight, normal);
        float spec = pow(saturate(dot(R, toView)), shininess) * step(0.0, ndotl);
        specularColor = float3(1.0, 1.0, 1.0) * (specStrength * spec);
    } else if (lightModel == 3u) {
        // Blinn-Phong：半程向量高光
        float3 H = normalize(toLight + toView);
        float spec = pow(saturate(dot(normal, H)), shininess) * step(0.0, ndotl);
        specularColor = float3(1.0, 1.0, 1.0) * (specStrength * spec);
    }

    float4 albedo = vertIn.fragColor * textures[uint(pc.texture.x + 0.5)].Sample(vertIn.uv);
    // 环境光 + 漫反射 + 高光；默认参数与原 Lambert 公式一致
    float3 lit = albedo.rgb * (pc.texture.z + pc.texture.w * diffuse) + specularColor;
    return float4(saturate(lit), albedo.a);
}
