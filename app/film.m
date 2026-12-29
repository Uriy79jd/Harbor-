/* The iPhone's cameras for OpenHarmony: on while one of its programs films, off otherwise. iOS asks the person the first time. */
#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>
#include "../kernel/harbor.h"

@interface Film : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@end
static void (*tell)(NSString *);
static dispatch_queue_t work, pictures;     /* turning on and off; what the camera sees */
static AVCaptureSession *session;
static Film *film;
static int filming = -1;                    /* which camera; only on `work` */

@implementation Film {
    @public int which; bool first;
}
- (void)captureOutput:(AVCaptureOutput *)o didOutputSampleBuffer:(CMSampleBufferRef)s fromConnection:(AVCaptureConnection *)c {
    CVPixelBufferRef p = CMSampleBufferGetImageBuffer(s);
    if (!p || CVPixelBufferLockBaseAddress(p, kCVPixelBufferLock_ReadOnly)) return;
    if (CVPixelBufferGetPlaneCount(p) == 2) {
        size_t w = CVPixelBufferGetWidth(p), h = CVPixelBufferGetHeight(p);
        if (!first) { first = true; tell([NSString stringWithFormat:@"harbor: the camera gives pictures of %zux%zu", w, h]); }
        harbor_camera_picture(which, CVPixelBufferGetBaseAddressOfPlane(p, 0), CVPixelBufferGetBytesPerRowOfPlane(p, 0), CVPixelBufferGetBaseAddressOfPlane(p, 1), CVPixelBufferGetBytesPerRowOfPlane(p, 1), (int)w, (int)h);
    }
    CVPixelBufferUnlockBaseAddress(p, kCVPixelBufferLock_ReadOnly);
}
@end

static void stop(void) {
    [session stopRunning];
    session = nil, film = nil, filming = -1;
}
/* The camera's own way of filming that has this shape and is no smaller than needed: iOS's presets for more than 640x480 are all wide, and cut off the top and bottom. */
static AVCaptureDeviceFormat *of_shape(AVCaptureDevice *d, int width, int height, int fps) {
    AVCaptureDeviceFormat *best = nil; int least = INT_MAX;
    for (AVCaptureDeviceFormat *f in d.formats) {
        CMVideoDimensions z = CMVideoFormatDescriptionGetDimensions(f.formatDescription);
        if (CMFormatDescriptionGetMediaSubType(f.formatDescription) != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || z.width * height != z.height * width || z.width < width || z.width > 2 * width || z.width >= least) continue;
        for (AVFrameRateRange *r in f.videoSupportedFrameRateRanges) if (fps >= r.minFrameRate && fps <= r.maxFrameRate) best = f, least = z.width;
    }
    return best;
}
static NSString *start(int which, int width, int height, int fps) {
    AVCaptureDevice *d = [AVCaptureDevice defaultDeviceWithDeviceType:AVCaptureDeviceTypeBuiltInWideAngleCamera mediaType:AVMediaTypeVideo position:which ? AVCaptureDevicePositionFront : AVCaptureDevicePositionBack];
    if (!d) return @"iOS shows no such camera";
    NSError *e = nil;
    AVCaptureDeviceInput *in = [AVCaptureDeviceInput deviceInputWithDevice:d error:&e];
    if (!in) return e.localizedDescription;
    AVCaptureSession *s = [AVCaptureSession new];
    AVCaptureVideoDataOutput *out = [AVCaptureVideoDataOutput new];
    out.videoSettings = @{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) };
    out.alwaysDiscardsLateVideoFrames = YES;
    [s beginConfiguration];
    s.automaticallyConfiguresApplicationAudioSession = NO;        /* sound.m does */
    AVCaptureSessionPreset wish = height > 720 ? AVCaptureSessionPreset1920x1080 : height > 480 ? AVCaptureSessionPreset1280x720 : AVCaptureSessionPreset640x480;
    if ([s canSetSessionPreset:wish]) s.sessionPreset = wish;
    if (![s canAddInput:in] || ![s canAddOutput:out]) { [s commitConfiguration]; return @"iOS does not let it film"; }
    [s addInput:in], [s addOutput:out];
    AVCaptureConnection *c = [out connectionWithMediaType:AVMediaTypeVideo];
    if (@available(iOS 17, *)) { if ([c isVideoRotationAngleSupported:0]) c.videoRotationAngle = 0; }        /* as the sensor sees it */
    else if (c.isVideoOrientationSupported) c.videoOrientation = AVCaptureVideoOrientationLandscapeRight;
    if (c.isVideoMirroringSupported) c.automaticallyAdjustsVideoMirroring = NO, c.videoMirrored = NO;
    AVCaptureDeviceFormat *shape = of_shape(d, width, height, fps);
    if (shape && [d lockForConfiguration:nil]) { d.activeFormat = shape; [d unlockForConfiguration]; }
    [s commitConfiguration];
    for (AVFrameRateRange *r in d.activeFormat.videoSupportedFrameRateRanges) if (fps >= r.minFrameRate && fps <= r.maxFrameRate && [d lockForConfiguration:nil]) {
        d.activeVideoMinFrameDuration = d.activeVideoMaxFrameDuration = CMTimeMake(1, fps);
        [d unlockForConfiguration];
        break;
    }
    film = [Film new], film->which = which;
    [out setSampleBufferDelegate:film queue:pictures];
    session = s, filming = which;
    [NSNotificationCenter.defaultCenter addObserverForName:AVCaptureSessionRuntimeErrorNotification object:s queue:nil usingBlock:^(NSNotification *n) {
        NSError *wrong = n.userInfo[AVCaptureSessionErrorKey];
        tell([NSString stringWithFormat:@"harbor: the camera stopped: %@", wrong.localizedDescription]);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), work, ^{ if (session == n.object) [session startRunning]; });
    }];
    [s startRunning];
    return s.isRunning ? nil : @"iOS did not turn it on";
}

/* Without iOS's leave the camera app would only show black, and not say why. */
static void not_allowed(void) {
    static bool told;
    if (told) return;
    told = true;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *over = UIApplication.sharedApplication.delegate.window.rootViewController;
        UIAlertController *a = [UIAlertController alertControllerWithTitle:@"The camera is switched off for this app" message:@"iOS does not let Harbor use the camera, so its picture stays black. Switch Camera on in iOS's Settings (with LiveContainer, on LiveContainer's page), then open the camera again." preferredStyle:UIAlertControllerStyleAlert];
        [a addAction:[UIAlertAction actionWithTitle:@"Later" style:UIAlertActionStyleCancel handler:nil]];
        [a addAction:[UIAlertAction actionWithTitle:@"Open Settings" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [UIApplication.sharedApplication openURL:[NSURL URLWithString:UIApplicationOpenSettingsURLString] options:@{} completionHandler:nil]; }]];
        [over presentViewController:a animated:YES completion:nil];
    });
}

/* From a thread of a program, which does not wait. */
static void turn(int which, int width, int height, int fps) {
    dispatch_async(work, ^{
        if (!width) { if (filming == which) { stop(); tell(@"harbor: camera off"); } return; }
        if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo] == AVAuthorizationStatusNotDetermined) {
            tell(@"harbor: asking iOS for the camera");
            dispatch_semaphore_t asked = dispatch_semaphore_create(0);
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL yes) { dispatch_semaphore_signal(asked); }];
            dispatch_semaphore_wait(asked, DISPATCH_TIME_FOREVER);
        }
        stop();
        AVAuthorizationStatus may = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
        NSString *why = nil;
        if (may != AVAuthorizationStatusAuthorized) why = @"not allowed in iOS's settings", not_allowed();
        else @try { why = start(which, width, height, fps); } @catch (NSException *x) { why = x.reason ?: x.name; stop(); }
        tell([NSString stringWithFormat:@"harbor: %s camera, %dx%d, %d a second: %@", which ? "front" : "back", width, height, fps, why ?: @"on"]);
    });
}

/* Before booting. */
void film_ready(void (*say)(NSString *)) {
    tell = say;
    if (![NSBundle.mainBundle objectForInfoDictionaryKey:@"NSCameraUsageDescription"]) { say(@"harbor: no camera: the app does not say what for"); return; }       /* iOS ends an app that films without saying why */
    work = dispatch_queue_create("harbor.camera", DISPATCH_QUEUE_SERIAL), pictures = dispatch_queue_create("harbor.pictures", DISPATCH_QUEUE_SERIAL);
    harbor_cameras(turn);
}
