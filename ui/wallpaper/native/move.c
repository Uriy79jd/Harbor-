/* The motion: a net of springs over the screen that a finger pushes, layers that float, and grains in the wind. See move.h. */
#include "move.h"

moving move;
float move_sources[SOURCES][8];
static float speed[GY][GX][2];
static float grain_v[GRAINS][2], grain_age[GRAINS], grain_life[GRAINS], grain_size[GRAINS], grain_cover[GRAINS];
static int glass, layers, sources, down; static unsigned seed = 7;
static float wind[2], fx, fy, tx, ty, ux, uy, press, lean[2], lean_v[2], apart, apart_v, turn, turn_to, quiet, life, left, debt;

static float root(float x) { return __builtin_sqrtf(x); }
static float whole(float x) { return __builtin_floorf(x); }
static float clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float fade(float x) { x = 1 - x / 16; if (x < 0) return 0; x *= x, x *= x, x *= x; return x * x; }     /* e to the power of -x */
static float wave(float x) {                                                                                  /* sine */
    x = x * 0.15915494f; x -= whole(x + 0.5f); float y = 8 * x - 16 * x * (x < 0 ? -x : x); return y * (0.775f + 0.225f * (y < 0 ? -y : y));
}
static float chance(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) / 16777216.0f; }

void move_start(int g, int n, int s, float wx, float wy) {
    __builtin_memset(&move, 0, sizeof move), __builtin_memset(speed, 0, sizeof speed), __builtin_memset(grain_life, 0, sizeof grain_life);
    glass = g, layers = n, sources = s > SOURCES ? SOURCES : s, down = 0, press = lean[0] = lean[1] = lean_v[0] = lean_v[1] = apart = apart_v = ux = uy = left = debt = 0;
    float q = root(wx * wx + wy * wy); wind[0] = q > 0 ? wx / q : 0, wind[1] = q > 0 ? wy / q : 0;
    turn = turn_to = -2.2f, quiet = 0, life = 1, fx = tx = 0.5f, fy = ty = 1;
}
void move_touch(float x, float y, int d) {
    if (d && !down) fx = x, fy = y, ux = uy = 0;
    tx = x, ty = y, down = d, quiet = 0;
}
void move_wake(float much) {
    quiet = 0;
    if (glass) { apart = 0.115f * much, apart_v = 0, turn = turn_to - 2.6f * much; return; }
    for (int j = 0; j < GY; j++) for (int i = 0; i < GX; i++) {
        float x = (float)i * CELL, y = (float)j * CELL, s = much * (0.34f + 0.22f * wave(5 * x + 2.3f * y) + 0.14f * wave(11 * y - 7 * x));
        speed[j][i][0] += wind[0] * s, speed[j][i][1] += wind[1] * s;
    }
    debt += 260 * much;
}

static void net(float t) {
    float stiff = glass ? 95 : 5.5f, drag = glass ? 5.5f : 5.2f, tie = glass ? 620 : 70, most = glass ? 0.085f : 0.15f;
    float reach = glass ? 0.17f : 0.115f, u = root(ux * ux + uy * uy);
    static float next[GY][GX][2];
    for (int j = 0; j < GY; j++) for (int i = 0; i < GX; i++) {
        float (*f)[4] = move.field[j]; int a = i ? i - 1 : i, b = i < GX - 1 ? i + 1 : i, c = j ? j - 1 : j, d = j < GY - 1 ? j + 1 : j;
        float x = (float)(i - 1) * CELL - fx, y = (float)(j - 1) * CELL - fy, r2 = (x * x + y * y) / (reach * reach), w = r2 < 15 ? fade(r2) * press : 0;
        float pull[2] = { 0, 0 };
        if (glass) pull[0] = (x * 0.72f * w - f[i][0] * w) * 420 + ux * w * 3, pull[1] = (y * 0.72f * w - f[i][1] * w) * 420 + uy * w * 3;
        else if (w > 0) { float out = 1 / (root(x * x + y * y) + 0.02f), k = 0.55f + u * 1.2f; pull[0] = (ux * 5.5f + x * out * k) * w, pull[1] = (uy * 5.5f + y * out * k) * w; }
        for (int k = 0; k < 2; k++) {
            float at = f[i][k], near = f[a][k] + f[b][k] + move.field[c][i][k] + move.field[d][i][k] - 4 * at;
            float v = speed[j][i][k] + t * (pull[k] - stiff * at + tie * near); v /= 1 + drag * t;
            speed[j][i][k] = v, next[j][i][k] = clamp(at + t * v, -most, most);
        }
        f[i][3] += t * (w * (1.0f - f[i][3]) * 9 - f[i][3] * 1.9f);
    }
    for (int j = 0; j < GY; j++) for (int i = 0; i < GX; i++) move.field[j][i][0] = next[j][i][0], move.field[j][i][1] = next[j][i][1];
}
static void fly(int from, float push) {                                     /* lets one grain go */
    int k = 0; while (k < GRAINS && grain_life[k] > 0) k++;
    if (k == GRAINS) return;
    const float *s = move_sources[from]; float *g = move.grain[k];
    int i = (int)clamp(s[0] / CELL + 1.5f, 0, GX - 1), j = (int)clamp(s[1] / CELL + 1.5f, 0, GY - 1);
    g[0] = s[0] + move.field[j][i][0], g[1] = s[1] + move.field[j][i][1], g[4] = s[4], g[5] = s[5], g[6] = s[6];
    float q = 0.05f + 0.16f * chance();
    grain_v[k][0] = wind[0] * q + (ux * push + (chance() - 0.5f) * 0.25f * push), grain_v[k][1] = wind[1] * q + (uy * push + (chance() - 0.5f) * 0.25f * push);
    grain_age[k] = 0, grain_life[k] = 1.8f + 2.6f * chance(), grain_size[k] = 1.3f + 1.9f * chance() * chance(), grain_cover[k] = 0.55f + 0.45f * chance();
    if (k >= move.grains) move.grains = k + 1;
}
static int grains(float t) {
    int alive = 0; float u = root(ux * ux + uy * uy);
    if (sources) {
        debt += t * 85 * life;
        for (int n = 0; debt >= 1 && n < 60; n++, debt -= 1) { int s = (int)(chance() * (float)sources); if (move_sources[s][2] > 0.25f + 0.5f * chance()) fly(s, 0); }
        if (press > 0.3f && u > 0.12f) for (int n = 0; n < 70; n++) {
            int s = (int)(chance() * (float)sources); float x = move_sources[s][0] - fx, y = move_sources[s][1] - fy;
            if (x * x + y * y < 0.012f) fly(s, 0.35f + 0.5f * chance());
        }
    }
    for (int k = 0; k < move.grains; k++) {
        float *g = move.grain[k];
        if (grain_life[k] <= 0) { g[3] = 0; continue; }
        grain_age[k] += t; float a = grain_age[k] / grain_life[k];
        if (a >= 1) { grain_life[k] = 0, g[3] = 0; continue; }
        alive++;
        float s1 = wave(6.1f * g[1] + 0.7f * move.phase + (float)k * 0.05f) + 0.6f * wave(13 * g[0] - 5 * g[1] + 1.1f * move.phase), s2 = wave(5.3f * g[0] - 0.6f * move.phase + (float)k * 0.07f);
        float to_x = wind[0] * 0.13f + 0.055f * s1, to_y = wind[1] * 0.13f + 0.045f * s2, k1 = t * 1.7f;
        grain_v[k][0] += (to_x - grain_v[k][0]) * k1, grain_v[k][1] += (to_y - grain_v[k][1]) * k1;
        if (press > 0.05f) { float x = g[0] - fx, y = g[1] - fy, w = fade((x * x + y * y) / 0.012f) * press * t * 9; grain_v[k][0] += (ux * 0.8f + x * 6) * w, grain_v[k][1] += (uy * 0.8f + y * 6) * w; }
        g[0] += grain_v[k][0] * t, g[1] += grain_v[k][1] * t;
        g[2] = grain_size[k] * (1 - 0.35f * a), g[3] = grain_cover[k] * clamp(a * 9, 0, 1) * clamp((1 - a) * 2.2f, 0, 1);
    }
    while (move.grains && grain_life[move.grains - 1] <= 0) move.grains--;
    return alive;
}

int move_step(float seconds) {
    left += clamp(seconds, 0, 0.1f); float most = 0; int alive = 0, steps = 0;
    for (const float t = 1 / 120.0f; left >= t; left -= t, steps++) {
        quiet += t; life += ((quiet < 25 ? 1.0f : 0.0f) - life) * t * (quiet < 25 ? 2.0f : 0.5f);
        move.phase += t * life;
        float k = t * 24; float ox = fx, oy = fy; fx += (tx - fx) * k, fy += (ty - fy) * k;
        ux += ((fx - ox) / t - ux) * t * 20, uy += ((fy - oy) / t - uy) * t * 20;
        float u = root(ux * ux + uy * uy); if (u > 2.6f) ux *= 2.6f / u, uy *= 2.6f / u;
        press += ((down ? 1.0f : 0.0f) - press) * t * (down ? 14.0f : 9.0f);
        net(t);
        float to[2] = { (fx - 0.5f) * press, (fy - 1.08f) * 0.6f * press };
        for (int i = 0; i < 2; i++) lean_v[i] += t * ((to[i] - lean[i]) * 30 - lean_v[i] * 7), lean[i] += t * lean_v[i];
        apart_v += t * (-apart * 26 - apart_v * 6.2f), apart += t * apart_v;
        if (down) { /* the light stands on the finger's side */
            float x = fx - 0.5f, y = fy - 1.3f, q = root(x * x + y * y) + 1e-4f; x /= q, y /= q;
            float s = wave(turn_to), c = wave(turn_to + 1.5707963f), across = c * y - s * x, along = c * x + s * y;
            turn_to += t * 5 * (along < 0 ? (across < 0 ? -1.0f : 1.0f) : across);
        }
        turn_to += t * 0.10f * life; turn += (turn_to - turn) * t * 2.2f;
    }
    if (steps) {
        float t = (float)steps / 120;
        alive = grains(t);
        for (int j = 0; j < GY; j++) for (int i = 0; i < GX; i++) {
            int a = i ? i - 1 : i, b = i < GX - 1 ? i + 1 : i, c = j ? j - 1 : j, d = j < GY - 1 ? j + 1 : j;
            move.field[j][i][2] = -(move.field[j][b][0] - move.field[j][a][0] + move.field[d][i][1] - move.field[c][i][1]) / (2 * CELL);
            float s = speed[j][i][0] * speed[j][i][0] + speed[j][i][1] * speed[j][i][1]; if (s > most) most = s;
        }
    } else most = 1;
    for (int i = 0; i < layers; i++) {
        float deep = (float)(i + 1) / (float)layers, side = i & 1 ? 1.0f : -1.0f;
        move.offset[i][0] = (glass ? 0.010f : 0.004f) * wave(0.31f * move.phase + 2.1f * (float)i) - lean[0] * (glass ? 0.045f : 0.022f) * deep + apart * side * 0.8f;
        move.offset[i][1] = (glass ? 0.012f : 0.004f) * wave(0.23f * move.phase + 1.3f + 1.7f * (float)i) - lean[1] * (glass ? 0.045f : 0.022f) * deep + apart * side;
    }
    move.light[0] = wave(turn + 1.5707963f), move.light[1] = wave(turn);
    if (press > 0.01f || most > 2e-4f || apart * apart + apart_v * apart_v > 1e-6f) return 2;
    return life > 0.004f || alive ? 1 : 0;
}
