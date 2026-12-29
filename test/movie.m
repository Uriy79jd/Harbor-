/* Tries app/movie.m on a Mac: makes a short video, has Apple's decoder read it, and compares the pictures. */
#import <VideoToolbox/VideoToolbox.h>
#include "../kernel/harbor.h"
void movie_ready(void (*f)(NSString *));
static const harbor_movie_maker *maker;
void harbor_movies(const harbor_movie_maker *m) { maker = m; }
static void say(NSString *s) { puts(s.UTF8String); }

static int seen; static double off;
static int light(int n) { return 40 + n * 5 % 160; }
static void read_back(void *a, void *b, OSStatus e, VTDecodeInfoFlags f, CVImageBufferRef p, CMTime at, CMTime d) {
    if (e || !p) { printf("a picture could not be read: %d\n", (int)e); return; }
    CVPixelBufferLockBaseAddress(p, 1);
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(p, 0), *c = CVPixelBufferGetBaseAddressOfPlane(p, 1); size_t s = CVPixelBufferGetBytesPerRowOfPlane(p, 0), cs = CVPixelBufferGetBytesPerRowOfPlane(p, 1), w = CVPixelBufferGetWidth(p), h = CVPixelBufferGetHeight(p);
    off = MAX(off, abs(y[s * (h / 4) + w / 2] - light(seen))), off = MAX(off, abs(c[cs * (h / 8) + w / 2 / 2 * 2] - 90)), off = MAX(off, abs(c[cs * (h / 8) + w / 2 / 2 * 2 + 1] - 170));
    seen++;
    CVPixelBufferUnlockBaseAddress(p, 1);
}
static int try(int w, int h, int count, int key_every, int profile) {
    harbor_movie how = { w, h, 30, 4000000, key_every, profile, false };
    void *m = maker->begin(&how);
    uint32_t room = w * h * 3 / 2; uint8_t *to = malloc(room), *y = malloc(w * h), *u = malloc(w * h / 4), *v = malloc(w * h / 4);
    harbor_movie_picture p = { .to = to, .room = room };
    if (!maker->picture(m, &p)) return puts("nothing came first"), 1;
    const uint8_t *sets[2]; size_t sizes[2]; int n = 0;
    for (uint32_t i = 0; i + 4 <= p.bytes; i++) if (!memcmp(to + i, "\0\0\0\1", 4)) { if (n) sizes[n - 1] = to + i - sets[n - 1]; if (n == 2) return puts("too much came first"), 1; sets[n++] = to + i + 4; }
    if (n != 2 || (sets[0][0] & 31) != 7 || (sets[1][0] & 31) != 8) return printf("%d parts came first\n", n), 1;
    sizes[1] = to + p.bytes - sets[1];
    CMFormatDescriptionRef f; VTDecompressionSessionRef d; VTDecompressionOutputCallbackRecord r = { read_back, NULL };
    if (CMVideoFormatDescriptionCreateFromH264ParameterSets(NULL, 2, sets, sizes, 4, &f)) return puts("what came first is wrong"), 1;
    if (VTDecompressionSessionCreate(NULL, f, NULL, (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) }, &r, &d)) return puts("no decoder"), 1;
    int keys = 0; long all = 0; seen = 0, off = 0; double t = CFAbsoluteTimeGetCurrent(), made = 0;
    for (int i = 0; i < count; i++) {
        memset(u, 90, w * h / 4), memset(v, 170, w * h / 4);
        for (int k = 0; k < h; k++) memset(y + k * w, k < h / 2 ? light(i) : 200, w);
        for (int k = 0; k < 64; k++) memset(y + (h / 2 + k + i % 32) * w + (i * 8) % (w - 64), 16, 64);
        p = (harbor_movie_picture){ { y, u, v }, { w, w / 2, w / 2 }, 4000000, i * 33333ll, i == count / 2, to, room, 0 };
        double b = CFAbsoluteTimeGetCurrent();
        if (!maker->picture(m, &p) || !p.bytes) return printf("picture %d was not made\n", i), 1;
        made += CFAbsoluteTimeGetCurrent() - b;
        if ((i == 0 || i == count / 2) && !p.key) return printf("picture %d does not stand for itself\n", i), 1;
        keys += p.key, all += p.bytes;
        for (uint32_t last = UINT32_MAX, k = 0; k <= p.bytes; k++) if (k == p.bytes || (k + 4 <= p.bytes && !memcmp(to + k, "\0\0\0\1", 4))) { if (last != UINT32_MAX) { uint32_t z = k - last - 4; to[last] = z >> 24, to[last + 1] = z >> 16, to[last + 2] = z >> 8, to[last + 3] = z; } last = k; if (k < p.bytes) k += 3; }
        CMBlockBufferRef bb; CMSampleBufferRef s; size_t size = p.bytes;
        CMBlockBufferCreateWithMemoryBlock(NULL, NULL, size, NULL, NULL, 0, size, kCMBlockBufferAssureMemoryNowFlag, &bb), CMBlockBufferReplaceDataBytes(to, bb, 0, size);
        CMSampleBufferCreateReady(NULL, bb, f, 1, 0, NULL, 1, &size, &s);
        VTDecompressionSessionDecodeFrame(d, s, 0, NULL, NULL), VTDecompressionSessionWaitForAsynchronousFrames(d);
        CFRelease(s), CFRelease(bb);
    }
    maker->end(m);
    printf("%dx%d: %d pictures made and %d read in %.1f s (%.1f ms to make one), %d whole, %ld bytes, colours off by at most %.0f\n", w, h, count, seen, CFAbsoluteTimeGetCurrent() - t, made * 1000 / count, keys, all, off);
    return seen != count || off > 12 || keys > count / 2 + 2;
}
int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IONBF, 0), movie_ready(say);
        return try(1920, 1080, 60, 30, 2) | try(1280, 720, 60, 30, 0) | try(640, 480, 60, 60, 1);
    }
}
