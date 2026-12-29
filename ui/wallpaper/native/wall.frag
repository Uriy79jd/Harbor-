#version 300 es
// Draws a live wallpaper: up to three layers over the ground, pushed about by the field that move.c makes.
precision highp float;
precision highp sampler2D;
uniform sampler2D field, ground, low, middle, top, gust;
uniform vec4 box[3];        // of every layer: left, upper, right, lower edge
uniform vec2 offset[3];
uniform vec3 disc[3];       // glass: the middle and radius of every disc
uniform int layers;
uniform bool glass;
uniform float phase, point; // point: the size of one point of the screen
uniform vec2 shift, light;
out vec4 colour;

const float CELL = 1.0 / 37.0;
vec4 net(vec2 p) { return texture(field, (p / CELL + 1.5) / vec2(40.0, 84.0)); }
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec2 hash2(vec2 p) { vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973)); q += dot(q, q.yzx + 33.33); return fract((q.xx + q.yz) * q.zy); }
vec2 noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y) * 2.0 - 1.0;
}
vec4 layer(int i, vec2 p) {
    vec4 b = box[i]; vec2 at = (p - b.xy) / (b.zw - b.xy);
    return i == 0 ? texture(low, at) : i == 1 ? texture(middle, at) : texture(top, at);
}
void main() {
    vec2 p = vec2(gl_FragCoord.x, -gl_FragCoord.y) * point + shift;
    vec4 n = net(p); float far = length(n.xy);
    vec3 c = texture(ground, (p - n.xy * 0.35) / vec2(1.0, 2.16794)).rgb;
    if (glass) {
        vec2 slope = vec2(net(p + vec2(CELL, 0)).z - net(p - vec2(CELL, 0)).z, net(p + vec2(0, CELL)).z - net(p - vec2(0, CELL)).z);
        for (int i = 0; i < layers; i++) {
            float deep = 0.6 + 0.4 * float(i + 1) / float(layers);
            vec2 at = p - offset[i] - n.xy * deep; vec4 l = layer(i, at);
            if (far > 0.0015) {             // bent glass parts the colours
                vec2 part = n.xy * 0.14; vec4 r = layer(i, at + part), b = layer(i, at - part);
                l = vec4(r.r, l.g, b.b, (r.a + l.a + b.a) / 3.0);
            }
            c = mix(c, l.rgb, l.a);
            vec2 q = at - disc[i].xy; float d = length(q), e = d - disc[i].z, a = max(dot(q / d, light), 0.0);
            float a2 = a * a, a8 = a2 * a2 * a2 * a2, line = e / 0.0032 + 0.6, edge = (a8 * a8 * a8 + 0.25 * a8) * exp(-line * line);
            float sheen = e < 0.0 ? a2 * a2 * exp(e / 0.075) * 0.20 : 0.0;
            vec2 along = vec2(-light.y, light.x); float sweep = dot(q, along) / disc[i].z + 0.35 * sin(phase * 0.21 + float(i) * 2.0);
            float band = e < 0.0 && i == layers - 1 ? exp(-sweep * sweep * 9.0) * 0.07 * smoothstep(0.0, -0.05, e) : 0.0;
            float lit = e < 0.004 ? max(dot(slope, light), 0.0) * 0.16 + n.w * 0.10 : 0.0;
            c += edge * vec3(1.0, 0.98, 0.95) + (sheen + band + lit) * (0.35 + 0.65 * c / max(max(c.r, c.g), max(c.b, 0.2)));
        }
    } else {
        vec3 g = texture(gust, p / vec2(1.0, 2.16794)).rgb;
        vec2 slow = noise2(p * 2.4 - vec2(0.0, phase * 0.16)), quick = noise2(p * 6.5 + slow * 0.6 + vec2(phase * 0.21, -phase * 0.12)), loose = hash2(floor(gl_FragCoord.xy)) - 0.5;
        float dent = clamp(1.0 + n.z * 0.70, 0.80, 1.45);
        for (int i = 0; i < layers; i++) {
            float w = g[i]; w *= w;
            vec2 at = p - offset[i] - n.xy * (0.55 + 0.45 * float(i + 1) / float(layers)) - w * (slow * 0.042 + quick * 0.013) - loose * min(far * 0.42 + w * 0.003, 0.04);
            vec4 l = layer(i, at);
            float fold = 1.0 + w * 0.30 * (slow.x * light.x + quick.y * 0.5);
            c = mix(c, l.rgb * mix(1.0, dent, l.a) * fold + n.w * 0.07 * l.rgb, l.a);
        }
        float h = hash(floor(gl_FragCoord.xy / 2.0) + 7.0);     // a grain here and there catches the light
        if (h > 0.9988) c += 0.55 * max(sin(phase * 1.3 + h * 90000.0), 0.0) * max(g.r, max(g.g, g.b)) * vec3(1.0, 0.97, 0.9);
    }
    colour = vec4(c + (hash(gl_FragCoord.xy + 0.5) - 0.5) / 255.0, 1.0);
}
