/* Draws the sky of the weather app: clouds.frag into a small picture, then sky.frag over the whole screen. */
#include "sky.h"
#include "shaders.h"                /* made by build.sh: the two .frag files as text */
#include <GLES3/gl3.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum { N = 64 };                    /* the size of the noise cube */
static GLuint clouds, whole, noise, small, small_frame, nothing;
static int small_w, small_h; static double clouds_at; static float clouds_of[SKY_VALUES + 1];
static char wrong[600];

/* ---- noise that repeats, in a cube ---- */
static uint32_t mix(uint32_t x, uint32_t y, uint32_t z, uint32_t s) { uint32_t h = x * 73856093u ^ y * 19349663u ^ z * 83492791u ^ s * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; return h ^ h >> 16; }
static float part(uint32_t h) { return (float)(h >> 8) / 16777216.0f; }
/* how near the nearest of some scattered points is: billows */
static float billow(float x, float y, float z, int f, uint32_t s) {
    x *= (float)f, y *= (float)f, z *= (float)f;
    int X = (int)x, Y = (int)y, Z = (int)z; float best = 9;
    for (int k = -1; k < 2; k++) for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) {
        uint32_t h = mix((uint32_t)((X + i + f) % f), (uint32_t)((Y + j + f) % f), (uint32_t)((Z + k + f) % f), s);
        float dx = (float)(X + i) + part(h) - x, dy = (float)(Y + j) + part(h * 7919u) - y, dz = (float)(Z + k) + part(h * 104729u) - z, d = dx * dx + dy * dy + dz * dz;
        if (d < best) best = d;
    }
    best = 1 - sqrtf(best);
    return best < 0 ? 0 : best;
}
static float smooth(float x, float y, float z, int f, uint32_t s) {
    x *= (float)f, y *= (float)f, z *= (float)f;
    int X = (int)x, Y = (int)y, Z = (int)z; float a = x - (float)X, b = y - (float)Y, c = z - (float)Z, r = 0;
    a = a * a * (3 - 2 * a), b = b * b * (3 - 2 * b), c = c * c * (3 - 2 * c);
    for (int n = 0; n < 8; n++) r += part(mix((uint32_t)((X + (n & 1)) % f), (uint32_t)((Y + (n >> 1 & 1)) % f), (uint32_t)((Z + (n >> 2)) % f), s)) * (n & 1 ? a : 1 - a) * (n & 2 ? b : 1 - b) * (n & 4 ? c : 1 - c);
    return r;
}
static unsigned char byte(float v) { return (unsigned char)(v < 0 ? 0 : v > 1 ? 255 : v * 255); }
static unsigned char *make_noise(void) {
    unsigned char *b = malloc(N * N * N * 4), *q = b;
    if (b) for (int k = 0; k < N; k++) for (int j = 0; j < N; j++) for (int i = 0; i < N; i++, q += 4) {
        float x = (float)i / N, y = (float)j / N, z = (float)k / N;
        float s = smooth(x, y, z, 4, 1) * 0.5f + smooth(x, y, z, 8, 2) * 0.27f + smooth(x, y, z, 16, 3) * 0.15f + smooth(x, y, z, 32, 4) * 0.08f;
        float w = billow(x, y, z, 4, 5) * 0.6f + billow(x, y, z, 8, 6) * 0.27f + billow(x, y, z, 16, 7) * 0.13f;
        q[0] = byte((s * 0.55f + w * 0.75f - 0.18f) * 1.25f);
        q[1] = byte(billow(x, y, z, 6, 8) * 0.62f + billow(x, y, z, 12, 9) * 0.38f);
        q[2] = byte((s - 0.2f) * 1.6f), q[3] = 255;
    }
    return b;
}

/* ---- programs ---- */
static GLuint shader(GLenum kind, const char *text) {
    GLuint s = glCreateShader(kind); GLint ok = 0;
    glShaderSource(s, 1, &text, NULL), glCompileShader(s), glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, sizeof wrong - 1, NULL, wrong); if (!*wrong) strcpy(wrong, "a shader does not compile"); }
    return s;
}
static GLuint program(const char *text) {
    static const char over_all[] = "#version 300 es\nprecision highp float; out vec2 at; void main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0; at = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }";
    GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, over_all), f = shader(GL_FRAGMENT_SHADER, text); GLint ok = 0;
    glAttachShader(p, v), glAttachShader(p, f), glLinkProgram(p), glGetProgramiv(p, GL_LINK_STATUS, &ok), glDeleteShader(v), glDeleteShader(f);
    if (!ok && !*wrong) { glGetProgramInfoLog(p, sizeof wrong - 1, NULL, wrong); if (!*wrong) strcpy(wrong, "a program does not link"); }
    return p;
}
const char *sky_start(void) {
    *wrong = 0, small_w = small_h = 0;
    clouds = program(clouds_text), whole = program(sky_text);
    if (*wrong) return wrong;
    unsigned char *b = make_noise();
    if (!b) return "no memory";
    glGenTextures(1, &noise), glBindTexture(GL_TEXTURE_3D, noise), glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, N, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
    free(b);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT), glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT), glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
    glGenVertexArrays(1, &nothing), glGenTextures(1, &small), glGenFramebuffers(1, &small_frame);
    return glGetError() ? "OpenGL refused something" : NULL;
}
void sky_end(void) {
    glDeleteProgram(clouds), glDeleteProgram(whole), glDeleteTextures(1, &noise), glDeleteTextures(1, &small), glDeleteFramebuffers(1, &small_frame), glDeleteVertexArrays(1, &nothing);
}

/* ---- colours ---- */
typedef struct { float r, g, b; } rgb;
static float step(float a, float b, float x) { x = (x - a) / (b - a); x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
static rgb between(rgb a, rgb b, float t) { return (rgb){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
static void set(GLuint p, const char *name, float v) { glUniform1f(glGetUniformLocation(p, name), v); }
static void set3(GLuint p, const char *name, rgb c) { glUniform3f(glGetUniformLocation(p, name), c.r, c.g, c.b); }

/* When lightning strikes: every few seconds, by a rule, so that nothing has to be remembered. Returns its light; *shown is the bolt's own. */
static float strike(double seconds, float much, float *seed, float *shown) {
    double every = 7.5 - 4 * much; uint32_t n = (uint32_t)(seconds / every); float t = (float)(seconds - n * every) - 2 * part(mix(n, 1, 2, 3));
    *seed = 1 + 90 * part(mix(n, 4, 5, 6)), *shown = 0;
    if (much < 0.01f || t < 0 || t > 1.1f) return 0;
    float light = expf(-t * 9) + (t > 0.13f ? 0.85f * expf(-(t - 0.13f) * 6) : 0) + (t > 0.32f ? 0.45f * expf(-(t - 0.32f) * 5) : 0);
    if (mix(n, 7, 8, 9) % 4) *shown = light > 1 ? 1 : light;         /* every fourth stays inside the clouds */
    return light * much;
}

void sky_draw(int w, int h, double seconds, const float *v) {
    float cloud = v[SKY_CLOUD], sun = v[SKY_SUN], day = step(-0.16f, 0.16f, sun), dusk = expf(-powf(sun / 0.17f, 2)) , storm = v[SKY_THUNDER], wet = fmaxf(v[SKY_RAIN], v[SKY_SNOW] * 0.6f);
    float grey = step(0.45f, 0.95f, cloud) * 0.97f; if (grey < v[SKY_FOG] * 0.8f) grey = v[SKY_FOG] * 0.8f;
    float gloom = fminf(1, wet * 0.65f + storm * 0.5f);
    dusk *= 1 - grey * 0.75f;
    rgb above = between((rgb){ .012f, .025f, .085f }, (rgb){ .070f, .410f, .840f }, day), middle = between((rgb){ .035f, .070f, .200f }, (rgb){ .255f, .610f, .970f }, day), below = between((rgb){ .065f, .115f, .285f }, (rgb){ .200f, .440f, .930f }, day);
    above = between(above, (rgb){ .165f, .215f, .470f }, dusk * 0.8f), middle = between(middle, (rgb){ .890f, .480f, .400f }, dusk * 0.85f), below = between(below, (rgb){ .420f, .270f, .480f }, dusk * 0.8f);
    rgb dull_above = between((rgb){ .040f, .052f, .085f }, between((rgb){ .400f, .485f, .590f }, (rgb){ .150f, .195f, .270f }, gloom), day), dull_below = between((rgb){ .075f, .095f, .145f }, between((rgb){ .490f, .585f, .690f }, (rgb){ .215f, .280f, .375f }, gloom), day);
    above = between(above, dull_above, grey), middle = between(middle, between(dull_above, dull_below, 0.55f), grey), below = between(below, dull_below, grey);
    rgb lit = between(between((rgb){ .235f, .285f, .415f }, (rgb){ 1.03f, 1.02f, 1.01f }, day), (rgb){ 1.04f, .700f, .520f }, dusk * 0.8f);
    rgb shade = between(between((rgb){ .045f, .062f, .120f }, (rgb){ .500f, .660f, .890f }, day), (rgb){ .420f, .270f, .420f }, dusk * 0.8f);
    lit = between(lit, between((rgb){ .150f, .175f, .230f }, between((rgb){ .800f, .840f, .890f }, (rgb){ .440f, .500f, .580f }, gloom), day), grey);
    shade = between(shade, between((rgb){ .040f, .050f, .078f }, between((rgb){ .450f, .520f, .610f }, (rgb){ .130f, .165f, .225f }, gloom), day), grey);
    float seed, shown, light = strike(seconds, storm, &seed, &shown); rgb flash = { light * .72f, light * .80f, light };
    float t = (float)fmod(seconds, 3600);                           /* few enough digits for the processor of the graphics */

    GLint into; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &into);
    int smaller = w > 800 ? 3 : 2, sw = (w + smaller - 1) / smaller, sh = (h + smaller - 1) / smaller;
    if (sw != small_w || sh != small_h) {
        glBindTexture(GL_TEXTURE_2D, small), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sw, sh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, small_frame), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, small, 0);
        small_w = sw, small_h = sh, clouds_at = -1;
    }
    glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glDisable(GL_SCISSOR_TEST), glDisable(GL_CULL_FACE), glBindVertexArray(nothing);
    glActiveTexture(GL_TEXTURE1), glBindTexture(GL_TEXTURE_3D, noise), glActiveTexture(GL_TEXTURE0);

    /* Clouds are most of the work and drift a few points a second: ten times a second is enough, unless something else about them changes. */
    float of[SKY_VALUES + 1]; memcpy(of, v, sizeof(float) * SKY_VALUES), of[SKY_LEDGE] = of[SKY_LEFT] = of[SKY_RIGHT] = of[SKY_CALM] = 0, of[SKY_VALUES] = light;
    for (int i = 0; i < SKY_LEDGE; i++) of[i] = roundf(of[i] * 500);
    bool fresh = clouds_at >= 0 && seconds >= clouds_at && seconds - clouds_at < 0.1 && !memcmp(of, clouds_of, sizeof of);
    if (!fresh) glBindFramebuffer(GL_FRAMEBUFFER, small_frame), glViewport(0, 0, sw, sh), clouds_at = seconds, memcpy(clouds_of, of, sizeof of);
    if (fresh) { }
    else if (cloud > 0.01f) {
        glUseProgram(clouds), glUniform1i(glGetUniformLocation(clouds, "noise"), 1);
        set(clouds, "seconds", t), set(clouds, "ratio", (float)w / (float)h), set(clouds, "cloud", cloud), set(clouds, "wind", v[SKY_WIND]), set(clouds, "storm", storm), set(clouds, "fog", v[SKY_FOG]);
        set3(clouds, "sun_way", (rgb){ .52f, .70f, -.49f }), set3(clouds, "lit", lit), set3(clouds, "shade", shade), set3(clouds, "flash", flash);
        glUniform2f(glGetUniformLocation(clouds, "flash_at"), 0.25f + 0.5f * (seed - floorf(seed)), 0.8f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    } else glClearColor(0, 0, 0, 0), glClear(GL_COLOR_BUFFER_BIT);

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)into), glViewport(0, 0, w, h);
    glUseProgram(whole), glBindTexture(GL_TEXTURE_2D, small), glUniform1i(glGetUniformLocation(whole, "clouds"), 0), glUniform1i(glGetUniformLocation(whole, "noise"), 1);
    glUniform2f(glGetUniformLocation(whole, "size"), (float)w, (float)h);
    set(whole, "seconds", t), set(whole, "cloud", cloud), set(whole, "rain", v[SKY_RAIN]), set(whole, "snow", v[SKY_SNOW]), set(whole, "fog", v[SKY_FOG]), set(whole, "wind", v[SKY_WIND]);
    set(whole, "sun", sun), set(whole, "moon", v[SKY_MOON]), set(whole, "calm", v[SKY_CALM]), set(whole, "bolt", shown), set(whole, "bolt_seed", seed);
    set3(whole, "above", above), set3(whole, "middle", middle), set3(whole, "below", below), set3(whole, "flash", flash);
    set3(whole, "sun_color", between((rgb){ 1.0f, .93f, .76f }, (rgb){ 1.0f, .62f, .34f }, dusk));
    glUniform4f(glGetUniformLocation(whole, "ledge"), v[SKY_LEFT], v[SKY_RIGHT], 1 - v[SKY_LEDGE], v[SKY_LEDGE] > 0 ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
