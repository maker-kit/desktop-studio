#version 440
layout(location = 0) in float vAcross;
layout(location = 1) in vec3 vSide;
layout(location = 2) in vec3 vColor;
layout(location = 0) out vec4 fragColor;
void main() {
    vec3 n = normalize(vSide * vAcross + vec3(0.0, 0.0, 1.0) * sqrt(max(1.0 - vAcross * vAcross, 0.0)));
    float shade = 0.35 + 0.65 * max(dot(n, normalize(vec3(0.3, 0.5, 0.8))), 0.0);
    fragColor = vec4(vColor * shade, 1.0);
}
