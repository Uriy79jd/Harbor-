/* What is there until OpenHarmony draws: "HARBOR" comes letter by letter, light glints at its corners, it turns white and goes; dust gathers to a
 * ring, and the ring is the O of "OpenHarmony". All of it is handed to iOS at once and played by iOS, since the processor is busy starting a system. */
#import <CoreText/CoreText.h>
#import <UIKit/UIKit.h>
#import "start.h"

enum { DUST = 420 };
static const double LETTERS[] = { 0.75, 1.25, 0.2, 1.0, 1.5, 0.5 };        /* when each letter of HARBOR comes, in seconds */
static const double GLINT = 1.9, GONE = 4.1, RING = 6.35, REST = 7.6;

static CAKeyframeAnimation *turn(NSString *what, double from, double length, NSArray *values, NSArray<NSNumber *> *times) {
    CAKeyframeAnimation *a = [CAKeyframeAnimation animationWithKeyPath:what];
    a.values = values, a.keyTimes = times, a.beginTime = from, a.duration = length;
    a.fillMode = kCAFillModeBoth, a.removedOnCompletion = NO;
    return a;
}
static CAMediaTimingFunction *soft(void) { return [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut]; }
static CGPathRef letter(CTFontRef f, unichar c, CGFloat *wide) CF_RETURNS_RETAINED;
static CGPathRef letter(CTFontRef f, unichar c, CGFloat *wide) {           /* with y going down, on the line y = 0 */
    CGGlyph g = 0; CGSize s = CGSizeZero; CGAffineTransform over = CGAffineTransformMakeScale(1, -1);
    CTFontGetGlyphsForCharacters(f, &c, &g, 1);
    CTFontGetAdvancesForGlyphs(f, kCTFontOrientationHorizontal, &g, &s, 1);
    *wide = s.width;
    CGPathRef p = CTFontCreatePathForGlyph(f, g, &over);
    return p ?: CGPathCreateMutable();
}
static UIImage *glow(CGFloat size, NSArray<UIColor *> *colors, const CGFloat *at) {
    return [[[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)] imageWithActions:^(UIGraphicsImageRendererContext *r) {
        NSMutableArray *c = [NSMutableArray new];
        for (UIColor *u in colors) [c addObject:(id)u.CGColor];
        CGColorSpaceRef s = CGColorSpaceCreateDeviceRGB();
        CGGradientRef g = CGGradientCreateWithColors(s, (__bridge CFArrayRef)c, at);
        CGContextDrawRadialGradient(r.CGContext, g, CGPointMake(size / 2, size / 2), 0, CGPointMake(size / 2, size / 2), size / 2, 0);
        CGGradientRelease(g), CGColorSpaceRelease(s);
    }];
}
static double chance(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return (*s >> 8) / 16777216.0; }

@implementation Splash { CALayer *all; CGSize made; CFTimeInterval began; }
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    self.backgroundColor = UIColor.blackColor, self.userInteractionEnabled = NO, self.clipsToBounds = YES;
    self.isAccessibilityElement = YES, self.accessibilityLabel = @"Harbor, powered by OpenHarmony, is starting";
    return self;
}
- (bool)over { return began && CACurrentMediaTime() - began > REST + 0.4; }
- (void)layoutSubviews {
    [super layoutSubviews];
    if (!self.window || CGSizeEqualToSize(made, self.bounds.size) || self.bounds.size.width < 1) return;
    made = self.bounds.size;
    if (!began) began = CACurrentMediaTime();
    [all removeFromSuperlayer];
    all = [CALayer new], all.frame = self.bounds, all.beginTime = [self.layer convertTime:began fromLayer:nil], all.fillMode = kCAFillModeBoth;       /* so that a turned phone goes on where it was */
    [self.layer addSublayer:all];
    CGPoint middle = CGPointMake(made.width / 2, made.height * 0.47);
    [self harbor:middle], [self name:middle];
}

- (void)harbor:(CGPoint)middle {
    static const char text[] = "HARBOR";
    CGFloat w = MIN(made.width, made.height) * 0.52, wide[6], sum = 0;
    CTFontRef f = (__bridge_retained CTFontRef)[UIFont systemFontOfSize:100 weight:UIFontWeightBold];
    CGPathRef p[6];
    for (int i = 0; i < 6; i++) p[i] = letter(f, text[i], &wide[i]), sum += wide[i] + 5;
    CGFloat scale = w / (sum - 5), high = CTFontGetCapHeight(f) * scale, x = middle.x - w / 2, base = middle.y + high / 2;
    CGAffineTransform small = CGAffineTransformMakeScale(scale, scale);
    CALayer *word = [CALayer new]; word.frame = all.bounds;
    for (int i = 0; i < 6; i++) {
        CAShapeLayer *s = [CAShapeLayer new];
        CGPathRef q = CGPathCreateCopyByTransformingPath(p[i], &small);
        s.path = q, s.fillColor = UIColor.whiteColor.CGColor, s.position = CGPointMake(x, base), s.opacity = 0;
        CGPathRelease(q), CGPathRelease(p[i]);
        [s addAnimation:turn(@"opacity", LETTERS[i], 3.3 - LETTERS[i], @[ @0, @0.36, @0.36, @1 ], @[ @0, @(0.4 / (3.3 - LETTERS[i])), @((2.3 - LETTERS[i]) / (3.3 - LETTERS[i])), @1 ]) forKey:@"come"];
        CAGradientLayer *edge = [CAGradientLayer new];              /* the light runs over it from the left */
        edge.frame = CGRectMake(-2, -high * 1.2, wide[i] * scale + 4, high * 1.4), edge.startPoint = CGPointMake(0, 0.5), edge.endPoint = CGPointMake(1, 0.5);
        edge.colors = @[ (id)UIColor.whiteColor.CGColor, (id)UIColor.clearColor.CGColor ], edge.locations = @[ @1, @1.6 ];
        [edge addAnimation:turn(@"locations", LETTERS[i], 0.45, @[ @[ @-0.6, @0 ], @[ @1, @1.6 ] ], @[ @0, @1 ]) forKey:@"run"];
        s.mask = edge;
        [word addSublayer:s];
        x += (wide[i] + 5) * scale;
    }
    CFRelease(f);
    [word addAnimation:turn(@"opacity", GONE - 0.1, 0.3, @[ @1, @0 ], @[ @0, @1 ]) forKey:@"go"];
    [all addSublayer:word];
    if (UIAccessibilityIsReduceMotionEnabled()) return;
    const CGPoint corner[2] = { { middle.x - w / 2 + 2, base }, { middle.x + w / 2, base - high } };
    for (int i = 0; i < 2; i++) for (int part = 0; part < 3; part++) {      /* a wide haze, a streak, a spark */
        const CGFloat power = i ? 0.6 : 1, size[3][2] = { { made.width * 0.9, made.width * 0.9 }, { made.width * 1.5, 5 }, { 34, 34 } };
        UIColor *blue = [UIColor colorWithRed:0.18 green:0.32 blue:1 alpha:part ? 0.95 : 0.3];
        CALayer *g = [CALayer new];
        const CGFloat at[3] = { 0, part == 2 ? 0.22 : 0.35, 1 };
        g.contents = (id)glow(part == 1 ? 256 : 128, part == 2 ? @[ UIColor.whiteColor, blue, [blue colorWithAlphaComponent:0] ] : @[ blue, [blue colorWithAlphaComponent:part ? 0.3 : 0.09], [blue colorWithAlphaComponent:0] ], at).CGImage;
        g.bounds = CGRectMake(0, 0, size[part][0] * (part == 1 ? 1 : power), size[part][1] * power), g.position = corner[i], g.opacity = 0;
        [g addAnimation:turn(@"opacity", GLINT + 0.05 * i, 1.0, @[ @0, @(power), @(power), @0 ], @[ @0, @0.2, @0.5, @1 ]) forKey:@"glint"];
        if (part == 1) [g addAnimation:turn(@"transform.scale.x", GLINT, 1.0, @[ @0.2, @1, @0.5 ], @[ @0, @0.35, @1 ]) forKey:@"stretch"];
        [all addSublayer:g];
    }
}

- (void)name:(CGPoint)middle {
    static const char text[] = "OpenHarmony";
    enum { N = sizeof text - 1 };
    CTFontRef f = (__bridge_retained CTFontRef)[UIFont systemFontOfSize:100 weight:UIFontWeightMedium];
    CGFloat w = MIN(made.width, made.height) * 0.62, wide[N], sum = 0; CGPathRef p[N];
    for (int i = 0; i < N; i++) p[i] = letter(f, text[i], &wide[i]), sum += wide[i];
    CGFloat scale = w / sum, high = CTFontGetCapHeight(f) * scale;
    CGAffineTransform small = CGAffineTransformMakeScale(scale, scale);
    CGPathRef o = CGPathCreateCopyByTransformingPath(p[0], &small);
    CGRect box = CGPathGetPathBoundingBox(o);
    CGFloat radius = MIN(made.width, made.height) * 0.115, large = radius * 2 / box.size.height, left = middle.x - w / 2, base = middle.y + high / 2;
    CGPoint round = CGPointMake(left + CGRectGetMidX(box), base + CGRectGetMidY(box));       /* the middle of the O at rest */
    /* The word lies around the middle of its O, which begins in the middle of the screen. */
    CALayer *word = [CALayer new]; word.position = round;
    CGFloat x = left;
    for (int i = 0; i < N; i++) {
        CAShapeLayer *s = [CAShapeLayer new];
        CGPathRef q = CGPathCreateCopyByTransformingPath(p[i], &small);
        s.path = q, s.fillColor = UIColor.whiteColor.CGColor, s.position = CGPointMake(x - round.x, base - round.y);
        CGPathRelease(q), CGPathRelease(p[i]);
        double from = i ? RING - 0.45 + 0.055 * i : RING - 0.25;
        if (i) [s addAnimation:turn(@"opacity", from, REST - from, @[ @0, @0.3, @1 ], @[ @0, @0.45, @1 ]) forKey:@"come"];
        else [s addAnimation:turn(@"opacity", from, 0.4, @[ @0, @1 ], @[ @0, @1 ]) forKey:@"come"];
        [word addSublayer:s];
        x += wide[i] * scale;
    }
    CAShapeLayer *line = [CAShapeLayer new];
    line.path = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(-box.size.width * 0.36, 0, box.size.width * 0.72, MAX(2, high * 0.12)) cornerRadius:1].CGPath;
    line.position = CGPointMake(0, box.size.height / 2 + high * 0.2), line.fillColor = [UIColor colorWithRed:0.16 green:0.42 blue:1 alpha:1].CGColor;
    [line addAnimation:turn(@"opacity", RING + 0.4, 0.5, @[ @0, @1 ], @[ @0, @1 ]) forKey:@"come"];
    [line addAnimation:turn(@"transform.scale.x", RING + 0.4, 0.5, @[ @0.1, @1 ], @[ @0, @1 ]) forKey:@"grow"];
    [word addSublayer:line];
    bool calm = UIAccessibilityIsReduceMotionEnabled();
    if (!calm) {
        CAKeyframeAnimation *shrink = turn(@"transform.scale", RING - 0.1, REST - RING, @[ @(large), @1 ], @[ @0, @1 ]), *move = turn(@"position", RING - 0.1, REST - RING, @[ [NSValue valueWithCGPoint:middle], [NSValue valueWithCGPoint:round] ], @[ @0, @1 ]);
        shrink.timingFunctions = move.timingFunctions = @[ soft() ];
        [word addAnimation:shrink forKey:@"shrink"], [word addAnimation:move forKey:@"move"];
        /* It takes a while yet: the line breathes, so that one sees it goes on. */
        CABasicAnimation *breathe = [CABasicAnimation animationWithKeyPath:@"fillColor"];
        breathe.toValue = (id)[UIColor colorWithRed:0.45 green:0.75 blue:1 alpha:1].CGColor, breathe.beginTime = REST + 0.3, breathe.duration = 1.1, breathe.autoreverses = YES, breathe.repeatCount = HUGE_VALF, breathe.removedOnCompletion = NO;
        breathe.timingFunction = soft();
        [line addAnimation:breathe forKey:@"breathe"];
        [self dust:middle rx:(box.size.width - high * 0.15) / 2 * large ry:(box.size.height - high * 0.15) / 2 * large];
    }
    [all addSublayer:word];
    CGPathRelease(o), CFRelease(f);
}

- (void)dust:(CGPoint)middle rx:(CGFloat)rx ry:(CGFloat)ry {
    const CGFloat at[3] = { 0, 0.3, 1 };
    id spot = (id)glow(24, @[ UIColor.whiteColor, [UIColor colorWithRed:0.85 green:0.9 blue:1 alpha:0.75], [UIColor colorWithRed:0.6 green:0.7 blue:1 alpha:0] ], at).CGImage;
    CALayer *cloud = [CALayer new]; cloud.position = middle;
    uint32_t s = 7;
    for (int i = 0; i < DUST; i++) {
        double angle = chance(&s) * 2 * M_PI, far = 0.25 + 1.0 * chance(&s), late = chance(&s), big = chance(&s), off = (chance(&s) + chance(&s) - 1) * 0.16, twist = 0.5 + 0.7 * chance(&s);
        bool stray = i % 12 == 0;                               /* some never arrive */
        CALayer *d = [CALayer new];
        CGFloat size = big > 0.97 ? 11 : 2.5 + 3.5 * big * big;
        d.contents = spot, d.bounds = CGRectMake(0, 0, size, size), d.opacity = 0;
        NSMutableArray *way = [NSMutableArray new], *when = [NSMutableArray new];
        for (int k = 0; k <= 12; k++) {
            double t = k / 12.0, e = MIN(1, t * (1.15 + 0.35 * (1 - late))); e = e * e * (3 - 2 * e);
            if (stray) e *= 0.55;
            double a = angle - twist * (1 - e) - 0.35 * t, rest = 1 - e;
            [way addObject:[NSValue valueWithCGPoint:CGPointMake(cos(a) * (rx * (1 + off) * e + made.width * far * rest), sin(a) * (ry * (1 + off) * e + made.width * far * 1.25 * rest))]];
            [when addObject:@(t)];
        }
        CAKeyframeAnimation *go = turn(@"position", GONE, RING - GONE, way, when);
        go.calculationMode = kCAAnimationCubic;
        [d addAnimation:go forKey:@"go"];
        double bright = stray ? 0.35 : 0.55 + 0.45 * chance(&s);
        [d addAnimation:turn(@"opacity", GONE, RING + 0.15 - GONE, @[ @0, @(bright), @(bright * 0.6), @(bright), stray ? @0 : @(bright), @0 ], @[ @0, @(0.08 + 0.14 * late), @0.5, @0.72, @0.9, @1 ]) forKey:@"shine"];
        [cloud addSublayer:d];
    }
    [all addSublayer:cloud];
}
@end
