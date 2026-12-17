// 光追合成：把时间累积纹理贴回主目标
// 顶点映射与 raytrace.slang 一致 push 布局也复用其 8 个 vec4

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

struct PushConstants
{
    float4 rect;
    float4 viewport;
    float4 eye;
    float4 forward;
    float4 right;
    float4 up;
    float4 params;
    float4 light;
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

[[vk::binding(2)]] Sampler2D accum_tex;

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

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    // 累积图是整目标尺寸 只采光追矩形对应的那块
    float2 uv = (pc.rect.xy + vertIn.uv * pc.rect.zw) /
                max(pc.viewport.xy, float2(1.0, 1.0));
    float3 color = accum_tex.Sample(uv).rgb;
    return float4(color, 1.0);
}
