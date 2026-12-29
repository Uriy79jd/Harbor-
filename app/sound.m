/* The iPhone's loudspeaker, microphone and vibration for OpenHarmony. Sound: one audio unit, set up again whenever what is wanted changes; iOS fits the
 * rates to each other. While iOS gives no sound (a call, no permission), a clock takes its place, so that no program waits for ever. */
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>
#include "../kernel/harbor.h"

static void (*tell)(NSString *);
static dispatch_queue_t work;               /* everything below but the two callbacks happens there */
static struct { int rate, channels; } wanted[2], now[2];        /* to play, to record */
static AudioUnit unit;
static dispatch_source_t clocks[2];
static NSString *said;

static OSStatus play(void *p, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *t, UInt32 bus, UInt32 frames, AudioBufferList *to) {
    harbor_sound_take(to->mBuffers[0].mData, (int)frames, (int)(size_t)p);
    return noErr;
}
static OSStatus record(void *p, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *t, UInt32 bus, UInt32 frames, AudioBufferList *none) {
    static int16_t b[2 * 8192];
    AudioBufferList l = { 1, { { (UInt32)(size_t)p, (UInt32)(frames * 2 * (size_t)p), b } } };
    if (frames > 8192) return noErr;
    OSStatus e = AudioUnitRender(unit, flags, t, bus, frames, &l);
    if (!e) harbor_sound_give(b, (int)frames, (int)(size_t)p);
    return e;
}
static void say(NSString *s) { if (![s isEqualToString:said]) said = s, tell(s); }

static void drop_unit(void) {
    if (!unit) return;
    AudioOutputUnitStop(unit), AudioUnitUninitialize(unit), AudioComponentInstanceDispose(unit);
    unit = NULL;
}
static void clock_for(int way, bool on) {
    if (clocks[way]) dispatch_source_cancel(clocks[way]), clocks[way] = nil;
    if (!on) return;
    int frames = wanted[way].rate / 50, channels = wanted[way].channels;
    dispatch_source_t c = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, work);
    dispatch_source_set_timer(c, DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC, NSEC_PER_MSEC);
    dispatch_source_set_event_handler(c, ^{ if (way) harbor_sound_give(NULL, frames, channels); else harbor_sound_take(NULL, frames, channels); });
    dispatch_resume(c);
    clocks[way] = c;
}
/* What went wrong, or nil. */
static NSString *begin(bool hear) {
    AVAudioSession *s = AVAudioSession.sharedInstance; NSError *e = nil;
    AVAudioSessionCategoryOptions o = AVAudioSessionCategoryOptionMixWithOthers;
    if (hear) o |= AVAudioSessionCategoryOptionDefaultToSpeaker | AVAudioSessionCategoryOptionAllowBluetoothA2DP;
    NSString *category = hear ? AVAudioSessionCategoryPlayAndRecord : AVAudioSessionCategoryPlayback;
    if (![s.category isEqualToString:category] || s.categoryOptions != o) if (![s setCategory:category withOptions:o error:&e]) return e.localizedDescription;
    [s setPreferredIOBufferDuration:0.01 error:nil];
    if (hear) [s setAllowHapticsAndSystemSoundsDuringRecording:YES error:nil];
    if (![s setActive:YES error:&e]) return e.localizedDescription;
    AudioComponentDescription d = { kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0 };
    OSStatus r = AudioComponentInstanceNew(AudioComponentFindNext(NULL, &d), &unit);
    if (r) { unit = NULL; return [NSString stringWithFormat:@"no audio unit (%d)", (int)r]; }
    #define SET(property, scope, bus, value) if (!r) r = AudioUnitSetProperty(unit, property, scope, bus, &(value), sizeof(value))
    UInt32 yes = 1, no = 0;
    if (wanted[0].rate) {
        AudioStreamBasicDescription f = { wanted[0].rate, kAudioFormatLinearPCM, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, 2 * (UInt32)wanted[0].channels, 1, 2 * (UInt32)wanted[0].channels, (UInt32)wanted[0].channels, 16, 0 };
        AURenderCallbackStruct c = { play, (void *)(size_t)wanted[0].channels };
        SET(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, f);
        SET(kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, c);
    } else SET(kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, no);
    if (hear) {
        AudioStreamBasicDescription f = { wanted[1].rate, kAudioFormatLinearPCM, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, 2 * (UInt32)wanted[1].channels, 1, 2 * (UInt32)wanted[1].channels, (UInt32)wanted[1].channels, 16, 0 };
        AURenderCallbackStruct c = { record, (void *)(size_t)wanted[1].channels };
        SET(kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, yes);
        SET(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, f);
        SET(kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, c);
    }
    UInt32 most = 4096;
    SET(kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, most);
    if (!r) r = AudioUnitInitialize(unit);
    if (!r) r = AudioOutputUnitStart(unit);
    if (!r) return nil;
    drop_unit();
    return [NSString stringWithFormat:@"iOS answers %d", (int)r];
}
/* Makes it as it is wanted. */
static void arrange(void) {
    if (!memcmp(wanted, now, sizeof now)) return;
    drop_unit(), clock_for(0, false), clock_for(1, false);
    memcpy(now, wanted, sizeof now);
    if (!wanted[0].rate && !wanted[1].rate) { [AVAudioSession.sharedInstance setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil]; return; }
    bool allowed = AVAudioSession.sharedInstance.recordPermission == AVAudioSessionRecordPermissionGranted, hear = wanted[1].rate && allowed;
    NSString *why = wanted[0].rate || hear ? begin(hear) : nil;
    clock_for(0, wanted[0].rate && why), clock_for(1, wanted[1].rate && (why || !allowed));
    say([NSString stringWithFormat:@"harbor: sound: plays %d Hz, records %d Hz%@: %@", wanted[0].rate, wanted[1].rate, wanted[1].rate && !allowed ? @" (the microphone is not allowed)" : @"", why ?: @"on"]);
}
static void again(void) { dispatch_async(work, ^{ memset(now, -1, sizeof now); arrange(); }); }

/* From a thread of a program, which does not wait. */
static void turn(int way, int rate, int channels) {
    static _Atomic unsigned latest[2];
    unsigned mine = ++latest[way];
    dispatch_block_t set = ^{ if (latest[way] == mine) wanted[way].rate = rate, wanted[way].channels = rate ? channels : 0, arrange(); };
    /* A program that stops often goes on at once; and setting up takes long enough to be heard. */
    if (!rate) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (way ? 300 : 2000) * NSEC_PER_MSEC), work, set);
    else dispatch_async(work, ^{
        if (way && AVAudioSession.sharedInstance.recordPermission == AVAudioSessionRecordPermissionUndetermined)
            [AVAudioSession.sharedInstance requestRecordPermission:^(BOOL yes) { again(); }];
        set();
    });
}

/* ---- vibration ---- */
static CHHapticEngine *engine;
static id<CHHapticPatternPlayer> player;
/* Of the engine and of what it plays, any call can throw: it stops by itself (idle, another app's sound, Harbor in the background), and says so
 * only later. So each vibration asks it to run, which costs nothing if it does, and none is worth Harbor's end. */
static NSString *shake(int ms, int strength, int sharpness) {
    NSError *e = nil;
    @try {
        if (!engine) {
            engine = [[CHHapticEngine alloc] initAndReturnError:&e];
            engine.playsHapticsOnly = YES, engine.autoShutdownEnabled = YES;
        }
        if (!engine || ![engine startAndReturnError:&e]) return e.localizedDescription ?: @"no engine";
        NSMutableArray *events = [NSMutableArray new];
        NSArray *how = @[[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:strength / 100.f],
                         [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:sharpness / 100.f]];
        if (ms < 30) [events addObject:[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticTransient parameters:how relativeTime:0]];
        else for (double at = 0, all = ms / 1000.; at < all; at += 30)      /* iOS vibrates for at most 30 seconds in one piece */
            [events addObject:[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:how relativeTime:at duration:MIN(30, all - at)]];
        CHHapticPattern *p = [[CHHapticPattern alloc] initWithEvents:events parameters:@[] error:&e];
        player = p ? [engine createPlayerWithPattern:p error:&e] : nil;
        return [player startAtTime:0 error:&e] ? nil : e.localizedDescription ?: @"no player";
    } @catch (NSException *x) { return x.reason ?: x.name; }
}
static void vibrate(int ms, int strength, int sharpness) {
    dispatch_async(work, ^{
        @try { [player stopAtTime:0 error:nil]; } @catch (NSException *x) { }   /* it has ended with its engine */
        player = nil;
        if (!ms || UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) return;
        NSString *why = shake(ms, strength, sharpness);
        if (why) engine = nil, why = shake(ms, strength, sharpness);            /* once more, with a new engine */
        if (why) { engine = nil, player = nil; say([NSString stringWithFormat:@"harbor: vibration: %@", why]); }
    });
}

/* Before booting. */
void sound_ready(void (*f)(NSString *)) {
    tell = f;
    work = dispatch_queue_create_with_target("harbor.sound", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0), NULL);
    NSNotificationCenter *c = NSNotificationCenter.defaultCenter;
    [c addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:nil usingBlock:^(NSNotification *n) {
        if ([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeEnded) again();
        else dispatch_async(work, ^{ drop_unit(); clock_for(0, wanted[0].rate), clock_for(1, wanted[1].rate); });
    }];
    [c addObserverForName:AVAudioSessionMediaServicesWereResetNotification object:nil queue:nil usingBlock:^(NSNotification *n) { again(); }];
    [c addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil usingBlock:^(NSNotification *n) { dispatch_async(work, ^{ if (!unit && (wanted[0].rate || wanted[1].rate)) memset(now, -1, sizeof now), arrange(); }); }];
    harbor_sound(turn);
    if (CHHapticEngine.capabilitiesForHardware.supportsHaptics) harbor_vibrator(vibrate);
}
