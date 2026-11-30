#version 440
// 与 electron/renderer/segment-material.mjs 同一份数学：4 角点 quad 在视图空间展开成管道。
layout(location = 0) in vec3 position;   // x: 沿线段 0..1，y: 横向 -1..1
layout(location = 1) in uvec3 seg;       // 12 B 线段记录
layout(location = 0) out float vAcross;
layout(location = 1) out vec3 vSide;
layout(location = 2) out vec3 vColor;
layout(std140, binding = 0) uniform Frame { mat4 view; mat4 proj; vec4 range; vec4 info; } f; // range: layerMin, layerMax, progress, mode；info: quant, layerCount, rows
layout(std140, binding = 1) uniform Chunk { vec4 base; } c;
layout(binding = 2) uniform sampler2D layerTex;

vec3 hsv(float h, float s, float v) {
    vec3 k = clamp(abs(fract(vec3(h) + vec3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
    return v * mix(vec3(1.0), k, s);
}
vec3 ramp(float t) { return hsv(0.66 * (1.0 - t), 0.75, 0.95); }

void main() {
    uint layer = seg.z >> 16, meta = seg.z & 0xFFFFu;
    uint type = meta & 7u, wcode = (meta >> 3) & 31u, speed = meta >> 8;
    float layerF = float(layer);
    vec3 origin = texelFetch(layerTex, ivec2(int(layer & 1023u), int(layer >> 10)), 0).xyz;
    float q = f.info.x;
    vec3 p0 = vec3(origin.x + float(seg.x & 0xFFFFu) * q, origin.y + float(seg.x >> 16) * q, origin.z);
    vec3 p1 = vec3(origin.x + float(seg.y & 0xFFFFu) * q, origin.y + float(seg.y >> 16) * q, origin.z);
    vec3 v0 = (f.view * vec4(p0, 1.0)).xyz, v1 = (f.view * vec4(p1, 1.0)).xyz;
    vec3 dir = normalize(v1 - v0 + vec3(1e-6, 0.0, 0.0));
    vec3 side = normalize(cross(dir, vec3(0.0, 0.0, 1.0)) + vec3(1e-6, 0.0, 0.0));
    float half_ = (float(wcode) * 0.02 + 0.2) * 0.5, along = position.x, across = position.y;
    vec3 viewPos = mix(v0, v1, along) + dir * ((along * 2.0 - 1.0) * half_) + side * (across * half_);
    float index = float(gl_InstanceIndex) + c.base.x;
    bool visible = layerF >= f.range.x && layerF <= f.range.y && index < f.range.z;
    gl_Position = visible ? f.proj * vec4(viewPos, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
    float mode = f.range.w;
    vec3 colorType = hsv(float(type) / 6.0, 0.6, 0.92), colorSpeed = ramp(float(speed) / 255.0),
         colorLayer = ramp(layerF / max(1.0, f.info.y - 1.0)), colorWidth = ramp(float(wcode) / 31.0);
    vColor = mode < 0.5 ? colorType : (mode < 1.5 ? colorSpeed : (mode < 2.5 ? colorLayer : colorWidth));
    vAcross = across; vSide = side;
}
