// 无限网格：一个躺在 y = 0 上的巨大四边形 格线在片元里解析计算
//
// 不是真的无限几何 而是「四边形远超渐隐距离 + 距离渐隐」
// fwidth 给出每像素的格距变化 用它归一化就能得到约 1 像素宽、自带抗锯齿的线
// 掠射角处线会收敛成摩尔纹 靠距离渐隐压住

struct VSInput {
    float3 inPos;
    float3 inNormal;
    float4 inColor;
    float2 inTexCoord;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float3 world;
};

// 只用到 binding 0 的相机 UBO 里的 viewProj
struct CameraUniform {
    float4x4 viewProj;
    float4 cameraPos;
    float4 lightDir;
};
[[vk::binding(0)]] ConstantBuffer<CameraUniform> camera;

// 与 graphics::GridPush 一一对应
struct PushConstants
{
    float4 cameraPos;
    float4 minorColor;
    float4 majorColor;
    float4 axisColor;
    float cell;
    float fadeDistance;
    float majorEvery;
    float thickness;
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

[shader("vertex")]
VSOutput vertMain(VSInput input) {
    VSOutput output;
    output.pos = mul(camera.viewProj, float4(input.inPos, 1.0));
    output.world = input.inPos;
    return output;
}

// 每像素到最近格线的「像素距离」：<1 就是压在线上了
float grid_distance(float2 coord) {
    float2 derivative = max(fwidth(coord), float2(1e-5, 1e-5));
    float2 distance = abs(frac(coord - 0.5) - 0.5) / derivative;
    return min(distance.x, distance.y);
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    float2 p = vertIn.world.xz;

    float minor = saturate(1.0 - grid_distance(p / pc.cell) / pc.thickness);
    float major = saturate(1.0 - grid_distance(p / (pc.cell * pc.majorEvery)) / (pc.thickness * 1.4));

    // 轴线：x = 0 与 z = 0 单独上色
    float2 axis_derivative = max(fwidth(p), float2(1e-5, 1e-5));
    float2 axis_distance = abs(p) / axis_derivative;
    float axis = saturate(1.0 - min(axis_distance.x, axis_distance.y) / (pc.thickness * 1.6));

    // 分层合成：轴线盖主线 主线盖次线
    float3 rgb = pc.minorColor.rgb * minor;
    float alpha = minor * pc.minorColor.a;
    rgb = lerp(rgb, pc.majorColor.rgb, major);
    alpha = max(alpha, major * pc.majorColor.a);
    rgb = lerp(rgb, pc.axisColor.rgb, axis);
    alpha = max(alpha, axis * pc.axisColor.a);

    // 距离渐隐：平方衰减 让远处平滑融进背景
    float distance_to_eye = length(vertIn.world.xz - pc.cameraPos.xz);
    float fade = saturate(1.0 - distance_to_eye / pc.fadeDistance);
    fade *= fade;

    alpha *= fade;
    // 覆盖率太低的片元直接丢掉 否则半透明片元也会写进深度
    if (alpha < 0.004) discard;

    return float4(rgb * alpha, alpha); // 预乘 alpha
}
