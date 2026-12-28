#include "gfx.h"
#include "sys.h"
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

float W, H, PX;
bool moving_picture;
State now;
Light light;
bool choice_effects = true;

const Palette palettes[wallpapers] = {
    { { .100f, .180f, .370f }, { .400f, .480f, .680f }, { .985f, .700f, .540f }, { 1.f, .86f, .66f }, { .040f, .095f, .200f }, .085f, .050f, 1, 0 },
    { { .040f, .250f, .560f }, { .160f, .520f, .860f }, { .660f, .880f, .980f }, { 1.f, .98f, .92f }, { .010f, .120f, .330f }, .400f, .042f, 1, 0 },
    { { .120f, .075f, .250f }, { .470f, .180f, .400f }, { .990f, .470f, .310f }, { 1.f, .74f, .46f }, { .060f, .030f, .125f }, .052f, .064f, 1, 0 },
    { { .008f, .020f, .060f }, { .040f, .085f, .190f }, { .150f, .260f, .440f }, { .90f, .94f, 1.f }, { .004f, .012f, .038f }, .330f, .034f, 1, 0 },
    { { .100f, .180f, .370f }, { .400f, .480f, .680f }, { .985f, .700f, .540f }, { 1.f, .86f, .66f }, { .040f, .095f, .200f }, .085f, .050f, 1, 0 },
    { { .150f, .060f, .420f }, { .420f, .200f, .860f }, { .980f, .420f, .640f }, { 1.f, .82f, .72f }, { .070f, .030f, .250f }, .085f, .050f, 1, 1 },
    { { .020f, .170f, .180f }, { .050f, .420f, .380f }, { .780f, .900f, .480f }, { 1.f, .97f, .74f }, { .010f, .085f, .110f }, .085f, .050f, 1, 0 },
    { { .070f, .080f, .100f }, { .200f, .220f, .260f }, { .560f, .600f, .660f }, { 1.f, .98f, .95f }, { .030f, .035f, .045f }, .085f, .050f, 1, 0 },
};

Palette blend(const Palette &a, const Palette &b, float t)
{
    Palette p;
    const float *x = a.top, *y = b.top;
    float *o = p.top;
    for (size_t i = 0; i < sizeof p / sizeof(float); i++) o[i] = x[i] + (y[i] - x[i]) * t;
    return p;
}

/* ---- programs ---- */

static const char *const head = "#version 300 es\nprecision highp float; precision highp int;\n";
static const char *const uniforms =
    "uniform vec4 SCREEN, LOOK, MORE, SUN, DEEP, R[4]; uniform vec3 TOP, MID, LOW; uniform vec4 WALL; uniform sampler2D PHOTO;\n"
    "#define CTX\n#define CTX_\n#define RIPPLE(i) R[i]\n";
static const char *const core =
#include "light.inc"
    ;
/* Every quad is given in points: where it is, and the frame that hides what is outside of it. */
static const char *const quad_vertex =
    "uniform vec4 RECT; uniform vec2 SIZE; out vec2 at;\n"
    "void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1); at = mix(RECT.xy, RECT.zw, c); gl_Position = vec4(at / SIZE * vec2(2., -2.) + vec2(-1., 1.), 0., 1.); }\n";
static const char *const frame =
    "uniform vec4 FRAME; uniform float FRAME_R, SCALE; in vec2 at; out vec4 o;\n"
    "float inside(vec2 p) { return clamp(.5 - box(p - FRAME.xy - FRAME.zw * .5, FRAME.zw * .5, FRAME_R) * SCALE, 0., 1.); }\n";
static const char *const scene_fragment =
    "uniform vec4 PART; uniform vec4 HOLE; uniform float HOLE_R;\n"        /* origin of the part and points per point; the frame it stands in */
    "void main() { vec2 p = PART.xy + (at - HOLE.xy) * PART.z; vec3 c = clamp(scene(p / SCREEN.x, LOOK.y), 0., 1.) + (hash(gl_FragCoord.xy) - .5) / 200.;\n"
    "  float a = LOOK.w * inside(at) * (HOLE_R < 0. ? 1. : clamp(.5 - box(at - HOLE.xy - HOLE.zw * .5, HOLE.zw * .5, HOLE_R) * SCALE, 0., 1.)); o = vec4(c * a, a); }\n";
static const char *const glass_fragment =
    "uniform vec4 PANE, SHAPE, TINT, PART; uniform float GLOW;\n"
    "void main() { vec2 q = PART.xy + at * PART.z; vec4 c = pane((at - PANE.xy) * PART.z, PANE.zw * PART.z, SHAPE.x * PART.z, q, SHAPE.y, SHAPE.w, TINT, SHAPE.z, GLOW);\n"
    "  o = (c + vec4(vec3((hash(gl_FragCoord.xy) - .5) / 200.) * c.w, 0.)) * inside(at); }\n";
/* Shapes and letters, many at a time. what: 0 box, 1 letter, 2 outline, 3 arc, 4 line, 5 glow. */
static const char *const lens_fragment =
    "uniform vec4 PANE, SHAPE, TINT, AREA; uniform float GLOW; uniform sampler2D BEHIND;\n"
    "vec3 seen(vec2 p, float blur) { vec2 k = AREA.zw; vec2 q = clamp(p - AREA.xy, vec2(1.), AREA.zw - 1.); q.y = AREA.w - q.y; if (blur < .3) return textureLod(BEHIND, q / 1024. * SHAPE.w, 0.).rgb;\n"
    "  float l = max(log2(blur * SHAPE.w * .55), 0.); vec3 c = textureLod(BEHIND, q / 1024. * SHAPE.w, l).rgb; float w = 1.;\n"
    "  for (int i = 0; i < 10; i++) { float a = float(i) * 2.39996, r = blur * sqrt((float(i) + .5) / 10.); vec2 t = clamp(q + r * vec2(cos(a), sin(a)), vec2(1.), k - 1.); c += textureLod(BEHIND, t / 1024. * SHAPE.w, l).rgb; w += 1.; }\n"
    "  return c / w; }\n"
    "void main() { vec2 local = at - PANE.xy, b = PANE.zw; float r = SHAPE.x, d = box(local, b, r), under = shadow(local, b, r) * LOOK.z; if (d > 1.) { o = vec4(0., 0., 0., under * LOOK.w * (1. - smoothstep(22., 30., d))) * inside(at); return; }\n"
    "  vec2 e = vec2(.75, 0.), n = vec2(box(local + e.xy, b, r) - box(local - e.xy, b, r), box(local + e.yx, b, r) - box(local - e.yx, b, r)); n = n / (length(n) + 1e-4);\n"
    "  float small = min(b.x, b.y); vec2 g = lens(d, min(small * .92, 26.), min(small * .85, 30.)) * SHAPE.z; float blur = SHAPE.y * mix(.25, 1., clamp(-d / 16., 0., 1.));\n"
    "  vec2 q = at - n * g.x - local * .05 * SHAPE.z, s = n * g.x * .08; vec3 c = vec3(seen(q - s, blur).x, seen(q, blur).y, seen(q + s, blur).z);\n"
    "  c = mix(c, TINT.rgb, TINT.a); c = shining(c, d, n, at, vec2(SCREEN.x * .7, -60.), SHAPE.z, 1.); c += vec3(GLOW) * (.03 + .11 * exp(-dot(local / b, local / b) * 1.6));\n"
    "  float a = 1. - smoothstep(-.5, .5, d); o = vec4(clamp(c, 0., 1.) * a * LOOK.w, mix(under, 1., a) * LOOK.w) * inside(at); }\n";
static const char *const item_vertex =
    "layout(location=0) in vec4 rect; layout(location=1) in vec4 extra; layout(location=2) in vec4 c0; layout(location=3) in vec4 c1; layout(location=4) in vec4 clip; layout(location=5) in vec4 what;\n"
    "uniform vec2 SIZE; out vec2 at, uv; out vec4 color; flat out vec4 f_rect, f_extra, f_clip, f_what;\n"
    "void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1); float room = what.z == 1. || what.z == 7. ? 0. : 1.; at = rect.xy - room + (rect.zw + 2. * room) * c;\n"
    "  uv = mix(extra.xy, extra.zw, c); color = mix(c0, c1, c.y); f_rect = rect; f_extra = extra; f_clip = clip; f_what = what;\n"
    "  gl_Position = vec4(at / SIZE * vec2(2., -2.) + vec2(-1., 1.), 0., 1.); }\n";
static const char *const item_fragment =
    "uniform sampler2D LETTERS, BEHIND; uniform float SCALE; in vec2 at, uv; in vec4 color; flat in vec4 f_rect, f_extra, f_clip, f_what; out vec4 o;\n"
    "float box(vec2 p, vec2 b, float r) { r = min(r, min(b.x, b.y)); vec2 q = abs(p) - b + r, m = max(q, 0.); float n = r > min(b.x, b.y) - .5 ? 2. : 2.5;\n"
    "  return min(max(q.x, q.y), 0.) + pow(pow(m.x, n) + pow(m.y, n) + 1e-6, 1. / n) - r; }\n"
    "void main() { int k = int(f_what.z); vec2 h = f_rect.zw * .5, p = at - f_rect.xy - h; float a;\n"
    "  if (k == 1) a = clamp((texture(LETTERS, uv).r * 255. - 128.) / 127. * f_what.w + .5, 0., 1.);\n"
    "  else if (k == 0) a = clamp(.5 - box(p, h, f_what.x) * SCALE, 0., 1.);\n"
    "  else if (k == 2) a = clamp(.5 - (abs(box(p, h, f_what.x) + f_what.w * .5) - f_what.w * .5) * SCALE, 0., 1.);\n"
    "  else if (k == 3) { float r = h.x - f_what.w * .5, t = atan(p.x, -p.y) / 6.2831853; t = fract(t - f_extra.x); float d = abs(length(p) - r) - f_what.w * .5;\n"
    "    if (f_extra.y < 1. && t > f_extra.y) { vec2 e0 = r * vec2(sin(f_extra.x * 6.2831853), -cos(f_extra.x * 6.2831853)); float b = (f_extra.x + f_extra.y) * 6.2831853; vec2 e1 = r * vec2(sin(b), -cos(b));\n"
    "      d = min(length(p - e0), length(p - e1)) - f_what.w * .5; } a = f_extra.y <= 0. ? 0. : clamp(.5 - d * SCALE, 0., 1.); }\n"
    "  else if (k == 4) { vec2 u = at - f_extra.xy, v = f_extra.zw - f_extra.xy; float d = length(u - v * clamp(dot(u, v) / max(dot(v, v), 1e-4), 0., 1.)) - f_what.w * .5; a = clamp(.5 - d * SCALE, 0., 1.); }\n"
    "  else if (k == 7) { vec4 e = texture(BEHIND, uv); a = e.a * color.a * clamp(.5 - box(at - f_clip.xy - f_clip.zw * .5, f_clip.zw * .5, f_what.y) * SCALE, 0., 1.); o = vec4(e.rgb * a, a); return; }\n"
    "  else if (k == 6) { float d = length(p) / h.x; a = d >= 1. ? 0. : pow(1. - d, 2.) * .55 + smoothstep(.22, .12, d); o = vec4(color.rgb * a * color.a, 0.); return; }\n"
    "  else { float d = length(p) / h.x; a = d >= 1. ? 0. : pow(1. - d, 2.4); }\n"
    "  a *= color.a * clamp(.5 - box(at - f_clip.xy - f_clip.zw * .5, f_clip.zw * .5, f_what.y) * SCALE, 0., 1.); o = vec4(color.rgb * a, a); }\n";

static const char *const digits_fragment =
    "uniform vec4 PANE, PART, SHAPE; uniform sampler2D LETTERS;\n"          /* the letter's box in points, its place in the picture, reach and strength */
    "float sd(vec2 uv) { return (.50196 - texture(LETTERS, uv).r) * 2.008 * SHAPE.x; }\n"
    "void main() { vec2 per = PART.zw / PANE.zw, uv = PART.xy + (at - PANE.xy) * per; float d = sd(uv); if (d > 6.) { o = vec4(0.); return; }\n"
    "  vec2 e = vec2(1.1, 0.), n = vec2(sd(uv + e.xy * per) - sd(uv - e.xy * per), sd(uv + e.yx * per) - sd(uv - e.yx * per)); n = n / (length(n) + 1e-3);\n"
    "  float wide = SCREEN.x, soft = max(.16, LOOK.y); vec2 g = lens(d, 8., 15.) * SHAPE.y, q = at - n * g.x * 1.6, s = n * g.x * .10;\n"
    "  vec3 c = vec3(scene((q - s) / wide, soft).x, scene(q / wide, soft).y, scene((q + s) / wide, soft).z);\n"
    "  c = mix(c, vec3(1.), .46 + .10 * smoothstep(0., -7., d)); c = shining(c, d, n, at, sunPlace(SCREEN.y / SCREEN.x) * wide, SHAPE.y * 1.15, 1.);\n"
    "  float a = clamp(.5 - d * SCALE, 0., 1.), under = exp(-max(d, 0.) / 2.6) * .16; o = vec4(clamp(c, 0., 1.) * a, mix(under, 1., a)) * SHAPE.w * inside(at); }\n";
static const char *const blur_fragment =
    "uniform sampler2D LETTERS; uniform vec4 PART; in vec2 at; out vec4 o;\n"          /* the step between two samples; the part that is used */
    "void main() { vec2 u = at / PART.zw; vec3 c = vec3(0.); float all = 0.; for (int i = -7; i <= 7; i++) { float w = exp(-float(i * i) / 22.); c += texture(LETTERS, clamp(u + PART.xy * float(i), vec2(.002), vec2(.998))).rgb * w; all += w; } o = vec4(c / all, 1.); }\n";
static const char *const soft_fragment =
    "uniform sampler2D LETTERS; uniform vec4 TINT, SHAPE; in vec2 at; out vec4 o; uniform vec4 PART;\n"
    "float grain(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
    "void main() { vec3 c = texture(LETTERS, vec2(at.x / PART.z, 1. - at.y / PART.w)).rgb; float g = dot(c, vec3(.3, .59, .11)); c = clamp(mix(vec3(g), c, SHAPE.x), 0., 1.); c = mix(c, TINT.rgb, TINT.a);\n"
    "  c += (grain(gl_FragCoord.xy) - .5) / 160.; o = vec4(c, 1.) * SHAPE.w; }\n";
static const char *const image_fragment =
    "uniform sampler2D LETTERS; uniform vec4 PANE, PART, SHAPE;\n"
    "void main() { vec2 u = (at - PANE.xy) / PANE.zw; vec4 c = texture(LETTERS, PART.xy + u * PART.zw); float a = c.a * SHAPE.w * inside(at) * clamp(.5 - box(at - PANE.xy - PANE.zw * .5, PANE.zw * .5, SHAPE.x) * SCALE, 0., 1.); o = vec4(c.rgb * a, a); }\n";

struct Program {
    GLuint id;
    GLint screen, look, more, sun, deep, r, top, mid, low, rect, size, frame, frame_r, scale, part, hole, hole_r, pane, shape, tint, glow, letters, area, behind, wall, photo, letters_size;
};
static Program sky, pane, items, through, digits, images, blurs, softs;
static GLuint small_picture[2], small_frame[2];
static const int small_w = 192, small_h = 416;
static GLuint picture, picture_frame;       /* what is behind the glass */
static Rect picture_area;
static float picture_scale = 1.5f;          /* its pixels per point */
static GLuint photo;
static GLuint nothing, many, buffer, atlas;
static float full_w, full_h;                /* the screen in pixels */

static GLuint shader(GLenum kind, const char *const *parts, int n)
{
    GLuint s = glCreateShader(kind);
    glShaderSource(s, n, parts, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char why[1500] = ""; glGetShaderInfoLog(s, sizeof why, nullptr, why); say("a drawing program is not accepted: %s", why); }
    return s;
}

static bool link(Program &p, const char *const *v, int nv, const char *const *f, int nf)
{
    p.id = glCreateProgram();
    glAttachShader(p.id, shader(GL_VERTEX_SHADER, v, nv));
    glAttachShader(p.id, shader(GL_FRAGMENT_SHADER, f, nf));
    glLinkProgram(p.id);
    GLint ok;
    glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
    if (!ok) { char why[1500] = ""; glGetProgramInfoLog(p.id, sizeof why, nullptr, why); say("a drawing program does not fit together: %s", why); return false; }
#define FIND(field, name) p.field = glGetUniformLocation(p.id, name)
    FIND(screen, "SCREEN"); FIND(look, "LOOK"); FIND(more, "MORE"); FIND(sun, "SUN"); FIND(deep, "DEEP"); FIND(r, "R"); FIND(top, "TOP"); FIND(mid, "MID"); FIND(low, "LOW");
    FIND(rect, "RECT"); FIND(size, "SIZE"); FIND(frame, "FRAME"); FIND(frame_r, "FRAME_R"); FIND(scale, "SCALE"); FIND(part, "PART"); FIND(hole, "HOLE"); FIND(hole_r, "HOLE_R");
    FIND(pane, "PANE"); FIND(shape, "SHAPE"); FIND(tint, "TINT"); FIND(glow, "GLOW"); FIND(letters, "LETTERS"); FIND(area, "AREA"); FIND(behind, "BEHIND"); FIND(wall, "WALL"); FIND(photo, "PHOTO");
    return true;
}

/* ---- letters ---- */

struct Letter { uint32_t face, code; float advance, x0, y0, x1, y1; uint16_t u0, v0, u1, v1; };
struct Pair { uint32_t left, right; float by; };
static uint8_t *file;
static Letter *letters;
static Pair *pairs;
static uint32_t nletters, npairs;
static int atlas_w, atlas_h;
static int16_t quick[7][256];               /* where a face's letters are */
static const float ems[7] = { 48, 48, 48, 128, 64, 176, 40 };

static const Letter *letter(uint32_t face, uint32_t code)
{
    if (face == 4) code -= 1024;
    if (code < 256) { int i = quick[face][code]; return i < 0 ? nullptr : &letters[i]; }
    for (uint32_t i = 0; i < nletters; i++) if (letters[i].face == face && letters[i].code == code) return &letters[i];
    return nullptr;
}

static float kern(uint32_t face, uint32_t a, uint32_t b)
{
    uint32_t key = face << 16 | a;
    uint32_t lo = 0, hi = npairs;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (pairs[m].left < key || (pairs[m].left == key && pairs[m].right < b)) lo = m + 1; else hi = m; }
    return lo < npairs && pairs[lo].left == key && pairs[lo].right == b ? pairs[lo].by : 0;
}

static int by_key(const void *a, const void *b)
{
    const Pair *x = (const Pair *)a, *y = (const Pair *)b;
    return x->left != y->left ? (x->left < y->left ? -1 : 1) : x->right < y->right ? -1 : x->right > y->right;
}

static bool load_letters(const char *path)
{
    int f = open(path, O_RDONLY);
    if (f < 0) return false;
    size_t cap = 4u << 20, n = 0;
    file = (uint8_t *)malloc(cap);
    for (ssize_t k; n < cap && (k = read(f, file + n, cap - n)) > 0;) n += (size_t)k;
    close(f);
    uint32_t h[4];
    if (n < 16) return false;
    memcpy(h, file, 16);
    if (h[0] != 0x31544c48) return false;
    atlas_w = h[1] & 0xffff; atlas_h = h[1] >> 16; nletters = h[2]; npairs = h[3];
    letters = (Letter *)(file + 16);
    pairs = (Pair *)(letters + nletters);
    const uint8_t *picture = (const uint8_t *)(pairs + npairs);
    if ((size_t)(picture - file) + (size_t)atlas_w * (size_t)atlas_h > n) return false;
    memset(quick, -1, sizeof quick);
    for (uint32_t i = 0; i < nletters; i++) { uint32_t c = letters[i].face == 4 ? letters[i].code - 1024 : letters[i].code; if (c < 256) quick[letters[i].face][c] = (int16_t)i; }
    qsort(pairs, npairs, sizeof *pairs, by_key);
    glGenTextures(1, &atlas);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, atlas_w, atlas_h, 0, GL_RED, GL_UNSIGNED_BYTE, picture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

/* ---- */

struct Item { Rect rect; float extra[4]; Color c0, c1; Rect clip; float radius, clip_radius, kind, more; };
static Item list[3000];
static int nlist;

bool gfx_open(int w, int h, float scale, const char *path)
{
    full_w = (float)w; full_h = (float)h; PX = scale; W = full_w / scale; H = full_h / scale;
    const char *v[] = { head, quad_vertex }, *s[] = { head, uniforms, core, frame, scene_fragment }, *g[] = { head, uniforms, core, frame, glass_fragment };
    const char *t[] = { head, uniforms, core, frame, lens_fragment };
    const char *iv[] = { head, item_vertex }, *i[] = { head, item_fragment };
    const char *dg[] = { head, uniforms, core, frame, digits_fragment }, *im[] = { head, uniforms, core, frame, image_fragment };
    const char *bl[] = { head, blur_fragment }, *so[] = { head, soft_fragment };
    if (!link(blurs, v, 2, bl, 2) || !link(softs, v, 2, so, 2)) return false;
    if (!link(digits, v, 2, dg, 5) || !link(images, v, 2, im, 5)) return false;
    if (!link(sky, v, 2, s, 5) || !link(pane, v, 2, g, 5) || !link(items, iv, 2, i, 2) || !link(through, v, 2, t, 5)) return false;
    glGenTextures(1, &picture);
    glBindTexture(GL_TEXTURE_2D, picture);
    glTexStorage2D(GL_TEXTURE_2D, 6, GL_RGBA8, 1024, 1024);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &picture_frame);
    glBindFramebuffer(GL_FRAMEBUFFER, picture_frame);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, picture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGenTextures(2, small_picture);
    glGenFramebuffers(2, small_frame);
    for (int k = 0; k < 2; k++) {
        glBindTexture(GL_TEXTURE_2D, small_picture[k]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, small_w, small_h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, small_frame[k]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, small_picture[k], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGenVertexArrays(1, &nothing);
    glGenVertexArrays(1, &many);
    glGenBuffers(1, &buffer);
    glBindVertexArray(many);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    for (GLuint k = 0; k < 6; k++) {
        glEnableVertexAttribArray(k);
        glVertexAttribPointer(k, 4, GL_FLOAT, GL_FALSE, sizeof(Item), (const void *)(uintptr_t)(k * 16));
        glVertexAttribDivisor(k, 1);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    light.zoom = 1;
    light.strength = 1;
    return load_letters(path);
}

static GLuint faces;                        /* the emoji */
char emoji_all[4096];
int emoji_groups[12], emoji_ngroups, emoji_count;
static uint32_t emoji_code[600];
static float faces_w, faces_h;

static void flush()
{
    if (!nlist) return;
    glUseProgram(items.id);
    glUniform2f(items.size, W, H);
    glUniform1f(items.scale, PX);
    glUniform1i(items.letters, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    if (faces) { glUniform1i(items.behind, 1); glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, faces); glActiveTexture(GL_TEXTURE0); }
    glBindVertexArray(many);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)nlist * sizeof(Item)), list, GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, nlist);
    nlist = 0;
}

void gfx_scale(float scale) { PX = scale; W = full_w / scale; H = full_h / scale; }

void gfx_begin()
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, (GLsizei)full_w, (GLsizei)full_h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    now = { 1, 0, 0, 1, { -50, -50, W + 100, H + 100 }, 0, true };
    moving_picture = false;
}
void gfx_end() { flush(); }

State enter(float x, float y, float s)
{
    State was = now;
    now.ox += x * now.s;
    now.oy += y * now.s;
    now.s *= s;
    return was;
}

static Rect place(Rect r) { return { now.ox + r.x * now.s, now.oy + r.y * now.s, r.w * now.s, r.h * now.s }; }

static void lit(const Program &p, const Palette &c, float mist, float opacity, float screen_w, float screen_h)
{
    glUniform4f(p.screen, screen_w, screen_h, PX, light.time);
    glUniform4f(p.look, light.tilt, mist, light.zoom, opacity);
    glUniform4f(p.more, light.strength, light.shade, c.dark, light.drop);
    glUniform4f(p.sun, c.sun[0], c.sun[1], c.sun[2], c.height);
    glUniform4f(p.deep, c.deep[0], c.deep[1], c.deep[2], c.size);
    glUniform3fv(p.top, 1, c.top);
    glUniform3fv(p.mid, 1, c.mid);
    glUniform3fv(p.low, 1, c.low);
    glUniform4fv(p.r, 4, light.ripples[0]);
    glUniform4f(p.wall, light.sea ? 1.f : 0.f, c.style, photo ? light.photo : 0.f, light.swell);
    if (p.photo >= 0) { glUniform1i(p.photo, 2); glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, photo); glActiveTexture(GL_TEXTURE0); }
    glUniform2f(p.size, W, H);
    glUniform4f(p.frame, now.clip.x, now.clip.y, now.clip.w, now.clip.h);
    glUniform1f(p.frame_r, now.clip_radius);
    glUniform1f(p.scale, PX);
}

static void draw_scene(Rect r, float radius, const Palette &p, Rect part, float opacity, float mist)
{
    if (opacity * now.alpha < .004f) return;
    flush();
    moving_picture = true;
    glUseProgram(sky.id);
    lit(sky, p, mist, opacity * now.alpha, W, H);
    glUniform4f(sky.part, part.x, part.y, part.w / r.w, 0);
    glUniform4f(sky.hole, r.x, r.y, r.w, r.h);
    glUniform1f(sky.hole_r, radius);
    glUniform4f(sky.rect, r.x, r.y, r.x + r.w, r.y + r.h);
    glBindVertexArray(nothing);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void scene(float opacity) { draw_scene({ 0, 0, W, H }, -1, light.palette, { 0, 0, W, H }, opacity, light.mist); }

void scene_in(Rect r, float radius, const Palette &p, Rect part, float opacity)
{
    Light was = light;
    light.zoom = 1;
    light.shade = light.drop = 0;
    memset(light.ripples, 0, sizeof light.ripples);
    draw_scene(place(r), radius * now.s, p, part, opacity, 0);
    light = was;
}

void glass(Rect r0, const Glass &g)
{
    Rect r = place(r0);
    float o = g.opacity * now.alpha;
    if (o < .004f || r.x > W || r.y > H || r.x + r.w < 0 || r.y + r.h < 0) return;
    flush();
    glUseProgram(pane.id);
    lit(pane, light.palette, light.mist, 1, W, H);
    glUniform4f(pane.part, g.shift.x - g.origin.x * g.map, g.shift.y - g.origin.y * g.map, g.map, 0);
    glUniform4f(pane.pane, r.mx(), r.my(), r.w / 2, r.h / 2);
    glUniform4f(pane.shape, g.radius * now.s, g.frost, g.strength, o);
    glUniform4f(pane.tint, g.tint.r, g.tint.g, g.tint.b, g.tint.a);
    glUniform1f(pane.glow, g.glow);
    glUniform4f(pane.rect, r.x - 32, r.y - 32, r.x + r.w + 32, r.y + r.h + 32);      /* with room for its shadow */
    glBindVertexArray(nothing);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void behind(Rect r0)
{
    flush();
    Rect r = place(r0);
    float x0 = fmaxf(0, floorf(r.x)), y0 = fmaxf(0, floorf(r.y)), x1 = fminf(W, ceilf(r.x + r.w)), y1 = fminf(H, ceilf(r.y + r.h));
    if (x1 <= x0 || y1 <= y0) return;
    picture_scale = fminf(1.5f, 1022 / fmaxf(x1 - x0, y1 - y0));
    picture_area = { x0, y0, x1 - x0, y1 - y0 };
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, picture_frame);
    glBlitFramebuffer((GLint)(x0 * PX), (GLint)((H - y1) * PX), (GLint)(x1 * PX), (GLint)((H - y0) * PX), 0, 0, (GLint)((x1 - x0) * picture_scale), (GLint)((y1 - y0) * picture_scale), GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, picture);
    glGenerateMipmap(GL_TEXTURE_2D);
}

void lens(Rect r0, const Lens &g)
{
    Rect r = place(r0), a = picture_area;
    float o = g.opacity * now.alpha;
    if (o < .004f || a.w <= 0) return;
    flush();
    glUseProgram(through.id);
    lit(through, light.palette, 0, o, W, H);
    glUniform4f(through.look, light.tilt, 0, g.shadow, o);
    glUniform4f(through.area, a.x, a.y, a.w, a.h);
    glUniform4f(through.pane, r.mx(), r.my(), r.w / 2, r.h / 2);
    glUniform4f(through.shape, g.radius * now.s, g.blur * now.s, g.strength * (choice_effects ? 1.f : .25f), picture_scale);
    glUniform4f(through.tint, g.tint.r, g.tint.g, g.tint.b, g.tint.a);
    glUniform1f(through.glow, g.glow);
    glUniform1i(through.behind, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, picture);
    glUniform4f(through.rect, r.x - 32, r.y - 32, r.x + r.w + 32, r.y + r.h + 32);
    glBindVertexArray(nothing);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void backdrop(float blur, Color tint, float opacity)
{
    /* What is there, made small through the picture's own smaller copies, then blurred sideways and upright, three times over. */
    behind({ 0, 0, W, H });
    float o = opacity * now.alpha;
    if (o < .004f) return;
    glDisable(GL_BLEND);
    glViewport(0, 0, small_w, small_h);
    glBindVertexArray(nothing);
    glUseProgram(images.id);                            /* first copy: the picture as it is, small */
    glUniform1i(images.letters, 0);
    glUniform2f(images.size, W, H);
    glUniform4f(images.frame, -50, -50, W + 100, H + 100);
    glUniform1f(images.frame_r, 0);
    glUniform1f(images.scale, 1);
    glUniform4f(images.pane, 0, 0, W, H);
    float u = W * picture_scale / 1024, v = H * picture_scale / 1024;
    glUniform4f(images.part, 0, v, u, -v);
    glUniform4f(images.shape, 0, 0, 0, 1);
    glUniform4f(images.rect, 0, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, small_frame[0]);
    glBindTexture(GL_TEXTURE_2D, picture);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glUseProgram(blurs.id);
    glUniform1i(blurs.letters, 0);
    glUniform2f(blurs.size, W, H);
    glUniform4f(blurs.rect, 0, H, W, 0);
    for (int k = 0; k < 6; k++) {
        float reach = blur / 7 * (k < 2 ? .55f : k < 4 ? .85f : 1.15f);         /* points from one sample to the next */
        glUniform4f(blurs.part, k & 1 ? 0 : reach / W, k & 1 ? reach / H : 0, W, H);
        glBindFramebuffer(GL_FRAMEBUFFER, small_frame[!(k & 1)]);
        glBindTexture(GL_TEXTURE_2D, small_picture[k & 1]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, (GLsizei)full_w, (GLsizei)full_h);
    glEnable(GL_BLEND);
    glUseProgram(softs.id);
    glUniform1i(softs.letters, 0);
    glUniform2f(softs.size, W, H);
    glUniform4f(softs.rect, 0, 0, W, H);
    glUniform4f(softs.part, 0, 0, W, H);
    glUniform4f(softs.tint, tint.r, tint.g, tint.b, tint.a);
    glUniform4f(softs.shape, 1.45f, 0, 0, o);
    glBindTexture(GL_TEXTURE_2D, small_picture[0]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void glass_text(float size, float x, float base, const char *s, float strength, float opacity)
{
    float wide = 0;
    for (const char *p = s; *p; p++) if (const Letter *l = letter(Huge, (uint8_t)*p)) wide += l->advance * size;
    float o = opacity * now.alpha;
    if (o < .004f) return;
    flush();
    glUseProgram(digits.id);
    lit(digits, light.palette, light.mist, 1, W, H);
    glUniform1i(digits.letters, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glUniform4f(digits.shape, 18 * size * now.s / 176, strength * (choice_effects ? 1.f : .3f), 0, o);
    glBindVertexArray(nothing);
    for (x -= wide / 2; *s; s++) {
        const Letter *l = letter(Huge, (uint8_t)*s);
        if (!l) continue;
        Rect r = place({ x + l->x0 * size, base + l->y0 * size, (l->x1 - l->x0) * size, (l->y1 - l->y0) * size });
        glUniform4f(digits.pane, r.x, r.y, r.w, r.h);
        glUniform4f(digits.part, (float)l->u0 / (float)atlas_w, (float)l->v0 / (float)atlas_h, (float)(l->u1 - l->u0) / (float)atlas_w, (float)(l->v1 - l->v0) / (float)atlas_h);
        glUniform4f(digits.rect, r.x, r.y, r.x + r.w, r.y + r.h);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        x += l->advance * size;
    }
}

/* ---- pictures ---- */

unsigned image_make(const uint8_t *rgba, int w, int h)
{
    GLuint t = 0;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

void image_free(unsigned id) { GLuint t = id; if (t) glDeleteTextures(1, &t); }

void image(unsigned id, Rect r0, float radius, Rect part, float opacity)
{
    Rect r = place(r0);
    float o = opacity * now.alpha;
    if (!id || o < .004f || r.x > W || r.y > H || r.x + r.w < 0 || r.y + r.h < 0) return;
    flush();
    glUseProgram(images.id);
    glUniform1i(images.letters, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, id);
    glUniform2f(images.size, W, H);
    glUniform4f(images.frame, now.clip.x, now.clip.y, now.clip.w, now.clip.h);
    glUniform1f(images.frame_r, now.clip_radius);
    glUniform1f(images.scale, PX);
    glUniform4f(images.pane, r.x, r.y, r.w, r.h);
    glUniform4f(images.part, part.x, part.y, part.w, part.h);
    glUniform4f(images.shape, radius * now.s, 0, 0, o);
    glUniform4f(images.rect, r.x, r.y, r.x + r.w, r.y + r.h);
    glBindVertexArray(nothing);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void photo_wallpaper(unsigned id) { if (photo && photo != id) image_free(photo); photo = id; }

static void add(Rect r, int kind, float radius, float more, Color c0, Color c1, float e0 = 0, float e1 = 0, float e2 = 0, float e3 = 0)
{
    c0.a *= now.alpha;
    c1.a *= now.alpha;
    if ((c0.a < .003f && c1.a < .003f) || r.x > W || r.y > H || r.x + r.w < 0 || r.y + r.h < 0) return;
    if (r.y > now.clip.y + now.clip.h || r.y + r.h < now.clip.y || r.x > now.clip.x + now.clip.w || r.x + r.w < now.clip.x) return;
    if (nlist == 3000) flush();
    list[nlist++] = { r, { e0, e1, e2, e3 }, c0, c1, now.clip, radius, now.clip_radius, (float)kind, more };
}

void box(Rect r, float radius, Color c) { add(place(r), 0, radius * now.s, 0, c, c); }
void box(Rect r, float radius, Color a, Color b) { add(place(r), 0, radius * now.s, 0, a, b); }
void ring(Rect r, float radius, float width, Color c) { add(place(r), 2, radius * now.s, width * now.s, c, c); }
void arc(Vec m, float radius, float width, float from, float turn, Color c)
{
    float k = radius + width / 2;
    add(place({ m.x - k, m.y - k, 2 * k, 2 * k }), 3, 0, width * now.s, c, c, from - floorf(from), turn);
}
void line(Vec a, Vec b, float width, Color c)
{
    Rect p = place({ a.x, a.y, 0, 0 }), q = place({ b.x, b.y, 0, 0 });
    float w = width * now.s / 2, x0 = fminf(p.x, q.x) - w, y0 = fminf(p.y, q.y) - w;
    add({ x0, y0, fmaxf(p.x, q.x) + w - x0, fmaxf(p.y, q.y) + w - y0 }, 4, 0, width * now.s, c, c, p.x, p.y, q.x, q.y);
}
void glow(Vec m, float radius, Color c) { add(place({ m.x - radius, m.y - radius, radius * 2, radius * 2 }), 5, 0, 0, c, c); }

void spark(Vec m, float radius, Color c) { State was = now; now = { 1, 0, 0, 1, { 0, 0, W, H }, 0, false }; add({ m.x - radius, m.y - radius, radius * 2, radius * 2 }, 6, 0, 0, c, c); now = was; }

static void put(const Letter *l, float em, float x, float base, float size, Color c)
{
    if (l->u1 == l->u0) return;
    Rect r = place({ x + l->x0 * size, base + l->y0 * size, (l->x1 - l->x0) * size, (l->y1 - l->y0) * size });
    /* Distances are stored up to 6 pixels of the picture; how many of the screen's pixels that is: */
    add(r, 1, 0, 6 * size * now.s * PX / em, c, c, (float)l->u0 / (float)atlas_w, (float)l->v0 / (float)atlas_h, (float)l->u1 / (float)atlas_w, (float)l->v1 / (float)atlas_h);
}

void symbol(Symbol s, Vec m, float size, Color c)
{
    const Letter *l = letter(4, (uint32_t)s);
    if (l) put(l, ems[4], m.x - size / 2, m.y - size / 2, size, c);
}

uint32_t next(const char *&s)
{
    uint8_t c = (uint8_t)*s++;
    if (c < 0x80) return c;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    uint32_t v = c & (0x3f >> n);
    while (n-- && (*s & 0xc0) == 0x80) v = v << 6 | (uint8_t)(*s++ & 0x3f);
    return v;
}

static int emoji_at(uint32_t u) { for (int i = 0; i < emoji_count; i++) if (emoji_code[i] == u) return i; return -1; }

bool load_emoji(const char *order, const uint8_t *rgba, int w, int h)
{
    const char *line = strchr(order, '\n');
    if (!line || !rgba) return false;
    emoji_ngroups = emoji_count = 0;
    for (const char *p = order; p < line && emoji_ngroups < 12;) { emoji_groups[emoji_ngroups++] = atoi(p); while (p < line && *p != ' ') p++; p++; }
    snprintf(emoji_all, sizeof emoji_all, "%s", line + 1);
    for (const char *p = emoji_all; *p && *p != '\n' && emoji_count < 600;) emoji_code[emoji_count++] = next(p);
    faces = image_make(rgba, w, h);
    faces_w = (float)w; faces_h = (float)h;
    return true;
}

static float run(Face f, float size, float x, float base, const Color *c, const char *s, const char *end)
{
    float at = 0;
    uint32_t last = 0;
    while (*s && s != end) {
        uint32_t u = next(s);
        if (u == 0xfe0f || u == 0x200d || (u >= 0x1f3fb && u <= 0x1f3ff)) continue;
        const Letter *l = letter(f, u);
        if (!l && u >= 0x2000) {
            int e = emoji_at(u);
            if (e >= 0) {
                if (c) {
                    float cx = (float)(e % 28) * 72, cy = (float)(e / 28) * 72;
                    add(place({ x + at + size * .04f, base - size * .95f, size * 1.18f, size * 1.18f }), 7, 0, 0, hex(0xffffff, c->a), hex(0xffffff, c->a), cx / faces_w, cy / faces_h, (cx + 72) / faces_w, (cy + 72) / faces_h);
                }
                at += size * 1.26f;
                last = 0;
                continue;
            }
        }
        if (!l && !(l = letter(f, '?'))) continue;
        if (last) at += kern(f, last, u) * size;
        if (c) put(l, ems[f], x + at, base, size, *c);
        at += l->advance * size;
        last = u;
    }
    return at;
}

float width_to(Face f, float size, const char *s, const char *end) { return run(f, size, 0, 0, nullptr, s, end); }

int lay_out(Face f, float size, float room, const char *s, int *starts, int cap)
{
    const char *all = s;
    int n = 0;
    while (n < cap) {
        starts[n++] = (int)(s - all);
        const char *space = nullptr, *p = s;
        float at = 0;
        while (*p && *p != '\n') {
            const char *q = p;
            uint32_t u = next(q);
            float w = 0;
            if (const Letter *l = letter(f, u)) w = l->advance * size; else if (u >= 0x2000 && u != 0xfe0f) w = size * 1.26f; else w = size * .5f;
            if (u == ' ') { at += w; p = q; space = p; continue; }
            if (at + w > room && p > s) { p = space ? space : p; break; }
            at += w;
            p = q;
        }
        if (!*p) break;
        s = *p == '\n' ? p + 1 : p;
    }
    return n;
}

float width(Face f, float size, const char *s) { return run(f, size, 0, 0, nullptr, s, nullptr); }

float text(Face f, float size, float x, float base, Color c, const char *s, Align a)
{
    float w = a == Left ? 0 : width(f, size, s);
    return run(f, size, x - (a == Center ? w / 2 : a == Right ? w : 0), base, &c, s, nullptr);
}

void text_in(Face f, float size, float x, float base, float room, Color c, const char *s, Align a)
{
    if (width(f, size, s) <= room) { text(f, size, x, base, c, s, a); return; }
    char t[256];
    size_t n = strlen(s);
    if (n > 250) n = 250;
    do {
        while (n && (s[--n] & 0xc0) == 0x80) { }
        memcpy(t, s, n);
        while (n && t[n - 1] == ' ') n--;
        memcpy(t + n, "\u2026", 4);
    } while (n && width(f, size, t) > room);
    text(f, size, x, base, c, t, a);
}

int wrap(Face f, float size, float x, float base, float room, float leading, Color c, const char *s, bool draw)
{
    int lines = 0;
    while (*s) {
        const char *end = s, *good = nullptr;
        for (const char *p = s;; p++) {
            if (*p && *p != ' ' && *p != '\n') continue;
            if (run(f, size, 0, 0, nullptr, s, p) > room && good) break;
            good = p;
            if (!*p || *p == '\n') break;
        }
        end = good;
        while (run(f, size, 0, 0, nullptr, s, end) > room && end > s + 1) end--;       /* one long word */
        if (draw) run(f, size, x, base + leading * (float)lines, &c, s, end);
        lines++;
        s = end;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return lines;
}
