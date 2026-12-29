/* Videos for OpenHarmony, made by the iPhone's own H.264 encoder. */
#import <VideoToolbox/VideoToolbox.h>
#include "../kernel/harbor.h"

@interface Movie : NSObject {
    @public VTCompressionSessionRef session; harbor_movie how; harbor_movie_picture *now; bool done; int64_t before; dispatch_queue_t work;
}
@end
@implementation Movie
- (void)dealloc { if (session) VTCompressionSessionInvalidate(session), CFRelease(session); }
@end
static void (*tell)(NSString *);

static bool put(harbor_movie_picture *p, const uint8_t *from, size_t n) {
    if (p->room < 4 || n > p->room - 4 || p->bytes > p->room - 4 - n) return false;
    memcpy(p->to + p->bytes, "\0\0\0\1", 4), memcpy(p->to + p->bytes + 4, from, n);
    p->bytes += (uint32_t)(n + 4);
    return true;
}
/* What the encoder made: into the answer, while picture() waits. */
static void made(void *movie, void *what, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef s) {
    Movie *m = (__bridge Movie *)movie; harbor_movie_picture *p = m->now;
    if (status || !s || !p) return;
    if (!p->plane[0]) {
        CMFormatDescriptionRef f = CMSampleBufferGetFormatDescription(s); size_t n = 0, size;
        const uint8_t *set;
        for (size_t i = 0; !i || i < n; i++) if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(f, i, &set, &size, &n, NULL) || !put(p, set, size)) return;
        m->done = true;
        return;
    }
    CFArrayRef a = CMSampleBufferGetSampleAttachmentsArray(s, false);
    p->key = !a || !CFArrayGetCount(a) || !CFDictionaryContainsKey(CFArrayGetValueAtIndex(a, 0), kCMSampleAttachmentKey_NotSync);
    CMBlockBufferRef b = CMSampleBufferGetDataBuffer(s); size_t all = b ? CMBlockBufferGetDataLength(b) : 0;
    NSMutableData *d = [NSMutableData dataWithLength:all]; const uint8_t *q = d.bytes;
    if (!all || CMBlockBufferCopyDataBytes(b, 0, all, d.mutableBytes)) return;
    for (size_t at = 0; at + 4 <= all; ) {                  /* each part comes after its length */
        size_t n = (size_t)q[at] << 24 | q[at + 1] << 16 | q[at + 2] << 8 | q[at + 3];
        if (n > all - at - 4 || !put(p, q + at + 4, n)) { p->bytes = 0; return; }
        at += 4 + n;
    }
    m->done = p->bytes > 0;
}
static void set(VTCompressionSessionRef s, CFStringRef key, id value) { VTSessionSetProperty(s, key, (__bridge CFTypeRef)value); }
static bool begin_session(Movie *m) {
    harbor_movie *h = &m->how;
    if (m->session) VTCompressionSessionInvalidate(m->session), CFRelease(m->session), m->session = NULL;
    OSStatus e = VTCompressionSessionCreate(NULL, h->width, h->height, kCMVideoCodecType_H264, NULL, NULL, NULL, made, (__bridge void *)m, &m->session);
    if (e) { if (tell) tell([NSString stringWithFormat:@"harbor: no encoder for a video of %dx%d: %d", h->width, h->height, (int)e]); return false; }
    VTCompressionSessionRef s = m->session;
    set(s, kVTCompressionPropertyKey_RealTime, @YES);
    set(s, kVTCompressionPropertyKey_AllowFrameReordering, @NO);        /* OpenHarmony wants an answer to each picture before it gives the next */
    set(s, kVTCompressionPropertyKey_ProfileLevel, (__bridge id)(h->profile == 2 ? kVTProfileLevel_H264_High_AutoLevel : h->profile == 1 ? kVTProfileLevel_H264_Main_AutoLevel : kVTProfileLevel_H264_Baseline_AutoLevel));
    set(s, kVTCompressionPropertyKey_ExpectedFrameRate, @(h->fps));
    set(s, kVTCompressionPropertyKey_AverageBitRate, @(h->bitrate));
    if (h->steady) set(s, kVTCompressionPropertyKey_DataRateLimits, @[@(h->bitrate / 8 * 3 / 2), @1]);
    set(s, kVTCompressionPropertyKey_MaxKeyFrameInterval, @(h->key_every > 0 ? h->key_every : 1));
    VTCompressionSessionPrepareToEncodeFrames(s);
    m->before = -1;
    return true;
}
/* The picture as iOS keeps it: colours side by side. */
static CVPixelBufferRef copy(Movie *m, const harbor_movie_picture *p) {
    CVPixelBufferRef b = NULL; CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(m->session);
    if (pool) CVPixelBufferPoolCreatePixelBuffer(NULL, pool, &b);
    if (b && CVPixelBufferGetPixelFormatType(b) != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) CVPixelBufferRelease(b), b = NULL;
    if (!b && CVPixelBufferCreate(NULL, m->how.width, m->how.height, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferIOSurfacePropertiesKey: @{} }, &b)) return NULL;
    CVPixelBufferLockBaseAddress(b, 0);
    int w = m->how.width, h = m->how.height;
    uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(b, 0), *c = CVPixelBufferGetBaseAddressOfPlane(b, 1);
    size_t ys = CVPixelBufferGetBytesPerRowOfPlane(b, 0), cs = CVPixelBufferGetBytesPerRowOfPlane(b, 1);
    for (int i = 0; i < h; i++) if (p->plane[0]) memcpy(y + i * ys, p->plane[0] + (ptrdiff_t)i * p->stride[0], w); else memset(y + i * ys, 128, w);
    for (int i = 0; i < h / 2; i++) {
        uint8_t *to = c + i * cs;
        if (!p->plane[0]) { memset(to, 128, w); continue; }
        const uint8_t *restrict u = p->plane[1] + (ptrdiff_t)i * p->stride[1], *restrict v = p->plane[2] + (ptrdiff_t)i * p->stride[2];
        for (int x = 0; x < w / 2; x++) to[2 * x] = u[x], to[2 * x + 1] = v[x];
    }
    CVPixelBufferUnlockBaseAddress(b, 0);
    return b;
}
/* One picture in, its data out: on a thread of ours, since a program's own is small. */
static bool encode(Movie *m, harbor_movie_picture *p) {
    __block bool good = false; dispatch_semaphore_t end = dispatch_semaphore_create(0);
    dispatch_async(m->work, ^{ @autoreleasepool {
        for (int go = 0; go < 2 && !good; go++) {           /* iOS takes the encoder away while the app is in the background: then a new one */
            if (!m->session && !begin_session(m)) break;
            if (p->plane[0] && p->bitrate > 0 && p->bitrate != m->how.bitrate) m->how.bitrate = p->bitrate, set(m->session, kVTCompressionPropertyKey_AverageBitRate, @(p->bitrate));
            CVPixelBufferRef b = copy(m, p);
            if (!b) break;
            int64_t at = p->at > m->before ? p->at : m->before + 1;     /* time must go on */
            m->before = at, m->done = false, m->now = p, p->bytes = 0;
            OSStatus e = VTCompressionSessionEncodeFrame(m->session, b, CMTimeMake(at, 1000000), kCMTimeInvalid, (__bridge CFDictionaryRef)(p->key || go ? @{ (id)kVTEncodeFrameOptionKey_ForceKeyFrame: @YES } : nil), NULL, NULL);
            if (!e) e = VTCompressionSessionCompleteFrames(m->session, kCMTimeInvalid);
            m->now = NULL;
            CVPixelBufferRelease(b);
            good = !e && m->done;
            if (!good) {
                if (tell) tell([NSString stringWithFormat:@"harbor: a picture of a video was not taken: %d", (int)e]);
                VTCompressionSessionInvalidate(m->session), CFRelease(m->session), m->session = NULL;
            }
        }
        dispatch_semaphore_signal(end);
    } });
    dispatch_semaphore_wait(end, DISPATCH_TIME_FOREVER);
    return good;
}
static void *begin(const harbor_movie *how) {
    Movie *m = [Movie new];
    m->how = *how, m->work = dispatch_queue_create("harbor.movie", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    if (m->how.fps < 1) m->how.fps = 30;
    if (m->how.bitrate <= 0) m->how.bitrate = (int32_t)MIN((int64_t)how->width * how->height * m->how.fps * 15 / 100, 100000000);
    if (tell) tell([NSString stringWithFormat:@"harbor: a video of %dx%d, %d a second, %d bits a second", how->width, how->height, m->how.fps, m->how.bitrate]);
    return (void *)CFBridgingRetain(m);
}
static bool picture(void *movie, harbor_movie_picture *p) {
    Movie *m = (__bridge Movie *)movie;
    if (!p->plane[0]) {                                     /* a grey picture tells what comes first; the video itself begins anew */
        bool good = encode(m, p);
        dispatch_sync(m->work, ^{ if (m->session) VTCompressionSessionInvalidate(m->session), CFRelease(m->session), m->session = NULL; });
        return good;
    }
    return p->plane[1] && p->plane[2] && encode(m, p);
}
static void end(void *movie) { Movie *m = CFBridgingRelease(movie); (void)m; }

/* Before booting. */
void movie_ready(void (*f)(NSString *)) {
    static const harbor_movie_maker maker = { begin, picture, end };
    tell = f;
    harbor_movies(&maker);
}
