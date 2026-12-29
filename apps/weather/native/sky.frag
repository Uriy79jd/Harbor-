#version 300 es
// The sky and all that falls from it.
precision highp float;
precision highp sampler3D;
in vec2 at;
out vec4 color;
uniform sampler2D clouds;
uniform sampler3D noise;
uniform vec2 size;
uniform float seconds, cloud, rain, snow, fog, wind, storm, sun, moon, calm, bolt, bolt_seed;
uniform vec3 above, middle, below, sun_color, flash;
uniform vec4 ledge;             // left, right, height (from below), whether there is one
#define PI 3.14159265

float hash(float n) { return fract(sin(n * 127.1) * 43758.5453); }
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec2 hash2(vec2 p) { return vec2(hash(p), hash(p + 71.7)); }
float soft(vec2 p) { return texture(noise, vec3(p, seconds * 0.006)).b; }

// ---- behind the clouds
float stars(vec2 p) {
    float s = 0.0;
    for (int k = 0; k < 2; k++) {
        vec2 q = p * (k == 0 ? 17.0 : 34.0) + float(k) * 13.7, cell = floor(q), r = hash2(cell);
        float far = length(fract(q) - 0.2 - 0.6 * r), bright = pow(hash(cell + 5.3), 7.0);
        float twinkle = 0.72 + 0.28 * sin(seconds * (0.8 + 2.4 * r.x) + 40.0 * r.y);
        s += (smoothstep(0.075, 0.0, far) + 0.22 * smoothstep(0.28, 0.0, far) * bright) * bright * twinkle * (k == 0 ? 1.9 : 1.2);
    }
    return s;
}
float shooting(vec2 p) {
    float turn = floor(seconds / 11.0), t = fract(seconds / 11.0) * 11.0;
    if (t > 0.9) return 0.0;
    vec2 from = vec2(0.45 * hash(turn) - 0.05, 1.55 + 0.5 * hash(turn + 3.0)), way = normalize(vec2(-0.86, -0.42)), q = p - from - way * t * 0.75;
    float along = -dot(q, way), off = abs(dot(q, vec2(-way.y, way.x)));
    return smoothstep(0.0035, 0.0, off) * smoothstep(0.24, 0.0, along) * step(0.0, along) * smoothstep(0.9, 0.55, t);
}
vec3 moon_light(vec2 p, vec2 c, float dark) {
    const float R = 0.085;
    vec2 q = (p - c) / R; float r = length(q);
    vec3 light = vec3(0.72, 0.80, 1.0) * (0.20 * exp(-r * 0.55) + 0.05 * exp(-r * 0.16)) * (0.35 + 0.65 * sin(PI * moon));
    if (r < 1.03) {
        vec3 n = vec3(q, sqrt(max(0.0, 1.0 - r * r)));
        float turn = moon * 2.0 * PI; vec3 from = vec3(sin(turn), 0.12, -cos(turn));
        float day = smoothstep(-0.06, 0.22, dot(n, from));
        float seas = smoothstep(0.35, 0.75, texture(noise, vec3(q * 0.21 + 0.3, 0.37)).b), rough = texture(noise, vec3(q * 0.9, 0.7)).g;
        vec3 ground = vec3(1.0, 0.97, 0.90) * (1.02 - 0.34 * seas - 0.12 * rough);
        light = mix(light, ground * day + vec3(0.05, 0.07, 0.12), smoothstep(1.03, 0.97, r));
    }
    return light * dark;
}
vec3 sun_light(vec2 p, vec2 c, float day) {
    vec2 d = p - c; float r = length(d), turn = atan(d.y, d.x);
    float rays = 0.55 + 0.25 * sin(turn * 7.0 + seconds * 0.11) + 0.20 * sin(turn * 13.0 - seconds * 0.17);
    float g = 1.7 * smoothstep(0.075, 0.045, r) + 0.62 * exp(-r * 8.0) + 0.34 * exp(-r * 2.6) + 0.20 * rays * exp(-r * 2.2) * smoothstep(0.03, 0.22, r);
    vec3 light = sun_color * g;
    // what a lens makes of it: a few faint discs in a row
    vec2 line = vec2(0.02, 1.02) - c;
    for (int k = 1; k < 5; k++) {
        float f = float(k), far = length(p - c - line * (0.24 * f + 0.03 * sin(seconds * 0.13 + f))), wide = 0.030 + 0.026 * mod(f * 1.7, 2.3);
        light += mix(vec3(1.0, 0.86, 0.6), vec3(0.6, 0.85, 1.0), fract(f * 0.37)) * smoothstep(wide, wide * 0.82, far) * (0.018 + 0.032 * smoothstep(wide * 0.5, wide, far));
    }
    return light * day;
}
// ---- lightning: a line that wanders, with branches
float wander(float y, float seed, float fine) {
    float x = 0.0, a = 0.11, f = 2.3;
    for (int k = 0; k < 5; k++, a *= 0.52, f *= 2.17) { float i = floor(y * f), t = fract(y * f); x += a * (mix(hash(i + seed * 7.0 + float(k) * 19.0), hash(i + 1.0 + seed * 7.0 + float(k) * 19.0), t) - 0.5) * fine; }
    return x;
}
vec3 lightning(vec2 p, float top) {
    float x0 = 0.35 * (hash(bolt_seed) - 0.5), y = p.y, light = 0.0;
    float d = abs(p.x - x0 - wander(y, bolt_seed, 1.6) - (top - y) * 0.16 * (hash(bolt_seed + 2.0) - 0.5));
    float end = 0.72 + 0.35 * hash(bolt_seed + 4.0);
    light += (0.0021 / (d + 0.0011) + 0.010 / (d + 0.03)) * smoothstep(end, end + 0.12, y) * smoothstep(top + 0.05, top - 0.25, y);
    for (int k = 1; k < 4; k++) {
        float f = float(k), from = top - 0.22 * f - 0.16 * hash(bolt_seed + f), way = hash(bolt_seed + f * 5.0) > 0.5 ? 1.0 : -1.0, down = from - y;
        float bx = x0 + wander(from, bolt_seed, 1.6) + (top - from) * 0.16 * (hash(bolt_seed + 2.0) - 0.5) + way * down * 0.62 + wander(y, bolt_seed + f * 3.0, 1.2) - wander(from, bolt_seed + f * 3.0, 1.2);
        light += 0.0012 / (abs(p.x - bx) + 0.0014) * step(0.0, down) * smoothstep(0.34, 0.0, down) * 0.6;
    }
    return vec3(0.80, 0.86, 1.0) * min(light, 3.0) * bolt;
}
// ---- in front of the clouds
float streaks(vec2 p) {
    float s = 0.0;
    for (int k = 0; k < 4; k++) {
        float f = float(k), near = 1.0 - f / 4.0;                                       // the first layer is the nearest
        vec2 q = p; q.x += q.y * (wind * 0.42 + 0.03 * (f - 1.5));
        vec2 grid = vec2(mix(46.0, 17.0, near), mix(3.6, 1.35, near));
        float col = floor(q.x * grid.x), speed = mix(2.3, 3.9, near) * (0.85 + 0.3 * hash(col + f * 31.0));
        float v = q.y * grid.y + seconds * speed + 17.0 * hash(col * 1.7 + f * 9.0), row = floor(v), v1 = fract(v);
        float here = step(hash(vec2(col, row) + f * 57.0), 0.16 + 0.55 * rain), x = fract(q.x * grid.x) - 0.2 - 0.6 * hash(vec2(row, col));
        float wide = grid.x * mix(0.0011, 0.0024, near), len = mix(0.24, 0.38, near);
        s += here * smoothstep(wide, 0.0, abs(x)) * smoothstep(0.0, len, v1) * smoothstep(len + 0.05, len, v1) * mix(0.16, 0.50, near);
    }
    return s;
}
// Drops on the glass in front of it all: xy is how each bends the view, z where it catches the light.
vec3 one_size(vec2 p, float grid, float much, float runs, float layer) {
    vec2 q = p * grid; float t = seconds * 0.16;
    if (runs > 0.5) {
        // these run down, stop, run on, and leave small ones behind
        vec2 a = vec2(5.5, 1.0); q = p * vec2(a.x, 2.2) * grid * 0.2; float col = floor(q.x); q.y += t * 1.1 * (0.6 + 0.6 * hash(col + layer)) + 9.0 * hash(col * 3.1 + layer);
        vec2 cell = vec2(col, floor(q.y)), r = hash2(cell + layer), f = fract(q) - vec2(0.5, 0.0);
        if (r.x > much) return vec3(0.0);
        float life = fract(seconds * (0.05 + 0.05 * r.y) + r.x * 7.0), y = 0.5 + 0.38 * sin(6.283 * life + 0.6 * sin(6.283 * life)) , x = (r.y - 0.5) * 0.55 + 0.06 * sin(f.y * 11.0 + r.x * 40.0);
        vec2 d = (f - vec2(x, y)) * vec2(1.0, 2.5); float drop = smoothstep(0.17, 0.02, length(d));
        float trail = smoothstep(0.09, 0.0, abs(f.x - x)) * smoothstep(0.0, 0.05, f.y - y) * smoothstep(1.0, 0.3, f.y);
        vec2 b = vec2(f.x - x, (fract(f.y * 7.0) - 0.5) / 7.0 * 2.5); float beads = smoothstep(0.055, 0.01, length(b)) * trail * 1.3;
        return vec3(d * drop * 3.0 + b * beads * 6.0, drop + beads * 0.7);
    }
    vec2 cell = floor(q), r = hash2(cell + layer);
    float life = fract(seconds * (0.035 + 0.05 * r.y) + r.x), here = step(hash(cell + layer + 9.0), much) * smoothstep(0.0, 0.04, life) * smoothstep(1.0, 0.55, life);
    vec2 d = fract(q) - 0.25 - 0.5 * r; d.y *= 0.88; float wide = 0.09 + 0.15 * hash(cell + 3.0) , drop = smoothstep(wide, wide * 0.25, length(d)) * here;
    return vec3(d / wide * drop, drop);
}
vec3 on_glass(vec2 p) {
    float much = smoothstep(0.12, 1.0, rain);
    return one_size(p, 13.0, 0.10 + 0.34 * much, 0.0, 1.0) * 0.8 + one_size(p + 0.37, 27.0, 0.16 + 0.34 * much, 0.0, 2.0) * 0.55
        + one_size(p, 5.2, 0.62 * much, 1.0, 3.0) + one_size(p + 0.41, 8.1, 0.45 * much, 1.0, 4.0) * 0.8;
}
float flakes(vec2 p) {
    float s = 0.0;
    for (int k = 0; k < 6; k++) {
        float f = float(k), near = 1.0 - f / 6.0, grid = mix(19.0, 4.2, near * near);
        vec2 q = p; q.y += seconds * mix(0.045, 0.17, near); q.x += -seconds * wind * mix(0.05, 0.22, near) + 0.035 * sin(seconds * 0.5 + q.y * 5.0 + f * 2.0) * near;
        q = q * grid + f * 7.3; vec2 cell = floor(q), r = hash2(cell + f * 3.0);
        vec2 d = fract(q) - 0.25 - 0.5 * r - 0.08 * vec2(sin(seconds * (0.6 + r.x) + r.y * 20.0), 0.0);
        float wide = grid * mix(0.0022, 0.0125, near * near) * (0.6 + 0.7 * r.y), blur = near > 0.8 ? 0.0 : 0.35;
        s += step(hash(cell + f + 11.0), 0.22 + 0.62 * snow) * smoothstep(wide, wide * blur, length(d)) * mix(0.42, 0.88, near) * (near > 0.8 ? 0.62 : 1.0);
    }
    return s;
}

void main() {
    float ratio = size.x / size.y, tall = 1.0 / ratio;
    vec2 p = vec2(at.x - 0.5, at.y * tall), look = at;              // p counts in widths of the screen
    vec3 drops = rain > 0.01 ? on_glass(p) * (1.0 - 0.75 * calm) : vec3(0.0);
    look += drops.xy * vec2(-0.075, -0.075 * ratio);
    vec2 pl = vec2(look.x - 0.5, look.y * tall);

    float h = look.y;
    vec3 c = h > 0.55 ? mix(middle, above, smoothstep(0.55, 1.0, h)) : mix(below, middle, smoothstep(0.0, 0.55, h));
    float day = smoothstep(-0.12, 0.10, sun), dark = 1.0 - smoothstep(-0.22, 0.02, sun), hidden = smoothstep(0.45, 0.95, max(cloud, fog));
    vec4 veil = texture(clouds, clamp(look, 0.002, 0.998));
    // clouds are enlarged: take their neighbours along
    vec2 px = 1.3 / vec2(textureSize(clouds, 0));
    veil = 0.4 * veil + 0.15 * (texture(clouds, look + vec2(px.x, 0.0)) + texture(clouds, look - vec2(px.x, 0.0)) + texture(clouds, look + vec2(0.0, px.y)) + texture(clouds, look - vec2(0.0, px.y)));
    if (dark > 0.01) c += dark * (1.0 - hidden) * vec3(0.85, 0.92, 1.0) * (stars(pl) * smoothstep(0.15, 0.7, h) + shooting(pl)) * smoothstep(0.08, 0.09, length(pl - vec2(0.335, tall * 0.835)));
    vec2 light_at = vec2(0.33, tall * mix(0.62, 0.885, smoothstep(-0.05, 0.4, sun)));
    // towards its color, not only added: blue and a little light would be cyan
    vec3 lit = sun_light(pl, light_at, day * (1.0 - hidden)) * mix(1.0, 0.25, smoothstep(0.1, 0.8, veil.a)); float most = max(max(lit.r, lit.g), max(lit.b, 0.001));
    c = mix(c, max(c, lit / most), 1.0 - exp(-1.5 * most)) + lit * 0.22;
    if (dark > 0.01) c += moon_light(pl, vec2(0.335, tall * 0.835), dark * (1.0 - hidden));
    c = c * (1.0 - veil.a) + veil.rgb;
    float full = smoothstep(0.55, 0.95, cloud) * (1.0 - 0.6 * fog);
    if (full > 0.01) {
        // a closed ceiling: rolls of cloud, longer and flatter further down
        vec2 q = vec2(pl.x * mix(0.62, 0.36, h), pl.y * (1.30 - 0.20 * pl.y)) + vec2(-seconds * (0.004 + 0.012 * abs(wind)) * (wind < 0.0 ? -1.0 : 1.0), 0.0);
        float a = soft(q + 0.5), b = soft(q * 1.9 + 0.22 * vec2(a, -a)), e = soft(q * 4.3 + 0.18 * vec2(b, a)), rolls = a * 0.42 + b * 0.36 + e * 0.22;
        c *= mix(1.0, 0.52 + 1.05 * smoothstep(0.18, 0.80, rolls), full * mix(0.45, 1.0, smoothstep(0.0, 0.7, h)));
        c += flash * (0.05 + 0.42 * rolls) * full * smoothstep(0.1, 0.9, h);
    }
    if (bolt > 0.001) c += lightning(pl, tall);
    c += flash * 0.10;

    if (fog > 0.01) {
        // banks of it pass at three distances
        float f = 0.0;
        for (int k = 0; k < 3; k++) { float z = float(k); vec2 q = vec2(pl.x * (0.34 + 0.16 * z) - seconds * (0.006 + 0.005 * z) * (wind < 0.0 ? -1.0 : 1.0), pl.y * (0.85 + 0.3 * z) + z * 0.37); f += soft(q + 0.10 * soft(q * 2.0 + 0.5)) * (0.42 - 0.06 * z); }
        float thick = fog * smoothstep(0.18, 0.80, f + 0.34 * fog - 0.12 * h);
        c = mix(c, mix(below, middle, 0.35) * 0.55 + vec3(0.40, 0.42, 0.45) * (0.25 + 0.75 * day), thick * 0.86);
    }
    if (rain > 0.01) {
        c += vec3(0.70, 0.80, 0.94) * streaks(p) * (0.35 + 0.65 * max(day, 0.35)) * (1.0 - 0.55 * calm);
        float glint = drops.z * smoothstep(0.25, 0.95, drops.y * 1.5 + 0.35);
        c = c * (1.0 - 0.16 * drops.z) + vec3(0.85, 0.92, 1.0) * glint * 0.26;
    }
    if (snow > 0.01) c = mix(c, vec3(0.97, 0.985, 1.0) * mix(0.72, 1.0, day), clamp(flakes(p), 0.0, 1.0) * (1.0 - 0.5 * calm));

    if (ledge.w > 0.5 && at.x > ledge.x - 0.02 && at.x < ledge.y + 0.02) {
        float up = (at.y - ledge.z) * tall, x = (at.x - 0.5), ends = smoothstep(ledge.x + 0.045, ledge.x + 0.10, at.x) * smoothstep(ledge.y - 0.045, ledge.y - 0.10, at.x);
        if (rain > 0.01 && up > -0.004 && up < 0.07) {
            float s = 0.0;
            for (int k = 0; k < 3; k++) {
                // each splash: four droplets fly up and fall back
                float f = float(k), grid = 15.0 + 5.0 * f, cell = floor(x * grid + f * 0.4), turn = seconds * (1.9 + 0.35 * f) + 9.0 * hash(cell + f * 17.0), n = floor(turn), t = fract(turn);
                if (hash(vec2(cell, n) + f) > 0.25 + 0.65 * rain) continue;
                float mid = (cell + 0.3 + 0.4 * hash(vec2(n, cell)) - f * 0.4) / grid;
                for (int j = 0; j < 4; j++) {
                    vec2 r = hash2(vec2(cell * 4.0 + float(j), n)); vec2 fly = vec2((r.x - 0.5) * 0.075 * t, (0.085 + 0.10 * r.y) * t - 0.20 * t * t);
                    s += smoothstep(0.0034, 0.0008, length(vec2(x - mid, up) - fly)) * (1.0 - t);
                }
                s += 0.35 * smoothstep(0.022, 0.0, abs(x - mid)) * smoothstep(0.004, 0.0, abs(up)) * (1.0 - t);
            }
            c += vec3(0.85, 0.93, 1.0) * s * 0.75 * ends;
        }
        if (snow > 0.01) {
            float pile = (0.010 + 0.017 * texture(noise, vec3(x * 1.1, 0.2, 0.1)).b + 0.004 * sin(x * 31.0)) * (0.5 + snow) * ends;
            float in_it = smoothstep(0.0, 0.003, pile - up) * smoothstep(-0.012, -0.004, up);
            c = mix(c, mix(vec3(0.80, 0.87, 0.96), vec3(1.0), clamp(up / max(pile, 0.001), 0.0, 1.0)) * mix(0.75, 1.0, day), in_it * 0.96 * step(0.002, pile));
        }
    }
    // under the text it gets a little darker, and nothing burns out
    c *= 1.0 - calm * 0.22;
    c = min(c, vec3(1.0)) + (hash(gl_FragCoord.xy + fract(seconds) * 61.0) - 0.5) / 160.0;
    color = vec4(c, 1.0);
}
