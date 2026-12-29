#version 300 es
// Clouds, seen from the side: a wall of them, walked through from front to back. Drawn small and enlarged, since clouds have no sharp edges.
precision highp float;
precision highp sampler3D;
in vec2 at;                     // 0,0 below left, 1,1 above right
out vec4 color;                 // already multiplied by how solid it is
uniform sampler3D noise;
uniform float seconds, ratio, cloud, wind, storm, fog;
uniform vec3 sun_way, lit, shade, flash;
uniform vec2 flash_at;

float shape(vec3 p, float height) {
    // r: large billows, g: fine ones
    vec3 q = p * 0.19 + vec3(0.0, 0.0, seconds * 0.0035);
    float big = texture(noise, q).r;
    float cover = mix(0.18, 0.74, cloud) + 0.16 * smoothstep(0.7, 1.0, cloud);
    // few clouds gather above and to the right; many fill the sky, down to where it is only haze
    float low = mix(0.60, -0.45, smoothstep(0.5, 0.95, cloud));
    float place = smoothstep(low, low + 0.36, height);
    cover *= mix(0.25, 1.0, place) + (1.0 - cloud) * 0.17 * at.x * place;
    float d = big - (1.0 - cover);
    if (d < -0.12) return 0.0;
    float fine = texture(noise, p * 0.62 + vec3(seconds * 0.006, 0.0, 0.0)).g;
    float finest = texture(noise, p * 1.9 + vec3(0.0, seconds * 0.008, 0.0)).g;
    d -= (1.0 - fine) * 0.17 + (1.0 - finest) * 0.115;
    return clamp(d * 8.0, 0.0, 1.0) * place;
}
void main() {
    vec2 s = vec2((at.x - 0.5) * ratio, at.y) * 5.2;
    float drift = seconds * (0.022 + 0.09 * abs(wind)) * (wind < 0.0 ? -1.0 : 1.0);
    const int STEPS = 30;
    const float DEEP = 3.4;
    float dz = DEEP / float(STEPS), clear = 1.0;
    float z = dz * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 sum = vec3(0.0);
    float silver = pow(max(0.0, 1.0 - length(at - vec2(0.80, 0.88)) * 1.25), 3.0);
    for (int i = 0; i < STEPS && clear > 0.03; i++, z += dz) {
        vec3 p = vec3(s * (1.0 + z * 0.06), z) + vec3(-drift, 0.0, 0.0);
        float d = shape(p, at.y);
        if (d < 0.004) continue;
        float above = 0.0, step = 0.16;
        for (int k = 0; k < 4; k++, step *= 1.55) above += shape(p + sun_way * step, at.y + sun_way.y * step / 5.2) * step;
        float direct = exp(-above * mix(2.1, 1.25, smoothstep(0.6, 1.0, cloud))), powder = 1.0 - exp(-d * 5.0 - above * 2.0);
        vec3 c = mix(shade, lit, direct * mix(0.75, 1.0, powder));
        c += lit * silver * exp(-above * 1.2) * 0.35 * (1.0 - storm);
        c += flash * exp(-6.0 * dot(at - flash_at, at - flash_at)) * (0.10 + 0.30 * d);
        float a = 1.0 - exp(-d * dz * 13.0);
        sum += clear * a * c;
        clear *= 1.0 - a;
    }
    color = vec4(sum, 1.0 - clear);
}
