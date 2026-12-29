/* libavcenc_ohos.z.so, the H.264 encoder that OpenHarmony's media service looks for and its image lacks: this one leaves the work to the iPhone's own
 * (kernel/movie.c, app/movie.m). The service first calls without a picture and gets what a player must know first, then once for each picture. */
#include "../kernel/harbor.h"
#include <stddef.h>

int open(const char *path, int flags, ...);
int ioctl(int file, int request, ...);
int close(int file);
#define BEGIN ('H' << 8 | 1)
#define PICTURE ('H' << 8 | 2)
#define SHARED __attribute__((visibility("default")))

typedef struct {
    uint32_t channel; void *log;
    uint32_t width, height, mode, fps, bitrate, qp, qp_max, qp_min, key_every, format;
    uint8_t range, primaries, transfer, matrix;
    uint32_t level, profile;
} settings;
typedef struct { uint32_t format; uint64_t at; const uint8_t *plane[4]; uint32_t width[4], height[4], stride[4], bitrate, key; } picture;
typedef struct { uint32_t kind, last; uint8_t *to; uint32_t room, bytes; uint64_t at; } answer;
enum { INFORMATION = 0, FOLLOWS = 1, KEY = 3 };
static char begun[1024];            /* by its number: the file is open, and what comes first was given */

SHARED uint32_t InitEncoder(void **out, const settings *s) {
    harbor_movie m = { (int32_t)s->width & ~1, (int32_t)s->height & ~1, s->fps ? (int32_t)s->fps : 30, (int32_t)s->bitrate, (int32_t)s->key_every, s->profile <= 2 ? (int32_t)s->profile : 0, s->mode == 1 };
    int f = open("/dev/harbor-movie", 02000002);
    if (f < 0) return 1;
    if (f == 0 || f >= (int)sizeof begun || ioctl(f, BEGIN, &m)) { close(f); return 1; }
    begun[f] = 0;
    *out = (void *)(size_t)f;
    return 0;
}
SHARED uint32_t EncodeProcess(void *movie, const picture *in, answer *out) {
    int f = (int)(size_t)movie; bool first = !begun[f];
    harbor_movie_picture p = { { in->plane[0], in->plane[1], in->plane[2] }, { (int32_t)in->stride[0], (int32_t)in->stride[1], (int32_t)in->stride[2] }, 0, (int64_t)in->at, false, out->to, out->room, 0 };
    out->bytes = 0, out->last = 0, out->at = in->at;
    if (!in->plane[0] && !first) { out->last = 1, out->kind = FOLLOWS; return 0; }        /* the end */
    if (in->plane[0]) p.bitrate = (int32_t)in->bitrate, p.key = in->key;
    if (ioctl(f, PICTURE, &p)) return 1;
    begun[f] = 1;
    out->bytes = p.bytes, out->kind = !in->plane[0] ? INFORMATION : p.key ? KEY : FOLLOWS;
    return 0;
}
SHARED uint32_t ReleaseEncoder(void *movie) { close((int)(size_t)movie); return 0; }
