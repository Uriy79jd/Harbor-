#include "wall.h"
#include "shaders.h"                /* made by build.sh: wall.frag as text */
#include <GLES3/gl3.h>
#include <stdbool.h>
#include <string.h>

#define TALL 2.16794f               /* the wallpaper's height */
static const char over_all[] = "#version 300 es\nprecision highp float; void main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0; gl_Position = vec4(p, 0.0, 1.0); }",
    grain_v[] = "#version 300 es\nprecision highp float; layout(location = 0) in vec4 a; layout(location = 1) in vec4 b; uniform vec4 map; uniform float big; out vec4 c; void main() { gl_Position = vec4(a.xy * map.xy + map.zw, 0.0, 1.0); gl_PointSize = max(a.z * big, 1.0); c = vec4(b.rgb, a.w); }",
    grain_f[] = "#version 300 es\nprecision mediump float; in vec4 c; out vec4 colour; void main() { colour = vec4(c.rgb * c.a, c.a); }";
static GLuint whole, grain, net, pictures[WALL_PICTURES], points, none, some; static char wrong[600];
static int glass, layers; static float boxes[12], discs[9];

static GLuint shader(GLenum kind, const char *text) {
    GLuint s = glCreateShader(kind); GLint ok = 0;
    glShaderSource(s, 1, &text, NULL), glCompileShader(s), glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, sizeof wrong - 1, NULL, wrong); if (!*wrong) strcpy(wrong, "a shader does not compile"); }
    return s;
}
static GLuint program(const char *vertex, const char *text) {
    GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vertex), f = shader(GL_FRAGMENT_SHADER, text); GLint ok = 0;
    glAttachShader(p, v), glAttachShader(p, f), glLinkProgram(p), glGetProgramiv(p, GL_LINK_STATUS, &ok), glDeleteShader(v), glDeleteShader(f);
    if (!ok && !*wrong) { glGetProgramInfoLog(p, sizeof wrong - 1, NULL, wrong); if (!*wrong) strcpy(wrong, "a program does not link"); }
    return p;
}
static void soft(bool levels) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
const char *wall_start(void) {
    *wrong = 0;
    whole = program(over_all, wall_text), grain = program(grain_v, grain_f);
    if (*wrong) return wrong;
    glGenTextures(1, &net), glBindTexture(GL_TEXTURE_2D, net), soft(false), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, GX, GY, 0, GL_RGBA, GL_FLOAT, NULL);
    glGenTextures(WALL_PICTURES, pictures); static const unsigned char clear[4];
    for (int i = 0; i < WALL_PICTURES; i++) wall_picture(i, 1, 1, clear, 0);
    glGenVertexArrays(1, &none), glGenVertexArrays(1, &some), glGenBuffers(1, &points);
    glBindVertexArray(some), glBindBuffer(GL_ARRAY_BUFFER, points), glBufferData(GL_ARRAY_BUFFER, sizeof move.grain, NULL, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0), glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, NULL), glEnableVertexAttribArray(1), glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glBindVertexArray(none);
    static const char *const names[] = { "ground", "low", "middle", "top", "gust", "field" };
    glUseProgram(whole); for (int i = 0; i < 6; i++) glUniform1i(glGetUniformLocation(whole, names[i]), i);
    return glGetError() ? "OpenGL refused something" : NULL;
}
void wall_picture(int which, int w, int h, const void *rgba, int smaller) {
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, pictures[which]), glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba), soft(smaller);
    if (smaller) glGenerateMipmap(GL_TEXTURE_2D);
}
void wall_about(int g, int n, const float *b, const float *d) { glass = g, layers = n, memcpy(boxes, b, sizeof(float) * 4 * (size_t)n); memset(discs, 0, sizeof discs); if (d) memcpy(discs, d, sizeof(float) * 3 * (size_t)n); }
/* The wallpaper covers the screen, whatever its shape; what is too much is cut off evenly. */
static float unit(int w, int h) { return (float)w > (float)h / TALL ? (float)w : (float)h / TALL; }
void wall_place(int w, int h, float *x, float *y) { float u = unit(w, h); *x = (*x - 0.5f * (float)w) / u + 0.5f, *y = (*y - 0.5f * (float)h) / u + 0.5f * TALL; }
void wall_draw(int w, int h) {
    float u = unit(w, h), left = 0, up = 0; wall_place(w, h, &left, &up);
    glViewport(0, 0, w, h), glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glDisable(GL_SCISSOR_TEST), glDisable(GL_CULL_FACE), glBindVertexArray(none), glUseProgram(whole);
    for (int i = 0; i < WALL_PICTURES; i++) glActiveTexture(GL_TEXTURE0 + (GLenum)i), glBindTexture(GL_TEXTURE_2D, pictures[i]);
    glActiveTexture(GL_TEXTURE5), glBindTexture(GL_TEXTURE_2D, net), glPixelStorei(GL_UNPACK_ALIGNMENT, 4), glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GX, GY, GL_RGBA, GL_FLOAT, move.field);
#define AT(name) glGetUniformLocation(whole, name)
    glUniform4fv(AT("box"), 3, boxes), glUniform2fv(AT("offset"), 3, &move.offset[0][0]), glUniform3fv(AT("disc"), 3, discs), glUniform1i(AT("layers"), layers), glUniform1i(AT("glass"), glass);
    glUniform1f(AT("phase"), move.phase), glUniform1f(AT("point"), 1 / u), glUniform2f(AT("shift"), left, up + (float)h / u), glUniform2fv(AT("light"), 1, move.light);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (move.grains) {
        glBindVertexArray(some), glBindBuffer(GL_ARRAY_BUFFER, points), glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(sizeof move.grain[0] * (size_t)move.grains), move.grain);
        glUseProgram(grain), glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUniform4f(glGetUniformLocation(grain, "map"), 2 * u / (float)w, -2 * u / (float)h, -1 - 2 * left * u / (float)w, 1 + 2 * up * u / (float)h);
        glUniform1f(glGetUniformLocation(grain, "big"), u / 1179);
        glDrawArrays(GL_POINTS, 0, move.grains), glDisable(GL_BLEND), glBindVertexArray(none);
    }
}
void wall_end(void) { glDeleteProgram(whole), glDeleteProgram(grain), glDeleteTextures(1, &net), glDeleteTextures(WALL_PICTURES, pictures), glDeleteBuffers(1, &points), glDeleteVertexArrays(1, &none), glDeleteVertexArrays(1, &some); }
