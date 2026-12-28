/* Harbor OS's home program: the boot animation, the home screen, the apps' windows, recent apps, the control panel and the navigation bar.
 * It is an ordinary OpenHarmony program. OpenHarmony's init starts it, and it draws through OpenHarmony's EGL and OpenGL ES. */
#include "ui.h"
#include <EGL/egl.h>
#include <poll.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

float safe_top, safe_bottom, nav_top;
static float corner;                                    /* of the phone's screen */

/* ---- what is touched ---- */

struct Hot { uint32_t id; Rect r; int kind; void *what; };
static Hot hots[2][400];
static int nhots[2], drawing;                           /* those being drawn now, and those of the last frame, which a finger meets */
static struct { uint32_t id; Spring at; } presses[24];
static Touch touch;
static struct {
    uint32_t button, click, level;
    float x, y, level_from, level_now, level_past;      /* where the finger went down */
    bool level_upright;
    Rect level_rect;
    Scroll *scroll;
    float scroll_from;
    enum { nothing, undecided, scrolling, pulling, paneling, carding } doing;
} finger;

void hot(uint32_t id, Rect r, int kind, void *what)
{
    if (!now.live || nhots[drawing] == 400) return;
    Rect q = { now.ox + r.x * now.s, now.oy + r.y * now.s, r.w * now.s, r.h * now.s }, c = now.clip;
    float x0 = fmaxf(q.x, c.x), y0 = fmaxf(q.y, c.y), x1 = fminf(q.x + q.w, c.x + c.w), y1 = fminf(q.y + q.h, c.y + c.h);
    if (x1 > x0 && y1 > y0) hots[drawing][nhots[drawing]++] = { id, { x0, y0, x1 - x0, y1 - y0 }, kind, what };
}
bool clicked(uint32_t id) { return now.live && finger.click == id; }

static Spring *press_of(uint32_t id, bool make)
{
    for (auto &p : presses) if (p.id == id) return &p.at;
    if (make) for (auto &p : presses) if (!p.id || !p.at.moving()) if (!p.id || p.at.value == 0) { p.id = id; p.at = Spring(0, .26f, .62f); return &p.at; }
    return nullptr;
}
float pressed(uint32_t id) { Spring *s = press_of(id, false); return s ? s->value : 0; }

Pull level(uint32_t id, Rect r, float value, bool upright)
{
    hot(id, r, hot_level, nullptr);
    if (finger.level != id) return { false, value, 0 };
    finger.level_upright = upright;
    finger.level_rect = r;
    return { true, finger.level_now, finger.level_past };
}

/* ---- the state of things ---- */

enum { app_settings, app_log, apps };
static const struct { const char *name; Symbol sign; Color color; } about[apps] = {
    { "Settings", sym_wheel, { .33f, .45f, .62f, 1 } }, { "System log", sym_lines, { .02f, .56f, .58f, 1 } },
};
enum Mode { at_home, in_app, in_overview };
static Mode mode;
static int front;                                       /* the app in front, in in_app */

struct Window {
    Spring x, y, w, h, radius, fade, lift;
    bool shown, from_icon, leaving, gone;               /* gone: thrown away, still flying */
    Rect origin;
    Rect rect() const { return { x.value - w.value / 2, y.value - h.value / 2, fmaxf(1, w.value), fmaxf(1, h.value) }; }
    void snap(Rect r) { x.snap(r.mx()); y.snap(r.my()); w.snap(r.w); h.snap(r.h); }
    bool step() { bool a = x.step(dt), b = y.step(dt), c = w.step(dt), d = h.step(dt), e = radius.step(dt), f = fade.step(dt), g = lift.step(dt); return a | b | c | d | e | f | g; }
};
static Window windows[apps];
static int order[apps], norder;                         /* used last comes first */
static Spring away(0, .44f, .90f), overview(0, .42f, .92f), scroll_cards(0, .38f, .88f), panel(0, .42f, .86f), rise(0, 1.7f, 1), turn(1, 1.4f, 1), tilt(0, .5f, 1);
static bool panel_from_side, panel_closing;
static float panel_from, cards_from;
static int card_held = -1;
static float focus_x, focus_y;
static Rect icon_place[apps];
static Rect tray, tile_system, tile_activity;
static Palette light_from, light_to;
int light_now = 2;
static bool dark_apps;
static double ripple_until;
static int next_ripple;

int light_for(int c)
{
    if (c < 4) return c;
    int h = tell_time().hour;
    return h >= 5 && h < 9 ? 0 : h >= 9 && h < 17 ? 1 : h >= 17 && h < 21 ? 2 : 3;
}

static void follow_choices()
{
    static const float paces[3] = { 1.35f, 1, .72f };
    pace = paces[choice.speed];
    int l = light_for(choice.light);
    if (l != light_now) {
        light_from = blend(light_from, light_to, turn.value);
        light_to = palettes[light_now = l];
        turn.snap(0);
        turn.aim(1, 1.4f, 1);
    }
    dark_apps = choice.look == 2 || (choice.look == 0 && phone.dark);
    theme = theme_for(dark_apps);
    choice_effects = choice.effects;
}

void choices_changed()
{
    follow_choices();
    save_choices();
    set_device("awake", choice.awake ? "1" : "0");
}

static void ripple(float x, float y, float strength)
{
    if (!choice.effects || y < H * .63f) return;         /* there is no water in the sky */
    float *r = light.ripples[next_ripple++ & 3];
    r[0] = x / W; r[1] = y / W; r[2] = light.time; r[3] = strength;
    ripple_until = clock_now + 2.6;
}

/* ---- opening, closing, switching ---- */

struct Pace { float x[2], y[2], w[2], h[2]; };
static const Pace opening = { { .40f, .90f }, { .44f, .88f }, { .38f, .90f }, { .46f, .86f } };     /* it widens first, then drops to full height */
static const Pace closing = { { .40f, .86f }, { .46f, .74f }, { .38f, .94f }, { .36f, .94f } };     /* it sinks a little below its place before it settles */
static const Pace dealing = { { .42f, .92f }, { .42f, .90f }, { .42f, .92f }, { .42f, .92f } };

static void send(Window &v, Rect to, const Pace &p, float radius)
{
    v.x.aim(to.mx(), p.x[0] * pace, p.x[1]);
    v.y.aim(to.my(), p.y[0] * pace, p.y[1]);
    v.w.aim(to.w, p.w[0] * pace, p.w[1]);
    v.h.aim(to.h, p.h[0] * pace, p.h[1]);
    v.radius.aim(radius, .40f * pace, 1);
}

static float card_step() { return W * .70f + 18; }
static Rect card_rect(int i) { return { W / 2 - (float)i * card_step() - W * .35f, H * .485f - H * .35f, W * .70f, H * .70f }; }
static int place_in_order(int app) { for (int i = 0; i < norder; i++) if (order[i] == app) return i; return -1; }

/* Outside the overview nothing scrolls: what the scrolling did to the cards becomes part of where they are. */
static void settle_cards()
{
    for (auto &w : windows) if (w.shown) w.x.value += scroll_cards.value * card_step() * overview.value;
    scroll_cards.snap(0);
}

static void aim_all()
{
    away.aim(mode == at_home ? 0 : 1, (mode == at_home ? .50f : .44f) * pace, mode == at_home ? .80f : .92f);
    overview.aim(mode == in_overview ? 1 : 0, .42f * pace, .92f);
    for (int a = 0; a < apps; a++) {
        Window &w = windows[a];
        if (!w.shown || w.gone) continue;
        if (mode == in_app && a == front) send(w, { 0, 0, W, H }, w.from_icon ? opening : dealing, corner);
        else if (mode == in_app) {
            if (w.leaving && w.from_icon) continue;     /* still on its way into its icon */
            send(w, w.rect().moved(w.x.value < W / 2 ? -W : W, 0), dealing, 30);        /* aside, for the one that opens */
            w.leaving = true;
            w.from_icon = false;
        } else if (mode == at_home) send(w, w.from_icon ? w.origin : w.rect().moved(w.x.value < W / 2 ? -W : W, 0), w.from_icon ? closing : dealing, w.from_icon ? icon_place[a].w / 2 : 30);
        else send(w, card_rect(place_in_order(a)), dealing, 30);
    }
}

static void close_panel() { if (panel.target != 0) panel.aim(0, .34f * pace, 1); }

static void bring_forward(int app)
{
    int i = place_in_order(app);
    if (i < 0) i = norder++;
    for (; i > 0; i--) order[i] = order[i - 1];
    order[0] = app;
}

static void open_app(int app, const Rect *tile = nullptr)
{
    close_panel();
    settle_cards();
    bring_forward(app);
    Window &w = windows[app];
    if (!w.shown || w.gone) {
        w = Window();
        w.x.fine = w.y.fine = w.w.fine = w.h.fine = w.radius.fine = w.lift.fine = .05f;
        w.origin = tile ? *tile : icon_place[app];
        w.snap(w.origin);
        w.radius.snap(tile ? 30 : w.origin.w / 2);
        w.fade.snap(1);
        w.shown = true;
        w.from_icon = true;
        focus_x = w.origin.mx();
        focus_y = w.origin.my();
        ripple(focus_x, focus_y, .7f);
    }
    w.fade.aim(1, .28f, 1);
    w.leaving = false;
    mode = in_app;
    front = app;
    aim_all();
}

static void go_home()
{
    close_panel();
    if (mode == at_home) return;
    int middle = norder ? order[(int)fmaxf(0, fminf((float)norder - 1, roundf(scroll_cards.target)))] : -1;
    settle_cards();
    for (int a = 0; a < apps; a++) {
        Window &w = windows[a];
        if (!w.shown || w.gone || (w.leaving && w.from_icon)) continue;
        w.leaving = true;
        if ((mode == in_app && a == front) || (mode == in_overview && a == middle)) {
            w.origin = icon_place[a];
            w.from_icon = true;
            focus_x = w.origin.mx();
            focus_y = w.origin.my();
        } else w.from_icon = false;
    }
    mode = at_home;
    aim_all();
}

static void toggle_overview()
{
    close_panel();
    if (mode == in_overview) {
        if (norder) open_app(order[(int)fmaxf(0, fminf((float)norder - 1, roundf(scroll_cards.target)))]); else go_home();
        return;
    }
    settle_cards();
    for (int i = 0; i < norder; i++) {
        Window &w = windows[order[i]];
        w.leaving = false;
        if (mode != in_app || order[i] != front || !w.shown) {
            Rect r = card_rect(i);
            r.x -= mode == in_app ? W * .4f : W;            /* cards come in from the side */
            if (!w.shown || w.gone) w = Window();
            w.x.fine = w.y.fine = w.w.fine = w.h.fine = w.radius.fine = w.lift.fine = .05f;
            w.snap(r);
            w.radius.snap(30);
            w.shown = true;
        }
        w.fade.snap(1);
    }
    focus_x = W / 2;
    focus_y = H / 2;
    mode = in_overview;
    aim_all();
}

static void throw_away(int app, float speed)
{
    Window &w = windows[app];
    w.gone = true;
    w.lift.speed = fminf(speed, -900);
    w.lift.aim(-H, .55f * pace, 1);
    int i = place_in_order(app);
    norder--;
    for (; i < norder; i++) order[i] = order[i + 1];
    if (app == app_settings) settings_open(0);
    scroll_cards.aim(fmaxf(0, fminf(scroll_cards.target, (float)norder - 1)));
    buzz("soft");
    if (norder) aim_all(); else go_home();
}

static void go_back()
{
    if (panel.target > .5f) { close_panel(); return; }
    if (mode == in_app && front == app_settings && settings_back()) return;
    go_home();
}

/* ---- fingers ---- */

static bool in_panel_zone(float x, float y) { return (y < safe_top + 16 && x > W * .5f) || (x > W - 18 && y < nav_top); }

static void touch_step()
{
    int last = !drawing;
    finger.click = 0;
    if (touch.began) {
        finger.button = finger.level = 0;
        finger.scroll = nullptr;
        finger.x = touch.x;
        finger.y = touch.y;
        press_at = { touch.x, touch.y };
        finger.doing = finger.undecided;
        const Hot *hit = nullptr;
        for (int i = nhots[last]; i-- && !hit;) if (hots[last][i].r.has(touch.x, touch.y) && hots[last][i].kind != hot_scroll) hit = &hots[last][i];
        for (int i = nhots[last]; i-- && !finger.scroll;) if (hots[last][i].r.has(touch.x, touch.y) && hots[last][i].kind == hot_scroll) finger.scroll = (Scroll *)hots[last][i].what;
        bool zone = panel.target < .5f && in_panel_zone(touch.x, touch.y);
        if (zone) finger.scroll = nullptr;
        if (finger.scroll) { finger.scroll->held = true; finger.scroll->v = 0; finger.scroll_from = finger.scroll->y; }
        if (hit && !zone) {
            if (hit->kind == hot_level) { finger.level = hit->id; finger.level_now = -1; }
            else if (hit->kind == hot_button) { finger.button = hit->id; if (Spring *s = press_of(hit->id, true)) s->aim(1, .16f, 1); }
            else if (hit->kind == hot_wall) ripple(touch.x, touch.y, .8f);
        }
        card_held = -1;
    }
    float dx = touch.x - finger.x, dy = touch.y - finger.y;
    if (finger.doing == finger.undecided && (touch.down || touch.ended) && (fabsf(dx) > 9 || fabsf(dy) > 9)) {      /* a flick can be over by now */
        bool panel_open = panel.target > .5f, up = fabsf(dy) > fabsf(dx);
        if (finger.level) finger.doing = finger.pulling;
        else if (panel_open || in_panel_zone(finger.x, finger.y)) {
            finger.doing = finger.paneling;
            panel_closing = panel_open;
            if (!panel_open) { panel_from_side = !(finger.y < safe_top + 24 && fabsf(dy) >= fabsf(dx) * .6f); buzz("light"); }
            panel_from = panel.value;
        } else if (mode == in_overview && finger.y < nav_top) {
            finger.doing = finger.carding;
            cards_from = scroll_cards.value;
            if (up) for (int i = 0; i < norder; i++) {
                Rect r = windows[order[i]].rect();
                r.x += scroll_cards.value * card_step();
                if (r.has(finger.x, finger.y)) card_held = order[i];
            }
        } else if (finger.scroll && up) finger.doing = finger.scrolling;
        else if (finger.button) finger.doing = finger.nothing;
        if (finger.doing != finger.undecided) {
            if (!touch.ended) {
                finger.x = touch.x;
                finger.y = touch.y;
                dx = dy = 0;
            }
            if (finger.button) { if (Spring *s = press_of(finger.button, false)) s->aim(0, .38f, .55f); finger.button = 0; }
        }
    }
    if (touch.down || touch.ended) switch (finger.doing) {
    case decltype(finger)::scrolling: {
        Scroll &s = *finger.scroll;
        float raw = finger.scroll_from - dy;
        s.y = raw < 0 ? -rubber(-raw, 160) : raw > s.most ? s.most + rubber(raw - s.most, 160) : raw;
        if (touch.ended) s.v = -touch.vy;
        break;
    }
    case decltype(finger)::pulling: {
        Rect r = finger.level_rect;
        float raw = finger.level_from + (finger.level_upright ? -dy / r.h : dx / r.w);
        finger.level_now = clamp01(raw);
        finger.level_past = finger.level_upright ? raw > 1 ? rubber((raw - 1) * r.h, 26) : raw < 0 ? -rubber(-raw * r.h, 26) : 0 : 0;
        break;
    }
    case decltype(finger)::paneling: {
        float along = panel_closing ? fminf(0, fabsf(dy) > fabsf(dx) ? dy / (H * .36f) : -dx / (W * .72f)) : panel_from_side ? -dx / (W * .72f) : dy / (H * .36f);
        float raw = panel_from + along;
        panel.snap(raw < 0 ? 0 : raw > 1 ? 1 + rubber(raw - 1, .10f) : raw);
        if (touch.ended) {
            float speed = panel_closing ? fabsf(touch.vy) > fabsf(touch.vx) ? touch.vy / (H * .36f) : -touch.vx / (W * .72f) : panel_from_side ? -touch.vx / (W * .72f) : touch.vy / (H * .36f);
            bool on = panel.value + speed * .18f > (panel_closing ? .72f : .38f);
            panel.aim(on ? 1 : 0, .42f * pace, on ? .80f : 1);
            panel.speed = fmaxf(-7, fminf(7, speed));
        }
        break;
    }
    case decltype(finger)::carding:
        if (card_held >= 0) {
            Window &w = windows[card_held];
            w.lift.snap(dy < 0 ? dy : rubber(dy, 40));
            if (touch.ended) { if (dy < -H * .16f || touch.vy < -700) throw_away(card_held, touch.vy); else w.lift.aim(0, .34f, .86f); }
        } else {
            float most = fmaxf(0, (float)norder - 1), raw = cards_from + dx / card_step();
            scroll_cards.snap(raw < 0 ? -rubber(-raw, .35f) : raw > most ? most + rubber(raw - most, .35f) : raw);
            if (touch.ended) {
                scroll_cards.aim(fmaxf(0, fminf(most, roundf(scroll_cards.value + touch.vx / card_step() * .16f))));
                scroll_cards.speed = touch.vx / card_step();
            }
        }
        break;
    default: break;
    }
    if (touch.ended) {
        if (finger.button) {
            if (Spring *s = press_of(finger.button, false)) s->aim(0, .38f, .55f);
            finger.click = finger.button;
        }
        if (finger.scroll) finger.scroll->held = false;
        finger.scroll = nullptr;
        finger.button = finger.level = 0;
        finger.doing = finger.nothing;
    }
    touch.began = touch.ended = false;
}

/* A list that was let go runs on, and springs back from beyond its ends. */
static bool scroll_step(Scroll &s)
{
    if (s.held) return true;
    float over = s.y < 0 ? s.y : s.y > s.most ? s.y - s.most : 0;
    if (over != 0) {
        float w = 6.2831853f / .42f, e = expf(-w * dt), n = e * (over + (s.v + w * over) * dt);
        s.v = e * (s.v - w * (s.v + w * over) * dt);
        s.y += n - over;
        if (fabsf(n) < .3f && fabsf(s.v) < 10) { s.y = s.y < s.most / 2 ? 0 : s.most; s.v = 0; }
        return true;
    }
    if (fabsf(s.v) < 8) { s.v = 0; return false; }
    s.y += s.v * dt;
    s.v *= expf(-2.1f * dt);
    return true;
}

/* ---- the home screen ---- */

static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

static Color ink() { float d = light.palette.dark; return { .03f + .97f * d, .14f + .86f * d, .24f + .76f * d, 1 }; }
static Color sun() { return { light.palette.sun[0], light.palette.sun[1], light.palette.sun[2], 1 }; }

static void time_text(char out[16], const Clock &c)
{
    int h = c.is24 ? c.hour : (c.hour + 11) % 12 + 1;
    snprintf(out, 16, c.is24 ? "%02d:%02d" : "%d:%02d", h, c.minute);
}

static void arrange()
{
    float wide = fminf(W - 48, 420), x = (W - wide) / 2, y = safe_top + (H > 700 ? 136 : 100), gap = 15, tile = fminf((wide - gap) / 2, H * .21f);
    tile_system = { x, y, (wide - gap) / 2, tile };
    tile_activity = { x + (wide + gap) / 2, y, (wide - gap) / 2, tile };
    /* Round icons in a tray with round ends: both curves have the same middle. */
    float icon = 62, in = 15, between = 22, w = in * 2 + icon * apps + between * (apps - 1);
    tray = { (W - w) / 2, nav_top - 14 - icon - in * 2, w, icon + in * 2 };
    for (int a = 0; a < apps; a++) icon_place[a] = { tray.x + in + (icon + between) * (float)a, tray.y + in, icon, icon };
}

/* Where something on the home screen is while an app is in front: a little smaller, and pushed aside by the app that grew there. */
static State home_place(Rect r, float k)
{
    float s = (1 - .13f * away.value) * k, cx = W / 2, cy = H * .615f, a = 1 - .13f * away.value;
    float mx = cx + (r.mx() - cx) * a + (r.mx() - focus_x) * .10f * away.value, my = cy + (r.my() - cy) * a + (r.my() - focus_y) * .10f * away.value;
    return enter(mx - r.w * s / 2, my - r.h * s / 2, s);
}

static void draw_home(float seen)
{
    if (seen < .004f) return;
    State was = now;
    now.alpha *= seen;
    now.live = mode == at_home && panel.value < .05f && seen > .9f;
    hot(1, { 0, 0, W, H }, hot_wall);
    Clock c = tell_time();
    char t[48];
    State here = now;
    Rect clock = { (W - fminf(W - 48, 420)) / 2, safe_top + 14, fminf(W - 48, 420), 112 };
    home_place(clock, 1);
    time_text(t, c);
    text(Large, 86, -4, 72, hex(0xffffff), t);
    snprintf(t, sizeof t, "%s, %s %d", days[c.weekday], months[c.month], c.day);
    text(Medium, 17, 2, 101, hex(0xffffff), t);
    now = here;

    Color i = ink();
    for (int k = 0; k < 2; k++) {
        Rect r = k ? tile_activity : tile_system;
        float p = pressed(10 + (uint32_t)k);
        home_place(r, 1 - .06f * p);
        Rect in = { 0, 0, r.w, r.h };
        Glass g;
        g.radius = 30;
        g.strength = 1 + .5f * p;
        g.glow = p;
        glass(in, g);
        shine(10 + (uint32_t)k, in, 30, sun());
        if (!k) {
            symbol(sym_chip, { 29, 30 }, 22, i);
            text(Bold, 14.5f, 47, 35, i, "OpenHarmony");
            snprintf(t, sizeof t, "%d", nservices);
            text(Large, 50, 16, r.h - 40, i, t);
            text(Medium, 13.5f, 18, r.h - 19, with(i, .80f), "services running");
        } else {
            symbol(phone.wifi ? sym_wifi : phone.cell ? sym_cell : sym_nowifi, { 29, 30 }, 22, i);
            text(Bold, 14.5f, 47, 35, i, phone.wifi ? "Wi-Fi" : phone.cell ? "Cellular" : "Offline");
            float level = phone.battery < 0 ? 0 : (float)phone.battery / 100;
            snprintf(t, sizeof t, phone.battery < 0 ? "0%%" : "%d%%", phone.battery);
            text(Large, 50, 16, r.h - 40, i, t);
            text(Medium, 13.5f, 18, r.h - 19, with(i, .80f), phone.battery < 0 ? "battery unknown" : phone.charging ? "charging" : "battery");
            box({ r.w - 30, 58, 10, r.h - 78 }, 5, with(i, .16f));
            float h = fmaxf(10, (r.h - 78) * level);
            box({ r.w - 30, r.h - 20 - h, 10, h }, 5, i);
        }
        Rect all = in;
        if (button(10 + (uint32_t)k, all)) { settings_open(k ? 5 : 7); open_app(app_settings, &r); }
        now = here;
    }

    home_place(tray, 1);
    Glass g;
    g.radius = tray.h / 2;
    glass({ 0, 0, tray.w, tray.h }, g);
    now = here;
    for (int a = 0; a < apps; a++) {
        Rect r = icon_place[a];
        float p = pressed(20 + (uint32_t)a);
        bool out = windows[a].shown && windows[a].from_icon && windows[a].origin.y == r.y && windows[a].origin.x == r.x && !windows[a].gone;
        home_place(r, 1 - .08f * p);
        if (!out) {
            Glass k;
            k.radius = r.w / 2;
            k.tint = about[a].color;
            k.glow = p;
            glass({ 0, 0, r.w, r.h }, k);
            shine(20 + (uint32_t)a, { 0, 0, r.w, r.h }, r.w / 2, hex(0xffffff));
            symbol(about[a].sign, { r.w / 2, r.h / 2 }, 33, hex(0xffffff));
        }
        if (button(20 + (uint32_t)a, { -6, -6, r.w + 12, r.h + 12 })) open_app(a);
        now = here;
    }
    now = was;
}

/* ---- windows ---- */

static bool covered;                                    /* an app fills the screen and lies still */

static void draw_window(int a)
{
    Window &w = windows[a];
    Rect r = w.rect();
    r.x += w.gone ? 0 : scroll_cards.value * card_step() * overview.value;
    r.y += w.lift.value;
    bool moving = w.x.moving() || w.y.moving() || w.w.moving() || w.h.moving() || w.fade.moving() || w.lift.moving() || overview.moving();
    float open = w.from_icon ? clamp01((w.w.value - w.origin.w) / fmaxf(W - w.origin.w, 1)) : 1, seen = smooth(open, .10f, .46f), t = smooth(open, .05f, .55f);
    float radius = fminf(w.radius.value, fminf(r.w, r.h) / 2);
    State was = now;
    now.alpha *= w.fade.value;
    bool full = mode == in_app && front == a && !moving;
    if (full) { covered = true; radius = 0; } else {
        /* It is a pane of glass that carries the app: small, it is the icon; large, it is the app. */
        Glass g;
        g.radius = radius + 1.4f * t;
        g.strength = 1.1f + .5f * sinf(3.14159f * open);
        g.tint = mix(about[a].color, theme.page, t);            /* solid all the way: nothing behind an app shows through it */
        g.glow = .7f * sinf(3.14159f * fminf(1, open * 1.4f));
        glass(r.inset(-1.4f * t), g);
    }
    if (seen > .004f) {
        State here = now;
        now.alpha *= seen;
        now.live = mode == in_app && front == a && open > .85f && overview.value < .05f && panel.value < .05f;      /* it need not have come to rest */
        now.clip = r;
        now.clip_radius = radius;
        float s = fmaxf(r.w / W, r.h / H);
        enter(r.x + (r.w - W * s) / 2, r.y, s);
        if (a == app_settings) settings_draw(0); else log_draw(0);
        now = here;
    }
    if (w.from_icon) {
        float k = 1 - smooth(open, .04f, .34f), size = fminf(33 + (fminf(r.w, r.h) - 62) * .42f, 120);
        symbol(about[a].sign, { r.mx(), r.my() }, fmaxf(size, 8), hex(0xffffff, k));
    }
    float cards = overview.value * (1 - fminf(1, fabsf(w.lift.value) / 160));
    if (cards > .01f) {
        box({ r.x + 6, r.y - 33, 22, 22 }, 11, with(about[a].color, cards));
        symbol(about[a].sign, { r.x + 17, r.y - 22 }, 13, hex(0xffffff, cards));
        text(Bold, 14.5f, r.x + 36, r.y - 17, hex(0xffffff, cards), about[a].name);
    }
    now = was;
    /* Close enough to its icon that the icon can take over: same place, same size, same colour. */
    bool there = w.from_icon && fabsf(r.w - w.origin.w) < .6f && fabsf(r.mx() - w.origin.mx()) < .6f && fabsf(r.my() - w.origin.my()) < .6f && fabsf(w.y.speed) < 40;
    if (w.leaving && !w.gone && (!moving || w.fade.value < .01f || there)) {
        w.shown = false;
        if (w.from_icon) { ripple(w.origin.mx(), w.origin.my(), 1); buzz("soft"); }
        w.from_icon = false;
    }
    if (w.gone && (w.lift.value < -H * .95f || w.fade.value < .01f)) { w.shown = w.gone = false; }
}

static void draw_windows()
{
    covered = false;
    for (int i = norder; i--;) if (windows[order[i]].shown && !windows[order[i]].gone && !(mode == in_app && order[i] == front)) draw_window(order[i]);
    if (mode == in_app && windows[front].shown) draw_window(front);
    for (int a = 0; a < apps; a++) if (windows[a].gone) draw_window(a);
    if (overview.value > .01f) {
        State was = now;
        now.alpha *= overview.value;
        now.live = mode == in_overview && panel.value < .05f;
        if (!norder && mode == in_overview) text(Medium, 17, W / 2, H * .46f, hex(0xffffff), "No open apps", Center);
        for (int i = norder; now.live && i--;) {
            Rect r = windows[order[i]].rect();
            r.x += scroll_cards.value * card_step();
            uint32_t id = 40 + (uint32_t)order[i];
            if (button(id, r)) { buzz("light"); open_app(order[i]); break; }
        }
        if (now.live) {
            if (clicked(1)) go_home();
            hot(1, { 0, 0, 0, 0 }, hot_wall);
        }
        if (norder) {
            Rect r = { W / 2 - 60, nav_top - 52, 120, 42 };
            float p = pressed(39);
            Glass g;
            g.radius = 21;
            g.glow = p;
            glass(r.scaled(1 - .05f * p), g);
            shine(39, r.scaled(1 - .05f * p), 21, sun());
            text(Bold, 14.5f, r.mx(), r.my() + 5, ink(), "Close all", Center);
            if (button(39, r)) { buzz("light"); while (norder > 1) { int a = order[norder - 1]; throw_away(a, -900); } if (norder) throw_away(order[0], -900); }
        }
        now = was;
    }
}

/* ---- the control panel ---- */

/* Where a piece is while the panel is on its way. Pieces close to the corner it comes from lead; the rest follow. */
static State panel_place(Rect r, float k)
{
    float p = panel.value, distance = panel_from_side ? (W - r.mx()) / W * .5f + r.my() / H * .25f : r.my() / H, late = fminf(.6f, distance * 1.1f);
    float q = fmaxf(0, p - late * (1 - p)), off = fmaxf(0, 1 - q), past = fmaxf(0, p - 1), s = (1 - .12f * off) * k, mx = r.mx(), my = r.my();
    if (panel_from_side) mx += off * 60 - past * 90; else my += past * (r.my() - 60) * .9f - off * 44;      /* pulled further than it goes, the rows move apart */
    State was = enter(mx - r.w * s / 2, my - r.h * s / 2, s);
    now.alpha *= smooth(q, .10f, .70f);
    return was;
}

static void open_page(int page) { settings_open(page); buzz("light"); open_app(app_settings); }

static void draw_panel()
{
    if (panel.value < .001f) return;
    State was = now;
    Light kept = light;
    light.mist = 1;
    light.zoom = 1.12f - .06f * fminf(1, panel.value);
    light.shade = .10f + .20f * light.palette.dark;
    scene(smooth(panel.value, 0, .55f));
    now.live = panel.target > .5f;
    hot(100, { 0, 0, W, H });                           /* a touch beside the pieces closes it */
    bool close = clicked(100);
    Color i = ink(), s = sun(), night = hex(0x0a1f38);
    float wide = fminf(W - 48, 400), x = (W - wide) / 2, gap = 14, one = (wide - gap * 3) / 4, two = one * 2 + gap, y = safe_top + 8;
    if (W > 600) x = W - wide - 24;

    Rect r = { x, y, wide, 44 };
    State here = panel_place(r, 1);
    Clock c = tell_time();
    char t[64];
    snprintf(t, sizeof t, "%s, %s %d", days[c.weekday], months[c.month], c.day);
    text(Bold, 19, 2, 29, hex(0xffffff), t);
    float k = pressed(101);
    symbol(sym_wheel, { wide - 20, 22 }, 27 * (1 - .12f * k), hex(0xffffff));
    if (button(101, { wide - 48, -4, 56, 52 })) open_page(0);
    now = here;
    y += 54;

    /* Two large pieces for what connects the phone. */
    for (int n = 0; n < 2; n++) {
        r = { x, y + (one + gap) * (float)n, two, one };
        uint32_t id = 102 + (uint32_t)n;
        k = pressed(id);
        here = panel_place(r, 1 - .04f * k);
        Glass g;
        g.radius = one / 2;
        g.glow = .8f * k;
        glass({ 0, 0, r.w, r.h }, g);
        shine(id, { 0, 0, r.w, r.h }, one / 2, s);
        bool on = n ? phone.battery >= 0 : phone.wifi || phone.cell;
        float m = one / 2;
        box({ m - 23, m - 23, 46, 46 }, 23, on ? n ? hex(0x2fb457) : hex(0x1b7cf2) : with(i, .18f));
        symbol(n ? phone.charging ? sym_charging : sym_battery : phone.wifi ? sym_wifi : phone.cell ? sym_cell : sym_nowifi, { m, m }, 25, on ? hex(0xffffff) : i);
        const char *a = n ? "Battery" : phone.wifi ? "Wi-Fi" : phone.cell ? "Cellular" : "Offline";
        snprintf(t, sizeof t, "%d%%", phone.battery);
        text_in(Bold, 15, m + 32, m - 2, r.w - m - 44, i, a);
        text_in(Medium, 12.5f, m + 32, m + 16, r.w - m - 44, with(i, .78f), n ? phone.battery < 0 ? "Unknown" : t : on ? "Connected" : "No connection");
        if (button(id, { 0, 0, r.w, r.h })) { close = false; open_page(n ? 5 : 1); }
        now = here;
    }

    /* Two levels that are pulled up and down. Pulled past the end, the glass gives. */
    static Spring give[2] = { Spring(0, .4f, .55f, .05f), Spring(0, .4f, .55f, .05f) }, shown[2] = { Spring(-1, .2f, 1), Spring(-1, .2f, 1) };
    for (int n = 0; n < 2; n++) {
        r = { x + two + gap + (one + gap) * (float)n, y, one, one * 2 + gap };
        float &v = n ? phone.volume : phone.brightness;
        if (shown[n].value < 0) shown[n].snap(v);
        float g0 = give[n].value, thin = fminf(fabsf(g0) * .22f, 6);
        Rect q = { r.x + thin / 2, g0 > 0 ? r.y - g0 : r.y, r.w - thin, r.h + fabsf(g0) };
        here = panel_place(r, 1);
        Rect in = { q.x - r.x, q.y - r.y, q.w, q.h };
        Pull u = level(104 + (uint32_t)n, { 0, 0, r.w, r.h }, v, true);
        if (u.held) { if (fabsf(u.value - v) > .002f) { v = u.value; set_level(n ? "volume" : "brightness", v); } give[n].snap(u.past); shown[n].snap(v); }
        else { give[n].aim(0); shown[n].aim(v); }
        give[n].step(dt);
        shown[n].step(dt);
        Glass g;
        g.radius = 28;
        glass(in, g);
        Rect clip = now.clip;
        float clip_radius = now.clip_radius, h = in.h * shown[n].value;
        now.clip = { now.ox + in.x * now.s, now.oy + in.y * now.s, in.w * now.s, in.h * now.s };
        now.clip_radius = 28 * now.s;
        box({ in.x, in.y + in.h - h, in.w, h }, 0, with(s, .90f));
        now.clip = clip;
        now.clip_radius = clip_radius;
        symbol(n ? sym_sound : sym_sun, { in.x + in.w / 2, in.y + in.h - 32 }, 27, mix(i, night, smooth(shown[n].value, .12f, .24f)));
        now = here;
    }
    y += one * 2 + gap * 2;

    /* Four round switches. Switched on, they fill with sunlight. */
    static Spring lit[4] = { Spring(0, .4f, 1), Spring(0, .4f, 1), Spring(0, .4f, 1), Spring(0, .4f, 1) };
    static const Symbol signs[4] = { sym_torch, sym_moon, sym_cup, sym_drop };
    static const char *const words[4] = { "Flashlight", "Dark mode", "Stay awake", "Light effects" };
    const bool on[4] = { phone.torch, dark_apps, choice.awake, choice.effects };
    for (int n = 0; n < 4; n++) {
        uint32_t id = 110 + (uint32_t)n;
        k = pressed(id);
        r = { x + (one + gap) * (float)n, y, one, one };
        here = panel_place(r, 1 - .06f * k);
        lit[n].aim(on[n]);
        lit[n].step(dt);
        Glass g;
        g.radius = one / 2;
        g.tint = with(s, .94f * lit[n].value);
        g.glow = .8f * k + .25f * lit[n].value;
        if (lit[n].value > .01f) glow({ one / 2, one / 2 + 4 }, one * .95f, with(s, .34f * lit[n].value));       /* a lamp that is on lights what is around it */
        glass({ 0, 0, one, one }, g);
        shine(id, { 0, 0, one, one }, one / 2, hex(0xffffff));
        symbol(signs[n], { one / 2, one / 2 }, 29, mix(i, night, clamp01(lit[n].value)));
        text(Medium, 12, one / 2, one + 19, i, words[n], Center);
        if (button(id, { 0, 0, one, one + 24 })) {
            buzz("light");
            if (n == 0) { phone.torch = !phone.torch; set_device("torch", phone.torch ? "1" : "0"); }
            if (n == 1) choice.look = dark_apps ? 1 : 2;
            if (n == 2) choice.awake = !choice.awake;
            if (n == 3) choice.effects = !choice.effects;
            choices_changed();
        }
        now = here;
    }
    y += one + 26 + gap;

    /* The four times of day, and the clock: each a drop of its own sky. */
    r = { x, y, wide, 92 };
    here = panel_place(r, 1);
    Glass g;
    g.radius = 28;
    glass({ 0, 0, r.w, r.h }, g);
    static const char *const lights[5] = { "Clock", "Dawn", "Midday", "Dusk", "Night" };
    for (int n = 0; n < 5; n++) {
        int v = n ? n - 1 : 4;
        float w = (r.w - 20) / 5, cx = 10 + w * ((float)n + .5f);
        uint32_t id = 120 + (uint32_t)n;
        k = 1 - .07f * pressed(id);
        scene_in({ cx - 20 * k, 35 - 20 * k, 40 * k, 40 * k }, 20 * k, palettes[light_for(v)], { W * .16f, H * .615f - W * .66f, W, W }, 1);
        if (!n) symbol(sym_clock, { cx, 35 }, 21, hex(0xffffff));
        if (choice.light == v) ring({ cx - 24.5f, 35 - 24.5f, 49, 49 }, 24.5f, 2, i);
        text(Medium, 12, cx, 77, i, lights[n], Center);
        if (button(id, { cx - w / 2, 0, w, r.h })) { buzz("light"); choice.light = v; choices_changed(); }
    }
    now = here;
    light = kept;
    now = was;
    if (close) close_panel();
}

/* ---- the bars ---- */

static void draw_bars(float seen)
{
    /* Dark on a light app, white on everything else. */
    float dark = 0;
    if (mode == in_app && !dark_apps && windows[front].shown) {
        Window &w = windows[front];
        dark = (w.from_icon ? smooth((w.w.value - w.origin.w) / fmaxf(W - w.origin.w, 1), .6f, .95f) : 1) * (1 - overview.value);
    }
    dark *= 1 - smooth(panel.value, .1f, .6f);
    Color c = mix(hex(0xffffff), hex(0x14181e), dark);
    State was = now;
    now.alpha *= seen;
    now.live = seen > .5f;
    char t[24];
    float y = safe_top > 50 ? safe_top * .60f : safe_top * .5f, side = W > 360 ? 34 : 18, x = W - side + 4;
    time_text(t, tell_time());
    text(Bold, 16, side, y + 5.5f, with(c, smooth(away.value + panel.value, .3f, .9f)), t);
    /* The battery, filled as far as it is. */
    ring({ x - 27, y - 6.5f, 25, 13 }, 4.2f, 1.2f, with(c, .55f));
    box({ x - 1, y - 2, 1.8f, 4 }, .9f, with(c, .55f));
    if (phone.battery >= 0) box({ x - 25, y - 4.5f, fmaxf(3, 21 * (float)phone.battery / 100), 9 }, 2.4f, phone.charging ? hex(0x34c759) : c);
    x -= 32;
    if (phone.battery >= 0) { snprintf(t, sizeof t, "%d", phone.battery); x -= text(Bold, 12.5f, x, y + 4.5f, c, t, Right) + 5; }
    symbol(phone.wifi ? sym_wifi : phone.cell ? sym_cell : sym_nowifi, { x - 9, y }, 18, c);

    /* In an app, the buttons stand in a piece of glass over whatever the app shows there. */
    float in = 0;
    if (mode == in_app && windows[front].shown) { Window &v = windows[front]; in = (v.from_icon ? smooth((v.w.value - v.origin.w) / fmaxf(W - v.origin.w, 1), .82f, .99f) : 1) * (1 - overview.value) * (1 - smooth(panel.value, 0, .3f)); }
    if (in > .01f) {
        float bw = fminf(W - 72, 300);
        behind({ 0, nav_top - 40, W, H - nav_top + 40 });
        Lens g;
        g.radius = 25;
        g.tint = dark_apps ? hex(0x3a4048, .42f) : hex(0xffffff, .38f);
        g.shadow = dark_apps ? .9f : .40f;
        g.opacity = in;
        lens({ (W - bw) / 2, nav_top + 1, bw, 50 }, g);
    }
    static const Symbol keys[3] = { sym_back, sym_home, sym_recents };
    float wide = lerp(fminf(W, 440), fminf(W - 72, 300) + 24, in), w = wide / 3, left = (W - wide) / 2;
    for (int n = 0; n < 3; n++) {
        uint32_t id = 200 + (uint32_t)n;
        float k = pressed(id), cx = left + w * ((float)(choice.back_right ? 2 - n : n) + .5f), cy = nav_top + 26;
        if (k > .01f) glow({ cx, cy }, 30 + 26 * clamp01(k), with(mix(c, sun(), dark < .5f ? .6f : 0), .55f * clamp01(k)));
        symbol(keys[n], { cx, cy }, 23 * (1 - .20f * k), c);
        if (button(id, { cx - w / 2, nav_top, w, H - nav_top })) {
            buzz("light");
            if (n == 0) go_back(); else if (n == 1) go_home(); else toggle_overview();
        }
    }
    now = was;
}

/* ---- the boot animation ---- */

static double boot_began, boot_done;                    /* done: when the harbour begins to open */
static Spring progress(0, .9f, 1), hole(0, .85f, 1);

/* A porthole in the dark, with the first light behind it. Its rim fills as OpenHarmony's services start; then it opens onto the home screen. */
static bool draw_boot()
{
    float t = (float)(clock_now - boot_began);
    if (!boot_done) {
        progress.aim(fminf(1, (float)nservices / 40));
        if ((t > 3.4f && nservices >= 30) || t > 9) { boot_done = clock_now; progress.aim(1, .3f, 1); hole.aim(1); }
    }
    progress.step(dt);
    hole.step(dt);
    float o = hole.value, cx = W / 2, cy = lerp(H * .40f, H * .5f, o), r = lerp(78, hypotf(W, H) * .56f, o * o * (3 - 2 * o));
    float in = smooth(t, .15f, 1.1f), sea = H * .615f;
    /* The sun stands in the middle of the porthole, and moves to its place on the home screen as that opens. */
    Vec shift = { lerp(W * .66f - cx, 0, o), lerp(sea + 4 - H * .40f, 0, o) };
    light.drop = lerp(.10f * (1 - smooth(t, .4f, 3.0f)), 0, o);
    State was = now;
    now.alpha *= in;
    Glass g;
    g.radius = r;
    g.frost = 0;
    g.strength = lerp(.06f, 0, smooth(o, 0, .6f));
    g.shift = shift;
    glow({ cx, cy }, r * 1.9f, with(sun(), .16f * (1 - o)));
    glass({ cx - r, cy - r, 2 * r, 2 * r }, g);
    now = was;

    float k = 1 - smooth(o, 0, .35f);
    if (k > .004f) {
        now.alpha *= k;
        Color white = hex(0xffffff);
        arc({ cx, cy }, r + 9, 2.4f, 0, 1, with(white, .13f * in));
        arc({ cx, cy }, r + 9, 2.4f, 0, progress.value, with(sun(), in));
        /* The wheel draws itself: the ring first, then the spokes, one after the other, while it turns into place. */
        float spin = (1 - smooth(t, .2f, 2.2f)) * -.42f + o * .25f, size = r / 78;
        float all = smooth(t, .3f, 1.2f);
        arc({ cx, cy }, 35 * size, 6.4f * size, spin, all, white);
        arc({ cx, cy }, 9.5f * size, 6 * size, spin, all, white);
        for (int i = 0; i < 8; i++) {
            float g1 = smooth(t, .7f + .09f * (float)i, 1.25f + .09f * (float)i), a = ((float)i / 8 + spin) * 6.2831853f, from = 12 * size, to = lerp(12, 56, g1) * size;
            if (g1 > .001f) line({ cx + from * sinf(a), cy - from * cosf(a) }, { cx + to * sinf(a), cy - to * cosf(a) }, 6.4f * size, white);
        }
        /* The name, letter by letter. */
        const char *name = "Harbor OS";
        float size2 = 34, x = cx - (width(Bold, size2, name) + 8) / 2;
        for (int i = 0; name[i]; i++) {
            char one[2] = { name[i], 0 };
            float a = smooth(t, 1.35f + .06f * (float)i, 1.85f + .06f * (float)i);
            text(Bold, size2, x, H * .40f + 78 + 76 + 10 * (1 - a), with(white, a), one);
            x += width(Bold, size2, one) + 1;
        }
        float b = smooth(t, 2.1f, 2.8f);
        text(Medium, 15.5f, cx, H - safe_bottom - 66, with(white, .92f * b), "Powered by OpenHarmony", Center);
        text(Regular, 13.5f, cx, H - safe_bottom - 44, with(white, .60f * b), "for iPhone", Center);
        now = was;
    }
    return o < .999f || t < 1;
}

/* ---- */

static void demo();

int main()
{
    /* It can be started before the phone's screen is known. */
    char t[200] = "";
    int w = 0, h = 0;
    float scale = 3;
    for (int i = 0; i < 100; i++) {
        if (device("screen", t, sizeof t) && sscanf(t, "%d %d %f %f %f %f", &w, &h, &scale, &safe_top, &safe_bottom, &corner) == 6 && w > 0) break;
        usleep(100000);
    }
    if (!w) { say("there is no screen"); return 1; }
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLConfig config;
    EGLint n = 0;
    static const EGLint want[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, 0x40, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    static const EGLint three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    if (!d || !eglInitialize(d, nullptr, nullptr) || !eglChooseConfig(d, want, &config, 1, &n) || !n) { say("the graphics did not open: %#x", eglGetError()); return 1; }
    const EGLint size[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
    EGLSurface surface = eglCreatePbufferSurface(d, config, size);
    EGLContext context = eglCreateContext(d, config, EGL_NO_CONTEXT, three);
    if (!surface || !context || !eglMakeCurrent(d, surface, surface, context)) { say("the screen did not open: %#x", eglGetError()); return 1; }
#ifndef PLACES
#define PLACES ""
#endif
    if (!gfx_open(w, h, scale, PLACES "/system/etc/harbor/letters")) { say("could not get ready to draw"); return 1; }
    if (safe_top < 24) safe_top = 24;
    nav_top = H - (safe_bottom > 0 ? safe_bottom * .5f + 22 : 26) - 26;
    touch_open(scale);
    load_choices();
    look_at_phone();
    find_services();
    arrange();
    light_now = light_for(choice.light);
    light_from = light_to = palettes[light_now];
    follow_choices();
    set_device("awake", choice.awake ? "1" : "0");
    set_device("ready", "1");
    say("drawing at %d x %d", w, h);

    double last = clock_now = seconds(), slow = 0, medium = 0;
    boot_began = clock_now;
    bool booting = true;
    for (;;) {
        /* Everything the finger did since the last frame; a press or a release gets a frame of its own. */
        Touch next = touch;
        while (touch_read(next)) { touch = next; if (next.began || next.ended) break; }
        clock_now = seconds();
        dt = (float)fmin(clock_now - last, .05);
        last = clock_now;
        if (clock_now - slow > 2) { slow = clock_now; look_at_phone(); follow_choices(); }
        if (clock_now - medium > (booting ? .2 : 2)) { medium = clock_now; find_services(); }
        demo();

        bool busy = touch.down || touch.ended || booting;
        if (touch.began) for (auto &p : presses) if (p.id && !p.at.moving() && p.at.value == 0) p.id = 0;
        if (finger.level && touch.began) { }
        touch_step();
        if (finger.level && finger.level_now < 0) {     /* a level starts from what it is */
            float v = finger.level == 104 || finger.level == 0x1000u + 36 * 16 ? phone.brightness : phone.volume;
            finger.level_from = finger.level_now = v;
        }
        busy |= away.step(dt) | overview.step(dt) | scroll_cards.step(dt) | panel.step(dt) | turn.step(dt) | (clock_now < ripple_until);
        for (auto &v : windows) if (v.shown) busy |= v.step();
        for (auto &p : presses) if (p.id) busy |= p.at.step(dt);
        for (Hot &z : hots[!drawing]) { if (&z - hots[!drawing] >= nhots[!drawing]) break; if (z.kind == hot_scroll) busy |= scroll_step(*(Scroll *)z.what); }

        /* How the light falls now. */
        light.time += dt;
        light.palette = blend(light_from, light_to, turn.value);
        if (choice.tilt && device("tilt", t, sizeof t)) tilt.aim(fmaxf(-1, fminf(1, strtof(t, nullptr) * 1.6f))); else tilt.aim(0);
        tilt.step(dt);
        light.tilt = tilt.value;
        light.strength = choice.effects ? 1 : .30f;
        light.mist = .85f * smooth(away.value, 0, 1);
        light.zoom = 1 + .12f * away.value;
        light.shade = .18f * overview.value;
        light.drop = 0;

        nhots[drawing] = 0;
        gfx_begin();
        float opened = booting ? smooth(hole.value, .55f, 1) : 1;
        if (booting) booting = draw_boot();
        else if (!covered && panel.value < .55f) scene(1);
        if (opened > .01f) {
            draw_home((1 - smooth(away.value, 0, .62f)) * (1 - smooth(panel.value, 0, .32f)) * opened);
            draw_windows();
            draw_panel();
            draw_bars(opened);
        }
        gfx_end();
        drawing = !drawing;
        finger.click = 0;
        eglSwapBuffers(d, surface);

        /* Fast while something moves, slower for the sea alone, and hardly at all when nothing does. */
        if (!busy && touch_file() >= 0) {
            pollfd p = { touch_file(), POLLIN, 0 };
            poll(&p, 1, moving_picture ? 20 : 700);
            if (!moving_picture) last = seconds() - .008;
        }
    }
}

/* Goes to places by itself, so that a build can be looked at without anyone touching it: the file demo in /sys/class/harbor holds a word. */
static void demo()
{
    static char what[64];
    static int step;
    static bool looked;
    if (!looked) { looked = true; device("demo", what, sizeof what); }
    if (!what[0]) return;
    float t = (float)(clock_now - boot_began);
    auto at = [&](int n, float when) { if (step != n || t < when) return false; step++; return true; };
    if (!strcmp(what, "boot") || !strcmp(what, "home")) return;
    if (at(0, .3f)) nservices = nservices > 30 ? nservices : 30;
    if (!strcmp(what, "tour")) {
        if (at(1, 6.0f)) open_app(app_settings);
        if (at(2, 7.5f)) { settings_open(2); }
        if (at(3, 9.0f)) go_home();
        if (at(4, 10.4f)) { settings_open(7); open_app(app_settings, &tile_system); }
        if (at(5, 11.8f)) toggle_overview();
        if (at(6, 13.2f)) go_home();
        if (at(7, 14.4f)) { panel_from_side = false; panel.aim(1, .42f, .80f); }
        if (at(8, 16.0f)) close_panel();
        return;
    }
    if (!strcmp(what, "press")) {                       /* a finger on a button */
        if (at(1, 5.0f)) { settings_open(7); open_app(app_settings); }
        if (at(2, 6.0f)) { touch.began = touch.down = true; touch.x = W * .36f; touch.y = safe_top + 290; }
        return;
    }
    if (at(1, 5.6f)) {
        int page = !strncmp(what, "page", 4) ? atoi(what + 4) : 0;
        if (!strcmp(what, "panel")) panel.aim(1); else if (!strcmp(what, "log")) open_app(app_log); else { settings_open(page); open_app(app_settings); }
        if (!strcmp(what, "overview")) toggle_overview();
    }
}
