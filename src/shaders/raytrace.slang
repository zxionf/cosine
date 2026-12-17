// 光线追踪：屏幕空间 quad 上逐像素发射射线
//
// push 布局与 graphics::RaytracePush 逐字段一致（8 个 vec4 = 128 字节）
// 顶点着色器把逻辑矩形映射到 NDC（同 noise.slang）
// 片元着色器：解析几何求交（球 / 受限平面）+ 镜面反射 / 玻璃折射 / 漫反射弹射
//            + 方向光或康奈尔盒面光源 + 软阴影 + 抗锯齿多采样
// 场景：0 = 经典球面  1 = 镜面与玻璃  2 = 康奈尔盒
// 显示：0 = 最终颜色  1 = 法线  2 = 弹射次数  3 = 材质 ID  4 = 深度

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

// 与 scene3d.slang 的 CameraUniform 同布局 这里只读 lightDir
struct CameraUniform
{
    float4x4 viewProj;
    float4 cameraPos;
    float4 lightDir;
};
[[vk::binding(0)]] ConstantBuffer<CameraUniform> camera;

// 与 graphics::RaytracePush 一一对应
struct PushConstants
{
    float4 rect;     // 逻辑矩形 x y w h
    float4 viewport; // 逻辑视口宽高 (z=时间累积权重 由 Renderer 写入)
    float4 eye;      // 相机位置
    float4 forward;  // 前向单位向量
    float4 right;    // 相机右方向 * tan(fov/2) * aspect
    float4 up;       // 相机上方向 * tan(fov/2)
    float4 params;   // x=场景 y=显示模式 z=最大弹射次数 w=每像素采样数
    float4 light;    // x=软阴影 y=环境光 z=曝光 w=光强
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

// ── RNG：整数哈希 跨驱动一致 ────────────────────────────────
uint hash_u(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float rand_float(inout uint state) {
    state = hash_u(state + 1u);
    return float(state & 0x00ffffffu) / 16777216.0;
}

// ── 几何 ────────────────────────────────────────────────────
// type: 0=漫反射 1=镜面 2=玻璃 3=自发光
struct Hit
{
    float t;
    float3 pos;
    float3 normal;
    float3 albedo;
    int type;
};

float hit_sphere(float3 ro, float3 rd, float3 center, float radius) {
    float3 oc = ro - center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - radius * radius;
    float disc = b * b - c;
    if (disc < 0.0) return -1.0;
    float s = sqrt(disc);
    float t0 = -b - s;
    if (t0 > 1.0e-3) return t0;
    float t1 = -b + s;
    if (t1 > 1.0e-3) return t1;
    return -1.0;
}

void try_sphere(inout Hit h, float3 ro, float3 rd, float3 center, float radius,
                int type, float3 albedo) {
    float t = hit_sphere(ro, rd, center, radius);
    if (t > 0.0 && (h.t < 0.0 || t < h.t)) {
        h.t = t;
        h.pos = ro + rd * t;
        h.normal = (h.pos - center) / radius;
        h.albedo = albedo;
        h.type = type;
    }
}

void try_plane(inout Hit h, float3 ro, float3 rd, float3 point, float3 normal,
               float3 bmin, float3 bmax, int type, float3 albedo) {
    float denom = dot(rd, normal);
    if (abs(denom) < 1.0e-5) return;
    float t = dot(point - ro, normal) / denom;
    if (t <= 1.0e-3) return;
    float3 p = ro + rd * t;
    if (p.x < bmin.x || p.x > bmax.x || p.y < bmin.y || p.y > bmax.y ||
        p.z < bmin.z || p.z > bmax.z) return;
    if (h.t >= 0.0 && t >= h.t) return;
    h.t = t;
    h.pos = p;
    h.normal = normal;
    h.albedo = albedo;
    h.type = type;
}

Hit trace_scene(float3 ro, float3 rd, int scene, float softness) {
    Hit h;
    h.t = -1.0;
    h.pos = float3(0.0, 0.0, 0.0);
    h.normal = float3(0.0, 1.0, 0.0);
    h.albedo = float3(0.0, 0.0, 0.0);
    h.type = 0;

    if (scene == 2) {
        // 康奈尔盒：五个面 + 顶部发光灯板 + 两个球
        try_plane(h, ro, rd, float3(0.0, 0.0, 0.0), float3(0.0, 1.0, 0.0),
                  float3(-2.0, -0.05, -2.5), float3(2.0, 0.05, 2.5),
                  0, float3(0.72, 0.72, 0.70));
        try_plane(h, ro, rd, float3(0.0, 4.0, 0.0), float3(0.0, -1.0, 0.0),
                  float3(-2.0, 3.95, -2.5), float3(2.0, 4.05, 2.5),
                  0, float3(0.72, 0.72, 0.70));
        try_plane(h, ro, rd, float3(-2.0, 0.0, 0.0), float3(1.0, 0.0, 0.0),
                  float3(-2.05, 0.0, -2.5), float3(-1.95, 4.0, 2.5),
                  0, float3(0.70, 0.12, 0.10));
        try_plane(h, ro, rd, float3(2.0, 0.0, 0.0), float3(-1.0, 0.0, 0.0),
                  float3(1.95, 0.0, -2.5), float3(2.05, 4.0, 2.5),
                  0, float3(0.12, 0.62, 0.20));
        try_plane(h, ro, rd, float3(0.0, 0.0, -2.5), float3(0.0, 0.0, 1.0),
                  float3(-2.0, 0.0, -2.55), float3(2.0, 4.0, -2.45),
                  0, float3(0.72, 0.72, 0.74));

        float lh = 0.25 + 0.55 * saturate(softness);
        try_plane(h, ro, rd, float3(0.0, 3.92, 0.0), float3(0.0, -1.0, 0.0),
                  float3(-lh, 3.90, -lh), float3(lh, 3.94, lh),
                  3, float3(1.0, 0.93, 0.82) * 35.0);

        try_sphere(h, ro, rd, float3(-0.8, 0.55, 0.0), 0.55, 0, float3(0.82, 0.52, 0.30));
        try_sphere(h, ro, rd, float3(0.75, 0.55, 0.35), 0.55, 0, float3(0.58, 0.78, 0.86));
        return h;
    }

    // 地面：棋盘格漫反射 无限大 y=0 平面
    if (abs(rd.y) > 1.0e-5) {
        float t = -ro.y / rd.y;
        if (t > 1.0e-3 && (h.t < 0.0 || t < h.t)) {
            float3 p = ro + rd * t;
            float cell = frac((floor(p.x) + floor(p.z)) * 0.5);
            float v = cell > 0.25 ? 0.52 : 0.34;
            h.t = t;
            h.pos = p;
            h.normal = float3(0.0, 1.0, 0.0);
            h.albedo = float3(v, v * 1.02, v * 1.08);
            h.type = 0;
        }
    }

    if (scene == 0) {
        // 经典球面：漫反射 + 镜面 + 漫反射
        try_sphere(h, ro, rd, float3(-1.15, 0.55, 0.15), 0.55, 0, float3(0.85, 0.40, 0.25));
        try_sphere(h, ro, rd, float3(0.05, 0.80, -0.35), 0.80, 1, float3(0.92, 0.95, 1.0));
        try_sphere(h, ro, rd, float3(1.35, 0.50, 0.30), 0.50, 0, float3(0.25, 0.62, 0.60));
    } else {
        // 镜面与玻璃：中央大玻璃球 + 左侧金色镜面 + 右侧漫反射
        try_sphere(h, ro, rd, float3(0.0, 0.90, -0.15), 0.90, 2, float3(0.96, 0.99, 1.0));
        try_sphere(h, ro, rd, float3(-1.65, 0.55, 0.20), 0.55, 1, float3(0.95, 0.93, 0.82));
        try_sphere(h, ro, rd, float3(1.45, 0.50, 0.30), 0.50, 0, float3(0.78, 0.28, 0.35));
    }
    return h;
}

float3 cosine_hemisphere(float3 n, inout uint rng) {
    float u1 = rand_float(rng);
    float u2 = rand_float(rng);
    float r = sqrt(u1);
    float phi = 6.2831853 * u2;
    float x = r * cos(phi);
    float y = r * sin(phi);
    float z = sqrt(max(0.0, 1.0 - u1));
    float3 helper = abs(n.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 t = normalize(cross(helper, n));
    float3 b = cross(n, t);
    return normalize(t * x + b * y + n * z);
}

float3 sky_color(float3 rd, int scene) {
    if (scene == 2) return float3(0.015, 0.015, 0.02);
    float t = saturate(rd.y * 0.5 + 0.5);
    float3 horizon = float3(0.65, 0.74, 0.86);
    float3 zenith = float3(0.12, 0.26, 0.58);
    return lerp(horizon, zenith, pow(t, 0.65));
}

float3 direct_light(float3 pos, float3 n, float3 albedo, int scene, float softness,
                    float intensity, inout uint rng) {
    if (scene == 2) {
        // 康奈尔盒面光源采样
        float lh = 0.25 + 0.55 * saturate(softness);
        float u1 = rand_float(rng);
        float u2 = rand_float(rng);
        float3 lp = float3((u1 * 2.0 - 1.0) * lh, 3.92, (u2 * 2.0 - 1.0) * lh);
        float3 to = lp - pos;
        float dist2 = dot(to, to);
        float dist = sqrt(dist2);
        float3 L = to / max(dist, 1.0e-4);
        float ndl = saturate(dot(n, L));
        float cos_light = saturate(L.y);
        if (ndl <= 0.0 || cos_light <= 0.0) return float3(0.0, 0.0, 0.0);
        Hit occ = trace_scene(pos + n * 0.005, L, scene, softness);
        if (occ.t > 0.0 && occ.t < dist - 0.01) return float3(0.0, 0.0, 0.0);
        float area = 4.0 * lh * lh;
        float3 radiance = float3(1.0, 0.93, 0.82) * (14.0 * intensity);
        return albedo * radiance * (ndl * cos_light * area / (3.14159265 * max(dist2, 1.0e-4)));
    }

    // 方向光 + 圆盘软阴影
    float3 base_dir = normalize(camera.lightDir.xyz);
    float radius = saturate(softness) * 0.22;
    float u1 = rand_float(rng);
    float u2 = rand_float(rng);
    float3 helper = abs(base_dir.y) < 0.99 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 t = normalize(cross(helper, base_dir));
    float3 b = cross(base_dir, t);
    float rr = radius * sqrt(u1);
    float phi = 6.2831853 * u2;
    float3 L = normalize(base_dir + t * (cos(phi) * rr) + b * (sin(phi) * rr));
    float ndl = saturate(dot(n, L));
    if (ndl <= 0.0) return float3(0.0, 0.0, 0.0);
    Hit occ = trace_scene(pos + n * 0.005, L, scene, softness);
    if (occ.t > 0.0) return float3(0.0, 0.0, 0.0);
    return albedo * float3(1.0, 0.96, 0.88) * (1.8 * intensity * ndl);
}

float3 heat_ramp(float t) {
    float s = saturate(t) * 3.0;
    float3 c0 = float3(0.05, 0.10, 0.55);
    float3 c1 = float3(0.05, 0.72, 0.85);
    float3 c2 = float3(0.92, 0.88, 0.22);
    float3 c3 = float3(0.95, 0.22, 0.10);
    if (s < 1.0) return lerp(c0, c1, s);
    if (s < 2.0) return lerp(c1, c2, s - 1.0);
    return lerp(c2, c3, s - 2.0);
}

float3 material_color(int type, bool hit) {
    if (!hit) return float3(0.03, 0.04, 0.07);
    if (type == 1) return float3(0.25, 0.50, 0.95);
    if (type == 2) return float3(0.25, 0.90, 0.90);
    if (type == 3) return float3(1.0, 0.92, 0.75);
    return float3(0.85, 0.55, 0.30);
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    int scene = int(pc.params.x + 0.5);
    int display = int(pc.params.y + 0.5);
    int max_bounces = clamp(int(pc.params.z + 0.5), 0, 5);
    int samples = clamp(int(pc.params.w + 0.5), 1, 8);
    float softness = saturate(pc.light.x);
    float ambient = saturate(pc.light.y);
    float exposure = max(pc.light.z, 0.05);
    float intensity = max(pc.light.w, 0.0);

    float2 rect_size = max(pc.rect.zw, float2(1.0, 1.0));
    float2 pixel = floor(vertIn.uv * rect_size);
    uint frame_seed = uint(pc.viewport.w);
    uint base_seed = hash_u(uint(pixel.x) * 1973u + uint(pixel.y) * 9277u + 17u);
    base_seed = hash_u(base_seed + frame_seed * 104729u);

    float3 total_color = float3(0.0, 0.0, 0.0);
    float total_bounces = 0.0;

    for (int s = 0; s < samples; ++s) {
        uint rng = hash_u(base_seed + uint(s) * 26699u + 1u);
        float2 jitter = float2(rand_float(rng), rand_float(rng)) - 0.5;
        float2 uv = vertIn.uv + jitter / rect_size;
        float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
        float3 rd = normalize(pc.forward.xyz + pc.right.xyz * ndc.x + pc.up.xyz * ndc.y);
        float3 ro = pc.eye.xyz;

        if (display == 1 || display == 3 || display == 4) {
            Hit h = trace_scene(ro, rd, scene, softness);
            bool hit = h.t > 0.0;
            float3 col;
            if (display == 1) {
                col = hit ? (h.normal * 0.5 + 0.5) : float3(0.04, 0.05, 0.08);
            } else if (display == 3) {
                col = material_color(h.type, hit);
            } else {
                col = hit ? heat_ramp(saturate(h.t / 14.0)) : float3(0.02, 0.03, 0.05);
            }
            total_color += col;
            continue;
        }

        float3 throughput = float3(1.0, 1.0, 1.0);
        float3 sample_color = float3(0.0, 0.0, 0.0);
        int bounce_count = 0;

        for (int b = 0; b <= max_bounces; ++b) {
            Hit h = trace_scene(ro, rd, scene, softness);
            if (h.t < 0.0) {
                if (display == 0) sample_color += throughput * sky_color(rd, scene);
                break;
            }
            if (h.type == 3) {
                if (display == 0) sample_color += throughput * h.albedo;
                break;
            }

            float3 n = dot(rd, h.normal) < 0.0 ? h.normal : -h.normal;

            if (h.type == 0) {
                if (display == 0) {
                    sample_color += throughput * (direct_light(h.pos, n, h.albedo, scene,
                                                               softness, intensity, rng)
                                                  + ambient * h.albedo);
                    if (b < max_bounces) {
                        throughput *= h.albedo;
                        ro = h.pos + n * 0.004;
                        rd = cosine_hemisphere(n, rng);
                        bounce_count += 1;
                        continue;
                    }
                }
                break;
            }

            if (h.type == 1) {
                if (display == 0) throughput *= h.albedo;
                ro = h.pos + n * 0.004;
                rd = normalize(reflect(rd, n));
                bounce_count += 1;
                continue;
            }

            // 玻璃：Fresnel 选择反射或折射 全反射走反射
            bool front = dot(rd, h.normal) < 0.0;
            float3 face_n = front ? h.normal : -h.normal;
            float eta = front ? (1.0 / 1.5) : 1.5;
            float cos_i = -dot(rd, face_n);
            float sin2_t = eta * eta * (1.0 - cos_i * cos_i);
            bool tir = sin2_t > 1.0;
            float fresnel = 0.04 + 0.96 * pow(1.0 - saturate(cos_i), 5.0);
            bool reflect_only = tir || rand_float(rng) < fresnel;
            if (reflect_only) {
                rd = normalize(reflect(rd, face_n));
                ro = h.pos + face_n * 0.004;
            } else {
                float cos_t = sqrt(max(0.0, 1.0 - sin2_t));
                rd = normalize(eta * rd + (eta * cos_i - cos_t) * face_n);
                ro = h.pos - face_n * 0.004;
            }
            if (display == 0) throughput *= float3(0.97, 0.99, 0.99);
            bounce_count += 1;
            continue;
        }

        if (display == 0) total_color += sample_color;
        else total_bounces += float(bounce_count);
    }

    float3 color;
    if (display == 0) {
        color = total_color / float(samples);
        color = 1.0 - exp(-color * exposure);
    } else if (display == 2) {
        float avg = total_bounces / float(samples);
        color = heat_ramp(avg / max(float(max_bounces), 1.0));
    } else {
        color = total_color / float(samples);
    }
    float weight = pc.viewport.z > 0.0 ? pc.viewport.z : 1.0;
    return float4(saturate(color) * weight, weight);
}
