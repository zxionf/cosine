// 2D 物理光照：屏幕空间 quad + 世界纹理采样
// 2.5D 高度场太阳阴影 / 环境光遮蔽 / 水面 / 地面薄雾 / 夜间萤火

struct VSInput {
    float3 inPos;
    float3 inNormal;
    float4 inColor;
    float2 inTexCoord;
};

struct VSOutput {
    float4 pos : SV_Position;
    float2 uv;
};

struct CameraUniform {
    float4x4 viewProj;
    float4 cameraPos;
    float4 lightDir;
};
[[vk::binding(0)]] ConstantBuffer<CameraUniform> camera;

[[vk::binding(1)]] Sampler2D textures[256];

struct PushConstants {
    float4 rect;      // 逻辑矩形 x y w h
    float4 viewport;  // 逻辑宽高 时间 显示模式
    float4 camera;    // 世界中心 xy 缩放 曝光
    float4 sun;       // 光照方向 xy tan 高度角 软阴影(<0 关闭)
    float4 sun_color; // 颜色 rgb 强度
    float4 ambient;   // 环境色 rgb 雾密度
    float4 atmos;     // 风 xy 雾尺度 夜间系数
    float4 tex;       // 打包: x=albedo|masks<<8 y=lights|count<<8 z=w|h<<11 w=i|sway<<8
};
[[vk::push_constant]]
ConstantBuffer<PushConstants> pc;

int pack_x() { return int(pc.tex.x + 0.5); }
int pack_y() { return int(pc.tex.y + 0.5); }
int pack_z() { return int(pc.tex.z + 0.5); }
int pack_w() { return int(pc.tex.w + 0.5); }
int albedo_slot() { return pack_x() & 255; }
int masks_slot() { return (pack_x() >> 8) & 255; }
int lights_slot() { return pack_y() & 255; }
int light_count() { return min((pack_y() >> 8) & 63, 32); }
int shadow_slot() { return (pack_y() >> 14) & 255; }
float world_w() { return float(pack_z() & 2047); }
float world_h() { return float(pack_z() >> 11); }
float light_intensity() { return float(pack_w() & 255) / 255.0 * 3.0; }
float veg_sway() { return float((pack_w() >> 8) & 255) / 255.0 * 3.0; }
int normal_slot() { return (pack_w() >> 16) & 255; }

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

uint hash_u(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float hash21(float2 p) {
    uint h = hash_u(uint(int(floor(p.x))) * 374761393u +
                    uint(int(floor(p.y))) * 668265263u);
    return float(h & 0x00ffffffu) / 16777216.0;
}

float noise2(float2 p) {
    float2 i = floor(p);
    float2 f = p - i;
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float fbm(float2 p) {
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 4; ++i) {
        sum += amp * noise2(p);
        p = p * 2.03 + float2(13.7, 7.1);
        amp *= 0.5;
    }
    return sum;
}

bool in_world(float2 p) {
    return p.x >= 0.0 && p.y >= 0.0 && p.x < world_w() && p.y < world_h();
}

float2 world_uv(float2 p) {
    float2 size = max(float2(world_w(), world_h()), float2(1.0, 1.0));
    return (floor(p) + 0.5) / size;
}

float4 sample_albedo(float2 p) {
    if (!in_world(p)) return float4(0.012, 0.016, 0.026, 1.0);
    return textures[uint(albedo_slot())].Sample(world_uv(p));
}

float4 sample_masks(float2 p) {
    if (!in_world(p)) return float4(0.0, 0.0, 0.0, 0.0);
    return textures[uint(masks_slot())].Sample(world_uv(p));
}

float3 sample_normal(float2 p) {
    if (!in_world(p)) return float3(0.0, 0.0, 1.0);
    float4 t = textures[uint(normal_slot())].Sample(world_uv(p));
    float3 n = t.rgb * 2.0 - 1.0;
    float len = length(n);
    return len < 0.05 ? float3(0.0, 0.0, 1.0) : n / len;
}

float shadow_vis(float2 p) {
    if (!in_world(p)) return 1.0;
    float2 sw = max(ceil(float2(world_w(), world_h()) * 0.5), float2(1.0, 1.0));
    float2 uv = p * 0.5 / sw;
    return saturate(textures[uint(shadow_slot())].Sample(uv).r);
}

float sun_vis(float2 p) {
    if (pc.sun.w < 0.0) return 1.0;
    return shadow_vis(p);
}

float ambient_occlusion(float2 p, float h0) {
    float occ = 0.0;
    for (int i = 0; i < 8; ++i) {
        float ang = (float(i) + 0.5) * 0.785398163;
        float2 dir = float2(cos(ang), sin(ang));
        for (int j = 0; j < 2; ++j) {
            float dist = (j == 0) ? 4.0 : 11.0;
            float4 m = sample_masks(p + dir * dist);
            if (m.g > 0.3 && m.r * 18.0 > h0 + dist * 0.18) {
                occ += (j == 0 ? 0.65 : 0.35);
            }
        }
    }
    return saturate(1.0 - occ * 0.22);
}

float water_near(float2 p) {
    float w = sample_masks(p).b;
    w = max(w, sample_masks(p + float2(14.0, 0.0)).b);
    w = max(w, sample_masks(p - float2(14.0, 0.0)).b);
    w = max(w, sample_masks(p + float2(0.0, 14.0)).b);
    w = max(w, sample_masks(p - float2(0.0, 14.0)).b);
    return w;
}


float byte8(float v) {
    return floor(v * 255.0 + 0.5);
}

float4 light_texel(int index) {
    float u = (float(index) + 0.5) / 64.0;
    return textures[uint(lights_slot())].Sample(float2(u, 0.5));
}

// 灯光到像素的高度场遮挡 光线从像素升到灯高
float light_visible(float2 p, float h0, float2 lp, float light_h) {
    float2 delta = lp - p;
    float dist = length(delta);
    if (dist < 3.0) return 1.0;
    float2 dir = delta / dist;
    const int steps = 10;
    float dt = dist / float(steps);
    float trans = 1.0;
    for (int i = 1; i <= steps; ++i) {
        float2 q = p + dir * (dt * float(i));
        if (!in_world(q)) break;
        float4 m = sample_masks(q);
        float ray_h = lerp(h0, light_h, float(i) / float(steps));
        if (m.g > 0.28 && m.r * 18.0 > ray_h + 0.6) {
            trans *= 0.25;
        }
    }
    return trans;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
    const int display = int(pc.viewport.w + 0.5);
    const float time = pc.viewport.z;
    float2 rect_size = max(pc.rect.zw, float2(1.0, 1.0));
    float2 screen_px = vertIn.uv * rect_size;
    float2 world = pc.camera.xy + (vertIn.uv - 0.5) * rect_size / max(pc.camera.z, 0.01);

    float4 masks = sample_masks(world);
    // 草地随风摆动：只对地面像素偏移采样坐标
    float veg = masks.a * (1.0 - smoothstep(0.15, 0.45, masks.g));
    float2 sway = float2(sin(time * 1.7 + world.y * 0.07),
                         cos(time * 1.3 + world.x * 0.06)) *
                  (veg_sway() * 0.55 * veg);
    float4 albedoTex = sample_albedo(world + sway);
    float3 albedo = albedoTex.rgb;

    if (display == 1) {
        return float4(albedo, 1.0);
    }
    if (display == 2) {
        return float4(masks.r, masks.g, masks.b, 1.0);
    }

    float3 sunColor = pc.sun_color.rgb * pc.sun_color.w;
    float slope = max(pc.sun.z, 0.03);
    float denom = sqrt(1.0 + slope * slope);
    float sinE = slope / denom;
    float cosE = 1.0 / denom;
    float2 sunDir = normalize(pc.sun.xy + float2(1.0e-4, 0.0));
    float3 sun3 = normalize(float3(sunDir.x * cosE, sunDir.y * cosE, sinE));

    float h0 = (masks.b > 0.35 ? 0.0 : masks.r) * 18.0;
    float vis = sun_vis(world);

    if (display == 3) {
        return float4(vis, vis, vis, 1.0);
    }

    float3 normal = sample_normal(world);

    float ndl = saturate(dot(normal, sun3));
    float ao = ambient_occlusion(world, h0);
    float3 lit = albedo * (pc.ambient.rgb * ao + sunColor * ndl * vis);
    {
        float3 halfV = normalize(sun3 + float3(0.0, 0.0, 1.0));
        float specLand = pow(saturate(dot(normal, halfV)), 28.0) * 0.12;
        lit += sunColor * specLand * vis;
    }

    if (masks.b > 0.35) {
        float waveA = sin(dot(world, float2(0.11, 0.07)) * 0.35 + time * 1.7 +
                          sin(dot(world, float2(0.03, -0.05)) * 0.5 + time * 0.8) * 1.6);
        float waveB = sin(dot(world, float2(-0.08, 0.13)) * 0.5 + time * 2.2);
        float waveC = sin(dot(world, float2(0.17, -0.11)) * 0.7 - time * 1.4);
        float2 grad = float2(cos(waveA * 2.0) * 0.35 + cos(waveC) * 0.18,
                             sin(waveB * 2.0) * 0.32 + cos(waveB) * 0.16);
        float3 wn = normalize(normal + float3(grad.x, grad.y, 0.0) * 1.1);
        float ndlw = saturate(dot(wn, sun3));
        float3 halfV = normalize(sun3 + float3(0.0, 0.0, 1.0));
        float spec = pow(saturate(dot(wn, halfV)), 110.0) * vis;
        float sparkle = pow(saturate(waveA * waveB + 0.25), 8.0) * vis;
        float3 skyRef = pc.ambient.rgb * (1.15 + 0.25 * waveA) +
                        sunColor * (0.10 + 0.22 * saturate(waveA + waveB)) * vis;
        lit = albedo * (0.45 + 0.35 * ndlw * vis + 0.15 * ao) +
              skyRef * 0.42 + sunColor * (spec * 2.2 + sparkle * 0.25);
    }

    // 局部灯火：暖色点光源 受高度场遮挡 在雾中散射出光晕
    float3 localCol = float3(0.0, 0.0, 0.0);
    float3 localFog = float3(0.0, 0.0, 0.0);
    if (light_intensity() > 0.001) {
        int lightCount = light_count();
        for (int i = 0; i < lightCount; ++i) {
            float4 a = light_texel(i * 2);
            float4 b = light_texel(i * 2 + 1);
            float2 lp = float2(byte8(a.r) * 256.0 + byte8(a.g),
                               byte8(a.b) * 256.0 + byte8(a.a));
            float lr = max(byte8(b.r), 4.0);
            float li = byte8(b.g) / 255.0 * light_intensity();
            float3 lc = lerp(float3(1.0, 0.54, 0.22), float3(1.0, 0.82, 0.5),
                             byte8(b.b) / 255.0);
            float d = distance(world, lp);
            if (d > lr * 3.2) continue;
            float att = li * lr * lr / (lr * lr + d * d);
            att *= saturate(1.0 - d / (lr * 3.2));
            float lv = light_visible(world, h0, lp, 13.0);
            float3 ldir = normalize(float3(lp - world, 13.0 - h0));
            float lndl = saturate(dot(normal, ldir));
            localCol += lc * att * lv * (0.35 + 0.65 * lndl);
            localFog += lc * att * (0.35 + 0.65 * lv);
        }
    }
    float3 localLit = albedo * localCol + localCol * 0.06;
    if (display == 5) {
        return float4(saturate(localLit), 1.0);
    }
    lit += localLit;

    float wnear = water_near(world);
    float2 wind = pc.atmos.xy * time;
    float2 q = (world + wind) * max(pc.atmos.z, 0.0005);
    float n1 = fbm(q);
    float n2 = noise2((world * 1.7 - wind * 0.7) * max(pc.atmos.z, 0.0005) * 1.6 + float2(7.3, 2.1));
    float lowland = 1.0 - smoothstep(0.05, 0.45, masks.b > 0.35 ? 0.0 : masks.r);
    float wisp = saturate((n1 - 0.40) * 2.8);
    float fogBase = 0.35 + 0.65 * lowland + 0.35 * wnear;
    float fogDensity = pc.ambient.a * (0.04 + 0.96 * wisp) * fogBase * (0.55 + 0.45 * n2);
    float3 fogLight = pc.ambient.rgb * 1.05 + sunColor * vis * (0.08 + 0.10 * n1);
    float3 fogColor = fogLight * (0.88 + 0.12 * n2);

    // 太阳体积光柱：沿太阳方向采样阴影可见度 亮处向阴影溢光
    float shaft = 0.0;
    if (pc.ambient.a > 0.001) {
        for (int i = 1; i <= 3; ++i) {
            float2 sp = world + sunDir * (float(i) * 24.0);
            if (!in_world(sp)) continue;
            shaft += sun_vis(sp);
        }
        shaft /= 3.0;
    }
    fogColor += sunColor * shaft * (0.10 + 0.18 * n1) * saturate(pc.ambient.a * 1.4);
    fogColor += localFog * saturate(pc.ambient.a * 0.9 + 0.25) * 0.55;

    if (display == 4) {
        float3 dbg = fogColor * saturate(fogDensity * 2.2);
        return float4(dbg, 1.0);
    }

    float fogAlpha = 1.0 - exp(-fogDensity * 1.5);
    float3 color = lerp(lit, fogColor, saturate(fogAlpha));

    if (pc.atmos.w > 0.01) {
        float2 cell_size = float2(46.0, 46.0);
        float2 cell = floor(world / cell_size);
        float2 f = frac(world / cell_size);
        float2 center = float2(hash21(cell), hash21(cell + float2(19.0, 3.0)));
        float phase = sin(time * (0.7 + hash21(cell + float2(2.0, 11.0)) * 1.1) +
                            hash21(cell + float2(5.0, 7.0)) * 20.0);
        float2 drift = float2(sin(time * 0.45 + hash21(cell) * 6.0),
                              cos(time * 0.37 + hash21(cell + 3.0) * 5.0)) * 0.18;
        float2 d = (f - center - drift) * cell_size;
        float glow = exp(-dot(d, d) / 2.2) * saturate(phase);
        color += float3(1.0, 0.86, 0.36) * (glow * pc.atmos.w * 1.6);
    }

    color *= max(pc.camera.w, 0.05);
    float3 x = max(color, float3(0.0, 0.0, 0.0));
    color = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
    color = saturate(color);

    float dither = (hash21(floor(screen_px) + float2(time * 0.0, 0.0)) - 0.5) / 255.0;
    color = saturate(color + dither);
    return float4(color, 1.0);
}
