/* Shows the start animation at fixed moments and writes each as a picture into the folder named by HARBOR_SHOTS. */
#import "../app/start.h"
@interface Test : UIResponder <UIApplicationDelegate>
@property UIWindow *window;
@end
@implementation Test
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [UIViewController new];
    UIView *v = self.window.rootViewController.view; v.backgroundColor = UIColor.blackColor;
    v.layer.speed = 0, v.layer.timeOffset = 1000;
    [self.window makeKeyAndVisible];
    [v addSubview:[[Splash alloc] initWithFrame:v.bounds]];
    [v layoutIfNeeded];
    [self shot:0 of:v];
    return YES;
}
- (void)shot:(int)n of:(UIView *)v {
    static const double at[] = { 0.5, 1.2, 1.8, 2.15, 2.4, 2.9, 3.5, 4.2, 4.6, 5.0, 5.4, 5.8, 6.1, 6.35, 6.6, 6.9, 7.2, 8.5 };
    if (n == sizeof at / sizeof *at) exit(0);
    v.layer.timeOffset = 1000 + at[n];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{
        UIGraphicsImageRendererFormat *f = [UIGraphicsImageRendererFormat new]; f.scale = 1;
        NSData *d = [[[UIGraphicsImageRenderer alloc] initWithSize:v.bounds.size format:f] PNGDataWithActions:^(UIGraphicsImageRendererContext *c) { [v drawViewHierarchyInRect:v.bounds afterScreenUpdates:YES]; }];
        [d writeToFile:[NSString stringWithFormat:@"%s/%02d.png", getenv("HARBOR_SHOTS"), n] atomically:YES];
        [self shot:n + 1 of:v];
    });
}
@end
int main(int n, char **a) { @autoreleasepool { return UIApplicationMain(n, a, nil, @"Test"); } }
