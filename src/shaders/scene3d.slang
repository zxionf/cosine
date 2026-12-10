struct VSInput {
    float3 inPos;
    float3 inNormal;
    float4 inColor;
    float2 inTexCoord;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float3 worldNormal;
    float4 fragColor;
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
    // 1 = 不做光照（线框） 0 = Lambert
    float unlit;
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

// 矩阵用 mul(矩阵, 向量)：GLM 的 column-major 内存 + Slang 默认布局由此得到数学上的 M * v
[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    float4 world = mul(pc.model, float4(input.inPos, 1.0));
    output.pos = mul(camera.viewProj, world);
    // 模型矩阵只含刚体旋转/缩放时 直接用法线矩阵的左上 3x3 足够
    output.worldNormal = normalize(mul((float3x3)pc.model, input.inNormal));
    output.fragColor = input.inColor * pc.tint;
    return output;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    if (pc.unlit > 0.5) return vertIn.fragColor; // 线框：不参与光照

    float3 normal = normalize(vertIn.worldNormal);
    float3 toLight = normalize(camera.lightDir.xyz);
    float lambert = saturate(dot(normal, toLight));

    // 环境项保证暗面不是纯黑 与 2D 主题的对比度口径接近
    float3 lit = vertIn.fragColor.rgb * (0.38 + 0.72 * lambert);
    return float4(lit, vertIn.fragColor.a);
}
