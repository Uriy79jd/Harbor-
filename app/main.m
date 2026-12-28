/* The app around the kernel: shows OpenHarmony's screen, passes touches on, and keeps a report that can be copied, also after a crash. */
#import <UIKit/UIKit.h>
#import <IOSurface/IOSurfaceRef.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include "../kernel/harbor.h"
#include <mach/mach.h>
#include <os/lock.h>
#include <os/proc.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <unistd.h>

#ifndef BUILD
#define BUILD "local"
#endif

/* ---- the log: a ring in a mapped file, so that it is still there when the app has crashed ---- */
enum { RING = 6 << 20, NOTES = 256 << 10 };
typedef struct {
    char mark[8];                           /* "harbor1" */
    _Atomic uint64_t written;
    _Atomic int state;                      /* 0 not started, 1 running, 2 in the background, 3 ended as it should */
    char notes[NOTES];                      /* how things stood last, written every second */
    char text[RING];
} record;
static record *now;
static os_unfair_lock log_lock = OS_UNFAIR_LOCK_INIT;
static CFAbsoluteTime began;

static void add(const char *s, size_t n) {
    if (n > RING / 2) n = RING / 2;
    os_unfair_lock_lock(&log_lock);
    uint64_t at = now->written % RING, first = MIN(n, RING - at);
    memcpy(now->text + at, s, first), memcpy(now->text, s + first, n - first);
    now->written += n;
    os_unfair_lock_unlock(&log_lock);
}
static void output(void *user, int fd, const char *s, size_t n) { add(s, n); }
static void say(NSString *s) { const char *t = [s stringByAppendingString:@"\n"].UTF8String; add(t, strlen(t)); }

static NSString *folder(void) { return NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES)[0]; }
static NSString *in_folder(NSString *n) { return [folder() stringByAppendingPathComponent:n]; }
static record *map(NSString *path, bool make) {
    int fd = open(path.fileSystemRepresentation, make ? O_RDWR | O_CREAT | O_TRUNC : O_RDONLY, 0600);
    struct stat s;
    if (fd < 0 || (make && ftruncate(fd, sizeof(record))) || fstat(fd, &s) || s.st_size != sizeof(record)) { if (fd >= 0) close(fd); return NULL; }
    record *r = mmap(NULL, sizeof *r, make ? PROT_READ | PROT_WRITE : PROT_READ, make ? MAP_SHARED : MAP_PRIVATE, fd, 0);
    close(fd);
    if (r == MAP_FAILED || (!make && memcmp(r->mark, "harbor1", 8))) return NULL;
    if (make) memcpy(r->mark, "harbor1", 8);
    return r;
}

/* ---- the report ---- */
static NSString *text_of(const record *r) {
    uint64_t end = r->written, n = MIN(end, (uint64_t)RING);
    NSMutableData *d = [NSMutableData dataWithCapacity:n];
    uint64_t at = (end - n) % RING, first = MIN(n, RING - at);
    [d appendBytes:r->text + at length:first];
    [d appendBytes:r->text length:n - first];
    char *b = d.mutableBytes;
    for (uint64_t i = 0; i < n; i++) if ((unsigned char)b[i] >= 127 || ((unsigned char)b[i] < 32 && b[i] != '\n')) b[i] = '?';
    return [[NSString alloc] initWithData:d encoding:NSASCIIStringEncoding] ?: @"";
}
static NSString *notes_of(const record *r) { return [[NSString alloc] initWithBytes:r->notes length:strnlen(r->notes, NOTES) encoding:NSISOLatin1StringEncoding] ?: @""; }

static _Atomic uint64_t pictures; static CFAbsoluteTime last_picture;
static void note(void) {                    /* how things stand */
    static char list[NOTES / 2], missing[NOTES / 8], uses[4096];
    harbor_list(list, sizeof list), harbor_missing(missing, sizeof missing), harbor_uses(uses, sizeof uses);
    uint64_t m[4]; harbor_memory(m);
    task_vm_info_data_t v; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&v, &n)) memset(&v, 0, sizeof v);
    static char next[NOTES];
    snprintf(next, sizeof next, "after %.0f s: %d programs; %llu pictures shown, the last one %.1f s ago; memory used %llu MB, still allowed %zu MB; address space %llu MB for programs (code %llu, closed %llu, writable %llu), %llu MB in all, largest possible address %#llx\n%s\nPrograms\n%s\nAsked for but not there\n%s",
             CFAbsoluteTimeGetCurrent() - began, harbor_running(), (unsigned long long)pictures, CFAbsoluteTimeGetCurrent() - last_picture, (unsigned long long)v.phys_footprint >> 20, os_proc_available_memory() >> 20, (unsigned long long)m[0] >> 20, (unsigned long long)m[1] >> 20,
             (unsigned long long)m[2] >> 20, (unsigned long long)m[3] >> 20, (unsigned long long)v.virtual_size >> 20, (unsigned long long)v.max_address, uses, list, missing);
    memcpy(now->notes, next, sizeof next);
}
static NSString *device(void) {
    struct utsname u; uname(&u);
    return [NSString stringWithFormat:@"Harbor %s, %s, iOS %@, %.1f GB memory", BUILD, u.machine, UIDevice.currentDevice.systemVersion, NSProcessInfo.processInfo.physicalMemory / 1073741824.0];
}
static NSString *report(const record *r, bool all) {
    NSString *t = text_of(r);
    static const char *const states[] = { "it had not started OpenHarmony", "it was running", "it was in the background", "it had ended as it should" };
    NSMutableString *s = [NSMutableString stringWithFormat:@"Harbor report\n%@\n%@: %s\n\n%@\n", device(), r == now ? @"This run" : @"The run before", r->state >= 0 && r->state < 4 ? states[r->state] : "?", notes_of(r)];
    if (all) { [s appendFormat:@"\nLog\n%@", t]; return s; }
    /* The short one: what stands out, and the end. */
    NSArray *lines = [t componentsSeparatedByString:@"\n"];
    NSMutableArray *out = [NSMutableArray new];
    for (NSString *l in lines)
        if ([l containsString:@" ended, status"] || [l containsString:@"kernel: signal"] || [l containsString:@"called from"] || [l containsString:@"harbor:"] || [l containsString:@"not there:"] || [l containsString:@" log F "] || [l containsString:@"exit with signal"])
            [out addObject:l.length > 300 ? [l substringToIndex:300] : l];
    if (out.count > 300) [out removeObjectsInRange:NSMakeRange(100, out.count - 300)];
    [s appendFormat:@"\nWhat stands out\n%@\n", [out componentsJoinedByString:@"\n"]];
    NSArray *end = lines.count > 250 ? [lines subarrayWithRange:NSMakeRange(lines.count - 250, 250)] : lines;
    [s appendString:@"\nThe end of the log\n"];
    for (NSString *l in end) [s appendFormat:@"%@\n", l.length > 300 ? [l substringToIndex:300] : l];
    return s;
}

/* ---- the screen ---- */
static NSInteger screen_w, screen_h;
@interface Screen : UIView
@property (nonatomic) uint64_t shown;
@property (nonatomic) bool alive;           /* something else than black has been there */
@end
/* Buffers that the graphics chip has drawn go to the screen without being copied by the processor; any other goes there as an image. */
@implementation Screen { UITouch *fingers[10]; id<MTLDevice> chip; id<MTLCommandQueue> queue; id<MTLRenderPipelineState> plain, swapped; CALayer *image; }
+ (Class)layerClass { return CAMetalLayer.class; }
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    chip = MTLCreateSystemDefaultDevice(), queue = [chip newCommandQueue];
    NSString *text = @"#include <metal_stdlib>\nusing namespace metal; struct V { float4 at [[position]]; float2 p; };"
        "vertex V corner(uint i [[vertex_id]]) { float2 v = float2(i & 1, i >> 1) * 2; return { float4(v.x * 2 - 1, 1 - v.y * 2, 0, 1), v }; }"
        "fragment float4 plain(V v [[stage_in]], texture2d<float> t [[texture(0)]]) { constexpr sampler s(filter::linear); return float4(t.sample(s, v.p).rgb, 1); }"
        "fragment float4 swapped(V v [[stage_in]], texture2d<float> t [[texture(0)]]) { constexpr sampler s(filter::linear); return float4(t.sample(s, v.p).bgr, 1); }";
    NSError *e = nil;
    id<MTLLibrary> l = [chip newLibraryWithSource:text options:nil error:&e];
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm, d.vertexFunction = [l newFunctionWithName:@"corner"];
    if (l) {
        d.fragmentFunction = [l newFunctionWithName:@"plain"], plain = [chip newRenderPipelineStateWithDescriptor:d error:&e];
        d.fragmentFunction = [l newFunctionWithName:@"swapped"], swapped = [chip newRenderPipelineStateWithDescriptor:d error:&e];
    }
    if (!plain || !swapped) say([NSString stringWithFormat:@"harbor: no Metal: %@", e]);
    CAMetalLayer *m = (CAMetalLayer *)self.layer;
    m.device = chip, m.pixelFormat = MTLPixelFormatBGRA8Unorm, m.framebufferOnly = YES, m.opaque = YES;
    m.drawableSize = CGSizeMake(screen_w, screen_h);
    image = [CALayer new], image.hidden = YES;
    [self.layer addSublayer:image];
    return self;
}
- (void)layoutSubviews { [super layoutSubviews]; image.frame = self.bounds; ((CAMetalLayer *)self.layer).drawableSize = CGSizeMake(screen_w, screen_h); }
- (bool)draw:(const harbor_frame *)f {
    if (!f->surface || !plain || !swapped) return false;
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:(NSUInteger)f->width height:(NSUInteger)f->height mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [chip newTextureWithDescriptor:d iosurface:(IOSurfaceRef)f->surface plane:0];
    id<CAMetalDrawable> to = t ? [(CAMetalLayer *)self.layer nextDrawable] : nil;
    if (!to) return false;
    MTLRenderPassDescriptor *r = [MTLRenderPassDescriptor renderPassDescriptor];
    r.colorAttachments[0].texture = to.texture, r.colorAttachments[0].loadAction = MTLLoadActionDontCare, r.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> b = [queue commandBuffer];
    id<MTLRenderCommandEncoder> c = [b renderCommandEncoderWithDescriptor:r];
    [c setRenderPipelineState:f->swapped ? swapped : plain], [c setFragmentTexture:t atIndex:0], [c drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3], [c endEncoding];
    [b presentDrawable:to], [b commit];
    return true;
}
- (void)look {
    harbor_frame f;
    if (!harbor_frame_get(&f, self.shown)) return;
    self.shown = f.number, pictures = f.number, last_picture = CFAbsoluteTimeGetCurrent();
    if (f.pixels && !self.alive)
        for (int y = f.height / 20; y < f.height && !self.alive; y += f.height / 10) for (int x = f.width / 20; x < f.width; x += f.width / 10) if (*(const uint32_t *)((const char *)f.pixels + y * f.stride + x * 4) & 0xFFFFFF) { self.alive = true; break; }
    if (f.pixels) {
        bool drawn = [self draw:&f];
        CGImageRef i = NULL;
        if (!drawn) {
            NSData *d = [NSData dataWithBytes:f.pixels length:(NSUInteger)(f.stride * f.height)];
            CGDataProviderRef p = CGDataProviderCreateWithCFData((__bridge CFDataRef)d);
            CGColorSpaceRef c = CGColorSpaceCreateDeviceRGB();
            i = CGImageCreate(f.width, f.height, 8, 32, f.stride, c, f.swapped ? (CGBitmapInfo)kCGImageAlphaNoneSkipLast : kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, p, NULL, false, kCGRenderingIntentDefault);
            CGColorSpaceRelease(c), CGDataProviderRelease(p);
        }
        if (i || !image.hidden) {
            [CATransaction begin]; [CATransaction setDisableActions:YES];
            image.contents = (__bridge id)i, image.hidden = !i;
            [CATransaction commit];
        }
        if (i) CGImageRelease(i);
    }
    harbor_frame_put(&f);
}
- (void)send:(NSSet<UITouch *> *)touches phase:(int)phase {
    for (UITouch *t in touches) {
        int slot = -1;
        for (int i = 0; i < 10; i++) if (fingers[i] == t) slot = i;
        if (slot < 0 && !phase) for (int i = 0; i < 10 && slot < 0; i++) if (!fingers[i]) fingers[slot = i] = t;
        if (slot < 0) continue;
        CGPoint p = [t locationInView:self];
        harbor_touch(slot, phase, (int)(p.x * screen_w / self.bounds.size.width), (int)(p.y * screen_h / self.bounds.size.height));
        if (phase == 2) fingers[slot] = nil;
    }
}
- (void)touchesBegan:(NSSet *)t withEvent:(UIEvent *)e { [self send:t phase:0]; }
- (void)touchesMoved:(NSSet *)t withEvent:(UIEvent *)e { [self send:t phase:1]; }
- (void)touchesEnded:(NSSet *)t withEvent:(UIEvent *)e { [self send:t phase:2]; }
- (void)touchesCancelled:(NSSet *)t withEvent:(UIEvent *)e { [self send:t phase:2]; }
@end

/* ---- settings ---- */
static record *before;                      /* the run before this one */
static NSString *const ERASE = @"erase", *const SHOW_LOG = @"log";

static void copy_from(UIViewController *c, NSString *text) {
    UIPasteboard.generalPasteboard.string = text;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:@"Report copied" message:@"Paste it into the chat." preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
    [c presentViewController:a animated:YES completion:nil];
}
static void share_from(UIViewController *c, UIView *at, NSString *text) {
    NSURL *u = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"Harbor report.txt"]];
    [text writeToURL:u atomically:YES encoding:NSUTF8StringEncoding error:nil];
    UIActivityViewController *a = [[UIActivityViewController alloc] initWithActivityItems:@[ u ] applicationActivities:nil];
    a.popoverPresentationController.sourceView = at;
    [c presentViewController:a animated:YES completion:nil];
}

@interface Settings : UITableViewController
@end
@implementation Settings
- (void)viewDidLoad {
    self.title = @"Settings";
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(done)];
}
- (void)done { [self dismissViewControllerAnimated:YES completion:nil]; }
- (NSInteger)numberOfSectionsInTableView:(UITableView *)t { return 3; }
- (NSInteger)tableView:(UITableView *)t numberOfRowsInSection:(NSInteger)s { return s == 0 ? (before ? 3 : 2) : 1; }
- (NSString *)tableView:(UITableView *)t titleForHeaderInSection:(NSInteger)s { return @[ @"Report", @"Screen", @"Data" ][s]; }
- (NSString *)tableView:(UITableView *)t titleForFooterInSection:(NSInteger)s {
    return @[ @"A report has the phone's model and iOS version, the running programs, memory and OpenHarmony's log. Nothing is sent by itself.", @"The log lies over OpenHarmony's screen.", [device() stringByAppendingString:@"\nErasing happens when Harbor is next opened."] ][s];
}
- (UITableViewCell *)tableView:(UITableView *)t cellForRowAtIndexPath:(NSIndexPath *)p {
    UITableViewCell *c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    if (p.section == 0) c.textLabel.text = @[ @"Copy report", @"Share full report", @"Copy report of the run before" ][p.row];
    else if (p.section == 1) c.textLabel.text = @"Show the log", c.accessoryType = [u boolForKey:SHOW_LOG] ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
    else c.textLabel.text = [u boolForKey:ERASE] ? @"Will be erased; tap to keep it" : @"Erase OpenHarmony's data", c.textLabel.textColor = UIColor.systemRedColor;
    if (p.section == 0) c.textLabel.textColor = UIColor.systemBlueColor;
    return c;
}
- (void)tableView:(UITableView *)t didSelectRowAtIndexPath:(NSIndexPath *)p {
    [t deselectRowAtIndexPath:p animated:YES];
    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    if (p.section == 0) {
        if (p.row < 2 && now->state) note();
        if (p.row == 1) share_from(self, [t cellForRowAtIndexPath:p], report(now, true));
        else copy_from(self, report(p.row ? before : now, false));
    } else {
        NSString *k = p.section == 1 ? SHOW_LOG : ERASE;
        [u setBool:![u boolForKey:k] forKey:k];
        [t reloadData];
    }
}
@end

/* ---- what is there until OpenHarmony draws ---- */
@interface Splash : UIView
@end
@implementation Splash { CAShapeLayer *waves[3]; UILabel *name, *under; }
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    self.backgroundColor = UIColor.blackColor, self.userInteractionEnabled = NO;
    self.isAccessibilityElement = YES, self.accessibilityLabel = @"Harbor, powered by OpenHarmony, is starting";
    for (int i = 0; i < 3; i++) {
        waves[i] = [CAShapeLayer new];
        waves[i].fillColor = NULL, waves[i].lineWidth = 5, waves[i].lineCap = kCALineCapRound;
        waves[i].strokeColor = [UIColor colorWithRed:0.35 - 0.1 * i green:0.78 - 0.14 * i blue:1 alpha:1].CGColor;
        [self.layer addSublayer:waves[i]];
    }
    name = [UILabel new], name.text = @"Harbor", name.textColor = UIColor.whiteColor, name.font = [UIFont systemFontOfSize:44 weight:UIFontWeightSemibold];
    under = [UILabel new], under.text = @"powered by OpenHarmony", under.textColor = [UIColor colorWithWhite:0.65 alpha:1], under.font = [UIFont systemFontOfSize:17 weight:UIFontWeightRegular];
    for (UILabel *l in @[ name, under ]) l.textAlignment = NSTextAlignmentCenter, [self addSubview:l];
    return self;
}
- (void)layoutSubviews {
    CGFloat w = self.bounds.size.width, y = self.bounds.size.height * 0.4, x = w / 2 - 60;
    for (int i = 0; i < 3; i++) {
        UIBezierPath *p = [UIBezierPath bezierPath]; CGFloat in = i * 16, at = y + i * 18;
        [p moveToPoint:CGPointMake(x + in, at)];
        [p addCurveToPoint:CGPointMake(w / 2, at) controlPoint1:CGPointMake(x + in + (60 - in) / 3, at - 18) controlPoint2:CGPointMake(w / 2 - (60 - in) / 3, at - 18)];
        [p addCurveToPoint:CGPointMake(x + 120 - in, at) controlPoint1:CGPointMake(w / 2 + (60 - in) / 3, at + 18) controlPoint2:CGPointMake(x + 120 - in - (60 - in) / 3, at + 18)];
        waves[i].path = p.CGPath;
    }
    name.frame = CGRectMake(0, y + 74, w, 54), under.frame = CGRectMake(0, y + 130, w, 24);
}
- (void)didMoveToWindow {
    if (!self.window) return;
    bool calm = UIAccessibilityIsReduceMotionEnabled();
    for (int i = 0; i < 3; i++) {
        CABasicAnimation *draw = [CABasicAnimation animationWithKeyPath:calm ? @"opacity" : @"strokeEnd"];
        draw.fromValue = calm ? @0.35 : @0, draw.toValue = @1, draw.duration = 1.4, draw.beginTime = CACurrentMediaTime() + 0.18 * i, draw.fillMode = kCAFillModeBackwards;
        draw.autoreverses = YES, draw.repeatCount = HUGE_VALF, draw.removedOnCompletion = NO;
        draw.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
        [waves[i] addAnimation:draw forKey:@"draw"];
    }
    name.alpha = under.alpha = 0;
    [UIView animateWithDuration:0.9 delay:0.3 options:0 animations:^{ self->name.alpha = 1; } completion:nil];
    [UIView animateWithDuration:0.9 delay:0.9 options:0 animations:^{ self->under.alpha = 1; } completion:nil];
}
@end

/* ---- the one view controller ---- */
enum { BAR = 60 };                          /* points below OpenHarmony's screen, for the buttons: swiping up there belongs to iOS */
@interface Main : UIViewController
@end
@implementation Main { Screen *screen; Splash *splash; UIStackView *bar; UITextView *log; UIView *crash; UIButton *gear; CADisplayLink *link; NSTimer *timer; uint64_t logged; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return NO; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

- (UIButton *)button:(NSString *)title action:(SEL)action main:(BOOL)main {
    UIButtonConfiguration *c = main ? UIButtonConfiguration.filledButtonConfiguration : UIButtonConfiguration.grayButtonConfiguration;
    c.title = title, c.buttonSize = UIButtonConfigurationSizeLarge;
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:nil];
    [b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return b;
}
- (UIButton *)key:(int)code image:(NSString *)image name:(NSString *)name {
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.image = [UIImage systemImageNamed:image], c.baseForegroundColor = UIColor.whiteColor;
    c.preferredSymbolConfigurationForImage = [UIImageSymbolConfiguration configurationWithPointSize:18 weight:UIImageSymbolWeightMedium];
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:nil];
    b.tag = code, b.accessibilityLabel = name;
    if (code == 158) b.configurationUpdateHandler = ^(UIButton *k) { k.imageView.transform = CGAffineTransformMakeRotation(-M_PI_2); };
    [b addTarget:self action:@selector(keyDown:) forControlEvents:UIControlEventTouchDown];
    [b addTarget:self action:@selector(keyUp:) forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
    return b;
}
- (void)keyDown:(UIButton *)b { harbor_button((int)b.tag, true); }
- (void)keyUp:(UIButton *)b { harbor_button((int)b.tag, false); }
- (void)viewDidLoad {
    UIView *v = self.view;
    v.backgroundColor = UIColor.blackColor;
    screen = [[Screen alloc] initWithFrame:v.bounds];
    screen.multipleTouchEnabled = YES;
    [v addSubview:screen];
    splash = [[Splash alloc] initWithFrame:v.bounds];
    [v addSubview:splash];
    log = [[UITextView alloc] initWithFrame:v.bounds];
    log.editable = NO, log.selectable = NO, log.userInteractionEnabled = NO;
    log.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6], log.textColor = [UIColor colorWithWhite:0.85 alpha:1];
    log.font = [UIFont monospacedSystemFontOfSize:9 weight:UIFontWeightRegular];
    [v addSubview:log];
    bar = [[UIStackView alloc] initWithArrangedSubviews:@[ [self key:158 image:@"triangle" name:@"Back"], [self key:172 image:@"circle" name:@"Home"], [self key:640 image:@"square" name:@"Recent apps"] ]];
    bar.distribution = UIStackViewDistributionFillEqually, bar.hidden = YES;
    [v addSubview:bar];
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.image = [UIImage systemImageNamed:@"gearshape"], c.baseForegroundColor = [UIColor colorWithWhite:0.5 alpha:1];
    c.preferredSymbolConfigurationForImage = [UIImageSymbolConfiguration configurationWithPointSize:14];
    gear = [UIButton buttonWithConfiguration:c primaryAction:nil];
    gear.accessibilityLabel = @"Harbor settings and report";
    [gear addTarget:self action:@selector(settings) forControlEvents:UIControlEventTouchUpInside];
    [v addSubview:gear];
    if (before && before->state == 1) [self showCrash]; else [self start];
}
- (void)viewDidLayoutSubviews {
    CGRect b = self.view.bounds; UIEdgeInsets s = self.view.safeAreaInsets;
    CGFloat room = b.size.height - BAR, scale = MIN(b.size.width / screen_w, room / screen_h);
    screen.bounds = CGRectMake(0, 0, screen_w * scale, screen_h * scale), screen.center = CGPointMake(CGRectGetMidX(b), room / 2);
    splash.frame = b, log.frame = UIEdgeInsetsInsetRect(b, s);
    bar.frame = CGRectMake(b.size.width * 0.14, room, b.size.width * 0.72, 44);
    gear.frame = CGRectMake(b.size.width - 60, room, 44, 44);
    crash.frame = b;
}
- (void)settings {
    UINavigationController *n = [[UINavigationController alloc] initWithRootViewController:[[Settings alloc] initWithStyle:UITableViewStyleInsetGrouped]];
    [self presentViewController:n animated:YES completion:nil];
}
- (void)showCrash {
    crash = [[UIView alloc] initWithFrame:self.view.bounds];
    crash.backgroundColor = UIColor.systemBackgroundColor;
    UILabel *title = [UILabel new], *text = [UILabel new];
    title.text = @"Harbor stopped unexpectedly", title.font = [UIFont preferredFontForTextStyle:UIFontTextStyleTitle1], title.numberOfLines = 0;
    text.text = @"The last run did not end as it should. Copy the report and paste it into the chat, so that it can be fixed.", text.numberOfLines = 0;
    text.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody], text.textColor = UIColor.secondaryLabelColor;
    UIStackView *s = [[UIStackView alloc] initWithArrangedSubviews:@[ title, text, [self button:@"Copy report" action:@selector(copyBefore) main:YES], [self button:@"Share full report" action:@selector(shareBefore:) main:NO], [self button:@"Start OpenHarmony" action:@selector(startAgain) main:NO] ]];
    s.axis = UILayoutConstraintAxisVertical, s.spacing = 16, s.translatesAutoresizingMaskIntoConstraints = NO;
    [crash addSubview:s];
    [self.view addSubview:crash];
    UILayoutGuide *g = crash.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[ [s.centerYAnchor constraintEqualToAnchor:g.centerYAnchor], [s.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:24], [s.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-24] ]];
}
- (void)copyBefore { copy_from(self, report(before, false)); }
- (void)shareBefore:(UIView *)b { share_from(self, b, report(before, true)); }
- (void)startAgain { [crash removeFromSuperview]; crash = nil; [self start]; }

- (void)start {
    link = [CADisplayLink displayLinkWithTarget:self selector:@selector(frame)];
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    timer = [NSTimer scheduledTimerWithTimeInterval:1 target:self selector:@selector(second) userInfo:nil repeats:YES];
    now->state = 1, began = CFAbsoluteTimeGetCurrent();
    harbor_screen((int)screen_w, (int)screen_h, 60);
    NSThread *t = [[NSThread alloc] initWithBlock:^{
        NSFileManager *m = NSFileManager.defaultManager;
        NSString *root = in_folder(@"root"), *system = [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"system"];
        if ([NSUserDefaults.standardUserDefaults boolForKey:ERASE]) {
            say(@"harbor: erasing OpenHarmony's data");
            [m removeItemAtPath:root error:nil];
            [NSUserDefaults.standardUserDefaults setBool:NO forKey:ERASE];
        }
        [m createDirectoryAtPath:root withIntermediateDirectories:YES attributes:nil error:nil];
        char why[256] = "";
        say([@"harbor: " stringByAppendingString:device()]);
        if (!harbor_init(system.fileSystemRepresentation, root.fileSystemRepresentation, output, NULL, why, sizeof why)) { say([NSString stringWithFormat:@"harbor: cannot start: %s", why]); return; }
        const char *echo[] = { "/system/bin/toybox", "uname", "-a", NULL };
        int p = harbor_start(echo[0], echo, why, sizeof why);
        say([NSString stringWithFormat:@"harbor: the first program ended with %d %s", p < 0 ? p : harbor_wait(p, 20000), why]);
        p = harbor_boot(why, sizeof why);
        if (p < 0) { say([NSString stringWithFormat:@"harbor: cannot boot: %s", why]); return; }
        /* OpenHarmony asks for the time zone early, and its own is London. */
        sleep(2);
        const char *zone[] = { "/system/bin/param", "set", "persist.time.timezone", NSTimeZone.localTimeZone.name.UTF8String, NULL };
        harbor_start(zone[0], zone, why, sizeof why);
        say([NSString stringWithFormat:@"harbor: OpenHarmony ended with %d", harbor_wait(p, 0)]);
    }];
    t.stackSize = 4 << 20;
    [t start];
}
- (void)frame {
    [screen look];
    if (!splash || !screen.alive) return;
    UIView *over = splash; splash = nil;
    bar.hidden = NO;
    [UIView animateWithDuration:0.5 animations:^{ over.alpha = 0; } completion:^(BOOL done) { [over removeFromSuperview]; }];
}
- (void)second {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ static os_unfair_lock one = OS_UNFAIR_LOCK_INIT; if (os_unfair_lock_trylock(&one)) { note(); os_unfair_lock_unlock(&one); } });
    log.hidden = ![NSUserDefaults.standardUserDefaults boolForKey:SHOW_LOG];
    if (log.hidden || logged == now->written) return;
    logged = now->written;
    /* The last screenful is enough here. */
    char b[6001]; uint64_t n = MIN(logged, (uint64_t)6000);
    for (uint64_t i = 0; i < n; i++) { unsigned char c = (unsigned char)now->text[(logged - n + i) % RING]; b[i] = c == '\n' || (c >= 32 && c < 127) ? (char)c : '?'; }
    b[n] = 0;
    uint64_t m[4]; harbor_memory(m);
    log.text = [NSString stringWithFormat:@"OpenHarmony is starting: %d programs after %.0f s, %zu MB memory left\n\n%s", harbor_running(), CFAbsoluteTimeGetCurrent() - began, os_proc_available_memory() >> 20, b];
    [log scrollRangeToVisible:NSMakeRange(log.text.length, 0)];
}
@end

@interface App : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@end
@implementation App
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o {
    NSFileManager *m = NSFileManager.defaultManager;
    [m createDirectoryAtPath:folder() withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *this = in_folder(@"log"), *last = in_folder(@"log-before");
    if ([m fileExistsAtPath:this]) { [m removeItemAtPath:last error:nil]; [m moveItemAtPath:this toPath:last error:nil]; }
    before = map(last, false), now = map(this, true);
    if (!now) now = calloc(1, sizeof *now);
    setenv("HARBOR_VERBOSE", "1", 1);
    CGSize s = UIScreen.mainScreen.nativeBounds.size;
    screen_w = (NSInteger)s.width, screen_h = (NSInteger)(s.height - BAR * UIScreen.mainScreen.nativeScale) & ~1;
    a.idleTimerDisabled = YES;
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [Main new];
    [self.window makeKeyAndVisible];
    return YES;
}
- (void)applicationDidEnterBackground:(UIApplication *)a { if (now->state == 1) now->state = 2; }
- (void)applicationWillEnterForeground:(UIApplication *)a { if (now->state == 2) now->state = 1; }
- (void)applicationWillTerminate:(UIApplication *)a { now->state = 3; }
- (void)applicationDidReceiveMemoryWarning:(UIApplication *)a { say([NSString stringWithFormat:@"harbor: iOS warns about memory, %zu MB left", os_proc_available_memory() >> 20]); }
@end

int main(int argc, char **argv) { @autoreleasepool { return UIApplicationMain(argc, argv, nil, @"App"); } }
