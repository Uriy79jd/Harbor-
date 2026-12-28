/* Camera: the iPhone's own, seen and worked from inside OpenHarmony. What it sees arrives as a texture; its switches are the file /sys/class/harbor/camera. */
#include "apps.h"
#include <stdlib.h>
#ifdef __OHOS__
#include "../guest/driver/gpu.h"
#elif defined(__aarch64__)
#include "../guest/driver/gpu.h"
#endif

static const Color yellow = hex(0xffd60a);
static bool is_open, video, large;
static int flash, timer, front, has_large, waiting, saved = -1, filmed = -1;       /* flash: automatic, on, off */
static float zoom = 1, zoom_least = 1, zoom_most = 1;
static double state_at, blink_at = -9, focus_at = -9, shoot_at, zoom_told, changed_at = -9, open_at;
static char state[24], trouble[24];
static Vec focus_point;
static float bias;
static bool grid;
static unsigned last_image;
static Spring squeeze(0, .28f, .6f), round_(0, .34f, .8f), mode_x(0, .36f, .85f), turn_(0, .5f, .8f), dial(0, .3f, .9f);

static void tell(const char *form, double v = 0) { char t[64]; snprintf(t, sizeof t, form, v); set_device("camera", t); }

static unsigned picture(int &w, int &h)
{
#ifdef __aarch64__
    static int32_t size[2];
    const uint64_t a[1] = { (uint64_t)(uintptr_t)size };
    int64_t t = gpu(1010, a);
    w = size[0]; h = size[1];
    return t > 0 ? (unsigned)t : 0;
#else
    static unsigned t;                                  /* on another computer: something to look at */
    if (!t) { static uint8_t p[96 * 128 * 4]; for (int y = 0; y < 128; y++) for (int x = 0; x < 96; x++) { uint8_t *q = p + (y * 96 + x) * 4; q[0] = (uint8_t)(90 + y); q[1] = (uint8_t)(120 + x / 2); q[2] = (uint8_t)(200 - y); q[3] = 255; } t = image_make(p, 96, 128); }
    w = 96; h = 128;
    return t;
#endif
}

static void look()
{
    if (clock_now - state_at < .1) return;
    state_at = clock_now;
    char t[200];
    if (!device("camera", t, sizeof t)) return;
    int vid = 0, sv = saved;
    float z = 1;
    sscanf(t, "%23s", state);
    if (!strcmp(state, "ready") && sscanf(t, "ready %d %f %f %f %d %d %d %d %d %23s", &front, &z, &zoom_least, &zoom_most, &vid, &filmed, &waiting, &sv, &has_large, trouble) >= 9) {
        if (clock_now - zoom_told > .3) zoom = z;
        if (sv != saved || !last_image) {
            Pixels p = read_picture_file(HOMES "camera.jpg", 256);
            if (p.data) { image_free(last_image); last_image = image_make(p.data, p.w, p.h); free(p.data); if (saved >= 0) squeeze.speed = 9; }
            saved = sv;
        }
    }
}

void camera_closed()
{
    if (is_open) tell("close");
    is_open = false;
    image_free(last_image);
    last_image = 0;
    state[0] = 0;
}

static void pick_zoom(float z, bool smooth_)
{
    z = fmaxf(zoom_least, fminf(zoom_most, z));
    zoom = z;
    zoom_told = clock_now;
    char t[48];
    snprintf(t, sizeof t, smooth_ ? "zoom %.3f smooth" : "zoom %.3f", (double)z);
    set_device("camera", t);
}

static bool chip(uint32_t id, Vec m, float d, const char *word, Color c, bool lit)
{
    Rect q = glass_button(id, { m.x - d / 2, m.y - d / 2, d, d }, d / 2, lit ? with(yellow, .92f) : hex(0x101317, .42f), true);
    text(Bold, 13, q.mx(), q.my() + 4.6f, lit ? hex(0x101317) : c, word, Center);
    if (!clicked(id)) return false;
    buzz("light");
    return true;
}

static void shoot()
{
    tell("shoot");
    if (!video) blink_at = clock_now;
    squeeze.speed = -11;
    buzz("soft");
}

void camera_draw()
{
    if (!now.live && !is_open) { box({ 0, 0, W, H }, 0, hex(0)); page_dark = true; return; }        /* a card among the recent apps, or still opening */
    page_dark = keep_moving = true;
    if (!is_open) { is_open = true; open_at = clock_now; tell("open"); if (video) tell("mode video"); }
    look();
    const Color white = hex(0xffffff);
    box({ 0, 0, W, H }, 0, hex(0));
    hot(0x8000, { 0, 0, W, H }, hot_wall);
    /* The picture stands where a thumb leaves it free: 3 to 4 for photos, taller for video. */
    float bar = safe_top + 6, low = nav_top - 142, tall = fminf(video ? W * 16 / 9 : W * 4 / 3, nav_top - bar), y0 = video ? bar : fmaxf(bar + 44, (bar + 44 + low - tall) / 2);
    static Spring sy(0, .40f, .92f, .05f), sh(0, .40f, .92f, .05f);
    if (!sh.value) { sy.snap(y0); sh.snap(tall); }
    sy.aim(y0); sh.aim(tall);
    sy.step(dt); sh.step(dt);
    Rect view = { 0, sy.value, W, sh.value };
    int pw = 0, ph = 0;
    unsigned t = !strcmp(state, "ready") ? picture(pw, ph) : 0;
    float seen = smooth((float)(clock_now - changed_at), .25f, .60f);
    if (t && pw && ph) {
        float a = view.w / view.h, b = (float)pw / (float)ph;
        Rect part = a > b ? Rect{ 0, .5f - .5f * b / a, 1, b / a } : Rect{ .5f - .5f * a / b, 0, a / b, 1 };
        image(t, view, 14, part, seen);
    } else if (!strcmp(state, "refused") || !strcmp(state, "none")) {
        symbol(sym_camera, { W / 2, view.my() - 40 }, 60, hex(0xffffff, .5f));
        text(Bold, 19, W / 2, view.my() + 14, white, state[0] == 'n' ? "There is no camera here" : "Harbor may not use the camera", Center);
        if (state[0] == 'r') text(Regular, 15, W / 2, view.my() + 38, hex(0xffffff, .65f), "Allow it in iOS Settings, under Harbor", Center);
    } else if (clock_now - open_at > 1.2) text(Medium, 16, W / 2, view.my(), hex(0xffffff, .6f), !strcmp(state, "asking") ? "Waiting for iOS\u2026" : "Opening\u2026", Center);
    bool ready = !strcmp(state, "ready");
    if (grid && t) for (int i = 1; i < 3; i++) { box({ view.x + view.w * (float)i / 3, view.y, .7f, view.h }, 0, hex(0xffffff, .38f)); box({ view.x, view.y + view.h * (float)i / 3, view.w, .7f }, 0, hex(0xffffff, .38f)); }
    double since = clock_now - blink_at;
    if (since < .16) box(view, 14, hex(0, (float)(1 - since / .16) * .9f));

    /* A touch on the picture: sharp here, and as bright as this place needs. Pulled up or down, brighter or darker. */
    static float bias_from;
    static Vec from;
    static bool was;
    hot(0x8001, view, hot_glass);
    bool h = held(0x8001) > 0;
    if (h && !was) from = press_at, bias_from = bias;
    if (h && clock_now - focus_at < 3.5 && fabsf(press_at.y - from.y) > 12) {
        float b = fmaxf(-2, fminf(2, bias_from - (press_at.y - from.y) / 110));
        static double told;
        if (fabsf(b - bias) > .02f && clock_now - told > .04) { bias = b; told = clock_now; tell("bias %.2f", b); }
        focus_at = clock_now - .5;
    }
    was = h;
    if (clicked(0x8001) && ready && hypotf(press_at.x - from.x, press_at.y - from.y) < 14) {
        focus_point = press_at;
        focus_at = clock_now;
        bias = 0;
        char s[60];
        snprintf(s, sizeof s, "focus %.3f %.3f", (double)clamp01((press_at.x - view.x) / view.w), (double)clamp01((press_at.y - view.y) / view.h));
        set_device("camera", s);
    }
    float age = (float)(clock_now - focus_at), f = (1 - smooth(age, 2.6f, 3.2f)) * (age < 3.2f ? 1 : 0);
    if (f > .01f) {
        float s = lerp(124, 78, smooth(age, 0, .22f)), x = fmaxf(s / 2 + 4, fminf(W - s / 2 - 30, focus_point.x)), y = focus_point.y;
        Color c = with(yellow, f * (age > .3f && age < 1 ? .75f + .25f * cosf(age * 18) : 1));
        ring({ x - s / 2, y - s / 2, s, s }, 6, 1.3f, c);
        for (int i = 0; i < 4; i++) { float a = (float)i * 1.5707963f; line({ x + s / 2 * sinf(a), y - s / 2 * cosf(a) }, { x + (s / 2 - 6) * sinf(a), y - (s / 2 - 6) * cosf(a) }, 1.3f, c); }
        symbol(sym_sun, { x + s / 2 + 15, y - bias * 24 }, 21, c);
        if (fabsf(bias) > .05f) { box({ x + s / 2 + 14.4f, y - 52, 1.2f, fmaxf(0, 52 - bias * 24 - 13) }, 0, c); box({ x + s / 2 + 14.4f, y - bias * 24 + 13, 1.2f, fmaxf(0, 52 + bias * 24 - 13) }, 0, c); }
    }

    /* At the top: the flash, the timer, the grid, and all the 48 megapixels. */
    float ty = safe_top + 27;
    behind({ 0, 0, W, safe_top + 70 });
    if (filmed < 0) {
        static const char *const flashes[3] = { "auto", "on", "off" };
        Rect q = glass_button(0x8010, { 18, ty - 19, 38, 38 }, 19, flash == 1 ? with(yellow, .92f) : hex(0x2a2e34, .55f), true);
        symbol(sym_charging, { q.mx(), q.my() }, 21, flash == 1 ? hex(0x101317) : flash == 2 ? hex(0xffffff, .4f) : white);
        if (flash == 2) line({ q.mx() - 9, q.my() - 9 }, { q.mx() + 9, q.my() + 9 }, 1.8f, white);
        if (!flash) text(Bold, 8.5f, q.mx() + 9, q.my() + 13, white, "A", Center);
        if (clicked(0x8010)) { flash = (flash + 1) % 3; char s[24]; snprintf(s, sizeof s, "flash %s", flashes[flash]); set_device("camera", s); buzz("light"); }
        if (!video) {
            q = glass_button(0x8011, { 66, ty - 19, timer ? 56.f : 38.f, 38 }, 19, timer ? with(yellow, .92f) : hex(0x2a2e34, .55f), true);
            symbol(sym_clock, { q.x + 19, q.my() }, 20, timer ? hex(0x101317) : white);
            if (timer) { char s[8]; snprintf(s, sizeof s, "%d", timer); text(Bold, 14, q.x + q.w - 17, q.my() + 5, hex(0x101317), s, Center); }
            if (clicked(0x8011)) { timer = !timer ? 3 : timer == 3 ? 10 : 0; buzz("light"); }
        }
        q = glass_button(0x8012, { W - 56, ty - 19, 38, 38 }, 19, grid ? with(yellow, .92f) : hex(0x2a2e34, .55f), true);
        Color gc = grid ? hex(0x101317) : white;
        ring({ q.mx() - 8.5f, q.my() - 8.5f, 17, 17 }, 3.5f, 1.5f, gc);
        for (int i = 0; i < 2; i++) { box({ q.mx() - 8 + 5.2f + 4.8f * (float)i, q.my() - 8, 1.1f, 16 }, 0, gc); box({ q.mx() - 8, q.my() - 8 + 5.2f + 4.8f * (float)i, 16, 1.1f }, 0, gc); }
        if (clicked(0x8012)) { grid = !grid; buzz("light"); }
        if (!video && has_large) {
            q = glass_button(0x8013, { W - 130, ty - 19, 64, 38 }, 19, large ? with(yellow, .92f) : hex(0x2a2e34, .55f), true);
            text(Bold, 13.5f, q.mx(), q.my() + 5, large ? hex(0x101317) : white, "48 MP", Center);
            if (clicked(0x8013)) { large = !large; tell("large %.0f", large); buzz("light"); }
        }
    } else {
        char s[24];
        snprintf(s, sizeof s, "%02d:%02d:%02d", filmed / 3600, filmed / 60 % 60, filmed % 60);
        box({ W / 2 - 48, ty - 15, 96, 30 }, 15, hex(0xff3b30));
        text(Bold, 15.5f, W / 2, ty + 5.5f, white, s, Center);
    }
    if (!strcmp(trouble, "nosave")) { text(Medium, 14, W / 2, view.y + 26, yellow, "It cannot be saved: allow Photos for Harbor in iOS Settings", Center); }

    /* How near: the lenses themselves, and twice that. Pulled sideways, everything between. */
    float zy = (video ? low - 34 : fminf(view.y + view.h - 30, low - 32));
    if (ready) {
        behind({ 0, zy - 60, W, 120 });
        float stops[4];
        int n = 0;
        if (zoom_least < .9f) stops[n++] = zoom_least;
        stops[n++] = 1;
        if (zoom_most >= 2) stops[n++] = 2;
        if (zoom_most >= 5 && !front) stops[n++] = 5;
        int on = 0;
        for (int i = 0; i < n; i++) if (zoom >= stops[i] - .02f) on = i;
        static bool dragging;
        static float zoom_from, drag_from;
        for (int i = 0; i < n; i++) {
            uint32_t id = 0x8020 + (uint32_t)i;
            char s[12];
            float shown = i == on ? zoom : stops[i];
            snprintf(s, sizeof s, fabsf(shown - roundf(shown)) < .05f ? "%.0f%s" : "%.1f%s", (double)shown, i == on ? "\u00d7" : "");
            const char *w = s[0] == '0' ? s + 1 : s;
            float d = i == on ? 40.f : 30.f, x = W / 2 + 46 * ((float)i - (float)(n - 1) / 2);
            if (held(id) > 0) {
                if (!dragging) { dragging = true; zoom_from = zoom; drag_from = press_at.x; }
                if (fabsf(press_at.x - drag_from) > 10) { float z = zoom_from * powf(2, (press_at.x - drag_from) / 90); if (clock_now - zoom_told > .03) pick_zoom(z, false); }
            }
            if (chip(id, { x, zy }, d, w, i == on ? yellow : white, false) && fabsf(press_at.x - drag_from) <= 10) pick_zoom(stops[i], true);
        }
        bool any = false;
        for (int i = 0; i < n; i++) any |= held(0x8020 + (uint32_t)i) > 0;
        if (!any) dragging = false;
        dial.aim(dragging && fabsf(press_at.x - drag_from) > 10);
        dial.step(dt);
        if (dial.value > .02f) {
            float k = clamp01(dial.value), w = 210, from_ = log2f(zoom_least), to = log2f(zoom_most), at = (log2f(zoom) - from_) / fmaxf(to - from_, .1f);
            for (int i = 0; i <= 42; i++) { float x = W / 2 - w / 2 + w * (float)i / 42; box({ x - .6f, zy - 42 - (i % 7 ? 4 : 7), 1.2f, i % 7 ? 8.f : 14.f }, .6f, hex(0xffffff, (i % 7 ? .45f : .9f) * k)); }
            box({ W / 2 - w / 2 + w * at - 1.2f, zy - 54, 2.4f, 24 }, 1.2f, with(yellow, k));
        }
    }

    /* Photo or video. */
    float my = low + 8;
    mode_x.aim(video ? 1 : 0);
    mode_x.step(dt);
    if (filmed < 0) for (int i = 0; i < 2; i++) {
        float x = W / 2 + ((float)i - .5f) * 78 * 1.f, k = 1 - clamp01(fabsf(mode_x.value - (float)(1 - i)));
        (void)k;
        bool on = video == (i == 0);
        Rect r = { x - 38, my - 16, 76, 34 };
        if (on) box(Rect{ W / 2 + (.5f - mode_x.value) * 78 - 36, my - 14, 72, 29 }, 14.5f, hex(0xffffff, .16f));
        text(Bold, 13.5f, x, my + 5.2f, on ? yellow : white, i ? "Photo" : "Video", Center);
        if (button(0x8030 + (uint32_t)i, r) && !on) { video = !i; changed_at = clock_now; tell(video ? "mode video" : "mode photo"); buzz("light"); }
    }

    /* The button itself. */
    float cy = low + 78;
    squeeze.step(dt);
    round_.aim(filmed >= 0 ? 1 : 0);
    round_.step(dt);
    uint32_t id = 0x8040;
    hot(id, { W / 2 - 42, cy - 42, 84, 84 }, hot_glass);
    float k = clamp01(pressed(id)), r = 37 * (1 + .04f * k), in = (31 - 4 * k + squeeze.value) * lerp(1, .50f, clamp01(round_.value));
    ring({ W / 2 - r, cy - r, 2 * r, 2 * r }, r, 3.6f, white);
    box({ W / 2 - in, cy - in, 2 * in, 2 * in }, lerp(in, 7, clamp01(round_.value)), video ? hex(0xff3b30) : white);
    if (clicked(id) && ready) { if (timer && !video && !shoot_at) shoot_at = clock_now + timer; else if (shoot_at) shoot_at = 0; else shoot(); }
    if (shoot_at) {
        char s[4];
        double left = shoot_at - clock_now;
        snprintf(s, sizeof s, "%d", (int)ceil(left));
        float p = (float)(ceil(left) - left);
        text(Large, 150 * (1 - .15f * p), W / 2, view.my() + 50, hex(0xffffff, 1 - .7f * p), s, Center);
        static int ticked;
        if ((int)ceil(left) != ticked) { ticked = (int)ceil(left); buzz("light"); }
        if (left <= 0) { shoot_at = 0; shoot(); }
    }
    /* The last one, and the other camera. */
    behind({ 0, cy - 50, W, 100 });
    Rect l = { 30, cy - 26, 52, 52 };
    float lk = clamp01(pressed(0x8041));
    if (last_image) image(last_image, l.scaled(1 - .07f * lk), 11, { 0, 0, 1, 1 }); else box(l, 11, hex(0xffffff, .10f));
    ring(l.scaled(1 - .07f * lk), 11, 1, hex(0xffffff, .28f));
    if (waiting) arc({ l.mx(), l.my() }, 11, 2, (float)fmod(clock_now, 1), .3f, white);
    if (button(0x8041, l) && filmed < 0) { set_device("photos", "look"); open_app(app_gallery); }
    if (filmed < 0) {
        Rect q = glass_button(0x8042, { W - 82, cy - 26, 52, 52 }, 26, hex(0x2a2e34, .60f), true);
        turn_.step(dt);
        symbol(sym_flip, { q.mx(), q.my() }, 27 * (1 - .15f * fabsf(turn_.value)), white);
        if (clicked(0x8042)) { tell("flip"); changed_at = clock_now; turn_.value = 1; turn_.aim(0); buzz("light"); }
    }
    if (clock_now - changed_at < .25) box(view, 14, hex(0, 0));
}
