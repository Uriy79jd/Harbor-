/* Harbor OS's home program: the boot animation, the home screen, the apps' windows, recent apps, the control panel and the navigation bar.
 * It is an ordinary OpenHarmony program. OpenHarmony's init starts it, and it draws through OpenHarmony's EGL and OpenGL ES. */
#include "apps.h"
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
static struct Press { uint32_t id; Spring at, x, y; double since; } presses[32];
static Touch touch;
static struct {
    uint32_t button, click, level;
    int kind;
    float trail;
    float x, y, level_from, level_now, level_past;      /* where the finger went down */
    bool level_upright;
    Rect level_rect;
    Scroll *scroll;
    float scroll_from;
    enum { nothing, undecided, scrolling, pulling, paneling, carding, stretching, sliding, backing } doing;
} finger;

void hot(uint32_t id, Rect r, int kind, void *what)
{
    if (!now.live || nhots[drawing] == 400) return;
    Rect q = { now.ox + r.x * now.s, now.oy + r.y * now.s, r.w * now.s, r.h * now.s }, c = now.clip;
    float x0 = fmaxf(q.x, c.x), y0 = fmaxf(q.y, c.y), x1 = fminf(q.x + q.w, c.x + c.w), y1 = fminf(q.y + q.h, c.y + c.h);
    if (x1 > x0 && y1 > y0) hots[drawing][nhots[drawing]++] = { id, { x0, y0, x1 - x0, y1 - y0 }, kind, what };
}
bool clicked(uint32_t id) { return now.live && finger.click == id; }

static Press *press_of(uint32_t id, bool make)
{
    for (auto &p : presses) if (p.id == id) return &p;
    if (make) for (auto &p : presses) if (!p.id || (!p.at.moving() && p.at.value == 0 && !p.x.moving() && !p.y.moving())) {
        p.id = id; p.at = Spring(0, .26f, .62f); p.x = p.y = Spring(0, .2f, .7f, .02f); p.since = clock_now; return &p;
    }
    return nullptr;
}
float pressed(uint32_t id) { Press *s = press_of(id, false); return s ? s->at.value : 0; }
Vec pulled(uint32_t id) { Press *s = press_of(id, false); return s ? Vec{ s->x.value, s->y.value } : Vec{ 0, 0 }; }
double held(uint32_t id) { Press *s = finger.button == id ? press_of(id, false) : nullptr; return s ? clock_now - s->since : 0; }

static void take_hold(uint32_t id)
{
    finger.button = id;
    if (Press *s = press_of(id, true)) { s->at.aim(1, .16f, 1); s->since = clock_now; }
}
static void let_go()
{
    if (Press *s = press_of(finger.button, false)) { s->at.aim(0, .40f, .50f); s->x.aim(0, .46f, .38f); s->y.aim(0, .46f, .38f); }     /* it swings back like something soft */
    finger.button = 0;
}

Pull level(uint32_t id, Rect r, float value, bool upright)
{
    hot(id, r, hot_level, nullptr);
    if (finger.level != id) return { false, value, 0 };
    finger.level_upright = upright;
    finger.level_rect = r;
    return { true, finger.level_now, finger.level_past };
}

/* ---- the state of things ---- */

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
static bool panel_closing;
bool keep_moving, page_dark;
/* The lock screen. */
static bool locked = true, asking;
static Spring opened(0, .62f, .88f), asks(0, .36f, 1), shakes(0, .3f, .18f), holding(0, .2f, 1);
static Vec hold_at;
static char typed_code[8];
static int wrong;
static double wait_until;
static float panel_from, cards_from;
static int card_held = -1;
static float focus_x, focus_y;
static Rect icon_place[apps];
static Rect tray;
static bool in_dock[apps];
static Palette light_from, light_to;
int light_now = 2;
static bool dark_apps;

int light_for(int c)
{
    if (c != wall_clock) return c;
    int h = tell_time().hour;
    return h >= 5 && h < 9 ? 0 : h >= 9 && h < 17 ? 1 : h >= 17 && h < 21 ? 2 : 3;
}

/* How large everything is: more fits on the screen when a point is smaller. */
static float phone_scale = 3, phone_top, phone_bottom, phone_corner;
static int size_now = -1;
static void arrange();
static void set_size()
{
    static const float sizes[3] = { .75f, .84f, .96f };
    if (size_now == choice.size) return;
    size_now = choice.size;
    float k = sizes[size_now];
    gfx_scale(phone_scale * k);
    touch_scale(phone_scale * k);
    safe_top = fmaxf(24, phone_top / k);
    safe_bottom = phone_bottom / k;
    corner = phone_corner / k;
    nav_top = H - (safe_bottom > 0 ? safe_bottom * .5f + 20 : 24) - 26;
    arrange();
    for (auto &w : windows) if (w.shown) { if (mode == in_app && &w == &windows[front]) { w.snap({ 0, 0, W, H }); w.origin = icon_place[front]; } else w.shown = false; }
    finger.button = finger.level = 0;
    finger.scroll = nullptr;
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
    set_size();
    follow_choices();
    save_choices();
    set_device("awake", choice.awake ? "1" : "0");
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

static void close_panel() { if (panel.target != 0) panel.aim(0, .36f * pace, 1); }

static void bring_forward(int app)
{
    int i = place_in_order(app);
    if (i < 0) i = norder++;
    for (; i > 0; i--) order[i] = order[i - 1];
    order[0] = app;
}

void open_app(int app, const Rect *tile)
{
    if (locked) return;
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
    if (::app[app].closed) ::app[app].closed();
    scroll_cards.aim(fmaxf(0, fminf(scroll_cards.target, (float)norder - 1)));
    buzz("soft");
    if (norder) aim_all(); else go_home();
}

static void go_back()
{
    if (panel.target > .5f) { close_panel(); return; }
    if (keyboard_hide()) return;
    if (mode == in_app && app[front].back && app[front].back()) return;
    go_home();
}

void lock_now()
{
    keyboard_hide();
    close_panel();
    if (locked) return;
    if (mode != at_home) { mode = at_home; settle_cards(); for (auto &w : windows) if (w.shown) { w.shown = w.gone = false; w.from_icon = false; } away.snap(0); overview.snap(0); }
    locked = true;
    asking = false;
    typed_code[0] = 0;
    hold_at = { W / 2, H * .6f };
    opened.aim(0, .5f * pace, 1);
    asks.aim(0);
}

static void unlock()
{
    locked = asking = false;
    typed_code[0] = 0;
    wrong = 0;
    opened.aim(1, .70f * pace, .86f);
    asks.aim(0, .3f, 1);
    buzz("soft");
    burst(hold_at, 14, 240);
}

/* ---- fingers ---- */

static Spring back_pull(0, .28f, .80f), back_y(0, .2f, 1, .05f);
static bool back_ready;
static bool in_back_zone(float x, float y) { return !locked && mode == in_app && panel.target < .5f && x < 22 && y > safe_top + 60 && y < nav_top - 10; }
/* Only the right end of the status bar. */
static bool in_panel_zone(float x, float y) { return !locked && y < safe_top + 10 && x > W * .58f; }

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
            finger.kind = hit->kind;
            finger.trail = 0;
            if (hit->kind == hot_level) { finger.level = hit->id; finger.level_now = -1; burst(press_at, 3, 60); }
            else if (hit->kind != hot_wall) { take_hold(hit->id); if (hit->kind == hot_glass) burst(press_at, 4, 62); }
        }
        card_held = -1;
    }
    float dx = touch.x - finger.x, dy = touch.y - finger.y;
    if (touch.down && (finger.button || finger.level)) {
        /* Sparks follow a finger that pulls at glass. */
        float mx = touch.x - press_at.x, my = touch.y - press_at.y;
        if (finger.level || finger.kind == hot_glass) for (finger.trail += hypotf(mx, my); finger.trail > 17; finger.trail -= 17) burst({ touch.x, touch.y }, 1, 18, { touch.vx, touch.vy });
        press_at = { touch.x, touch.y };
    }
    if (finger.doing == finger.undecided && (touch.down || touch.ended) && (fabsf(dx) > 9 || fabsf(dy) > 9)) {      /* a flick can be over by now */
        bool panel_open = panel.target > .5f, up = fabsf(dy) > fabsf(dx);
        if (finger.level) finger.doing = finger.pulling;
        else if (panel_open || in_panel_zone(finger.x, finger.y)) {
            finger.doing = finger.paneling;
            panel_closing = panel_open;
            if (!panel_open) { buzz("light"); keyboard_hide(); }
            panel_from = panel.value;
        } else if (mode == in_overview && finger.y < nav_top) {
            finger.doing = finger.carding;
            cards_from = scroll_cards.value;
            if (up) for (int i = 0; i < norder; i++) {
                Rect r = windows[order[i]].rect();
                r.x += scroll_cards.value * card_step();
                if (r.has(finger.x, finger.y)) card_held = order[i];
            }
        } else if (in_back_zone(finger.x, finger.y) && dx > 0 && !up) { finger.doing = finger.backing; back_ready = false; back_y.snap(finger.y); }
        else if (finger.button && finger.kind == hot_key) finger.doing = finger.sliding;
        else if (finger.scroll && up) finger.doing = finger.scrolling;
        else if (finger.button && finger.kind == hot_glass) finger.doing = finger.stretching;
        else if (finger.button) finger.doing = finger.nothing;
        if (finger.doing != finger.undecided) {
            if (!touch.ended && finger.doing != finger.stretching) {
                finger.x = touch.x;
                finger.y = touch.y;
                dx = dy = 0;
            }
            if (finger.button && finger.doing != finger.stretching && finger.doing != finger.sliding) let_go();
        }
    }
    if (touch.down || touch.ended) switch (finger.doing) {
    case decltype(finger)::stretching:
        if (Press *s = press_of(finger.button, false)) {
            float far = hypotf(dx, dy), k = far > .1f ? rubber(far, 54) / far : 0;
            s->x.aim(dx * k, .10f, 1);
            s->y.aim(dy * k, .10f, 1);
            if (far > 90 && touch.ended) let_go();        /* pulled that far, it does nothing */
        }
        break;
    case decltype(finger)::backing: {
        float k = clamp01(dx / 96);
        back_pull.aim(touch.ended ? 0 : k, touch.ended ? .30f : .08f, touch.ended ? .75f : 1);
        back_y.aim(touch.y, .16f, 1);
        bool enough = dx > 58;
        if (enough != back_ready && !touch.ended) { back_ready = enough; buzz("light"); }
        if (touch.ended && (back_ready || touch.vx > 500) && dx > 20) go_back();
        break;
    }
    case decltype(finger)::sliding:
        for (int i = nhots[last]; i--;) if (hots[last][i].kind == hot_key && hots[last][i].r.has(touch.x, touch.y)) { if (hots[last][i].id != finger.button) { let_go(); take_hold(hots[last][i].id); } break; }
        break;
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
        float along = panel_closing ? fminf(0, fabsf(dy) > fabsf(dx) ? dy / (H * .36f) : -dx / (W * .72f)) : dy / (H * .36f);
        float raw = panel_from + along;
        panel.snap(raw < 0 ? 0 : raw > 1 ? 1 + rubber(raw - 1, .10f) : raw);
        if (touch.ended) {
            float speed = panel_closing ? fabsf(touch.vy) > fabsf(touch.vx) ? touch.vy / (H * .36f) : -touch.vx / (W * .72f) : touch.vy / (H * .36f);
            bool on = panel.value + speed * .18f > (panel_closing ? .72f : .38f);
            panel.aim(on ? 1 : 0, (on ? .46f : .34f) * pace, on ? .68f : 1);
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
            finger.click = finger.button;
            let_go();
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

static Color ink() { return hex(0xffffff); }
void erase_everything();
static Color sun() { return { light.palette.sun[0], light.palette.sun[1], light.palette.sun[2], 1 }; }

static void time_text(char out[16], const Clock &c)
{
    int h = c.is24 ? c.hour : (c.hour + 11) % 12 + 1;
    snprintf(out, 16, c.is24 ? "%02d:%02d" : "%d:%02d", h, c.minute);
}

static const int docked[4] = { app_browser, app_camera, app_gallery, app_notes };
static const int grid[] = { app_settings, app_calculator, app_clock, app_calendar, app_files, app_terminal, app_log };

static void arrange()
{
    float side = W > 500 ? (W - 460) / 2 : 20, cell = (W - 2 * side) / 4, icon = fminf(72, cell - 20), row = icon + 38;
    for (int i = 0; i < (int)(sizeof grid / sizeof *grid); i++) icon_place[grid[i]] = { side + cell * ((float)(i % 4) + .5f) - icon / 2, safe_top + 22 + row * (float)(i / 4), icon, icon };
    /* The dock holds its icons closely: as much glass around them as between them, or a little less. */
    float in = 11, between = 16, wide = icon * 4 + between * 3 + in * 2;
    tray = { (W - wide) / 2, nav_top - 12 - icon - in * 2, wide, icon + in * 2 };
    for (int i = 0; i < 4; i++) { icon_place[docked[i]] = { tray.x + in + (icon + between) * (float)i, tray.y + in, icon, icon }; in_dock[docked[i]] = true; }
}

/* Where something on the home screen is while an app is in front: a little smaller, and pushed aside by the app that grew there. */
static State home_place(Rect r, float k)
{
    float s = (1 - .13f * away.value) * k, cx = W / 2, cy = H * .615f, a = 1 - .13f * away.value;
    float mx = cx + (r.mx() - cx) * a + (r.mx() - focus_x) * .10f * away.value, my = cy + (r.my() - cy) * a + (r.my() - focus_y) * .10f * away.value;
    /* As the lock screen opens, things come in from around the finger that opened it. */
    float far = hypotf(r.mx() - hold_at.x, r.my() - hold_at.y), t = opened.value * 1.55f - .55f * far / H, late = fmaxf(0, 1 - t);
    if (opened.moving() || opened.value < 1) {
        s *= 1 - .45f * fminf(1, late) + fmaxf(0, fminf(.12f, t - 1)) * .5f;
        mx += (r.mx() - hold_at.x) * .22f * fminf(1, late);
        my += (r.my() - hold_at.y) * .22f * fminf(1, late);
        State was = enter(mx - r.w * s / 2, my - r.h * s / 2, s);
        now.alpha *= smooth(t, .15f, .75f);
        return was;
    }
    return enter(mx - r.w * s / 2, my - r.h * s / 2, s);
}

static void draw_home(float seen)
{
    if (seen < .004f) return;
    State was = now;
    now.alpha *= seen;
    now.live = !locked && mode == at_home && panel.value < .05f && seen > .9f;
    hot(1, { 0, 0, W, H }, hot_wall);
    State here = now;
    home_place(tray, 1);
    Glass g;
    g.radius = choice.effects ? 36 : tray.h / 2;        /* plain glass: round, like what stands in it */
    glass({ 0, 0, tray.w, tray.h }, g);
    now = here;
    for (int a = 0; a < apps; a++) {
        Rect r = icon_place[a];
        uint32_t id = 20 + (uint32_t)a;
        bool out = windows[a].shown && windows[a].from_icon && !windows[a].gone;
        home_place(r, 1);
        if (!out) {
            Rect q = glass_button(id, { 0, 0, r.w, r.h }, r.w / 2, app[a].color, false);
            icon_draw(a, { q.mx(), q.my() }, fminf(q.w, q.h), 1);
        }
        if (!in_dock[a]) {
            glow({ r.w / 2, r.h + 18 }, 44, hex(0, .10f));
            text(Medium, 12, r.w / 2, r.h + 21, hex(0xffffff), app[a].name, Center);
        }
        if (clicked(id)) open_app(a);
        now = here;
    }
    now = was;
}

/* ---- the lock screen ---- */

static uint64_t scramble(uint64_t h) { h ^= h >> 30; h *= 0xbf58476d1ce4e5b9u; h ^= h >> 27; h *= 0x94d049bb133111ebu; return h ^ h >> 31; }
static uint64_t code_hash(uint64_t salt, const char *code)
{
    uint64_t h = scramble(salt);
    for (int i = 0; i < 20000; i++) for (const char *p = code; *p; p++) h = scramble(h + (uint8_t)*p + salt);
    return h;
}
bool pass_right(const char *code)
{
    unsigned long long salt = 0, h = 0;
    return sscanf(choice.pass, "%llx-%llx", &salt, &h) == 2 && code_hash(salt, code) == h;
}
void pass_set(const char *code)
{
    if (!code) choice.pass[0] = 0;
    else {
        timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        unsigned long long salt = scramble((uint64_t)t.tv_nsec * 1000003u + (uint64_t)t.tv_sec) >> 8;
        snprintf(choice.pass, sizeof choice.pass, "%llx-%llx", salt, (unsigned long long)code_hash(salt, code));
    }
    save_choices();
}

int pass_pad(uint32_t id, float top, const char *title, const char *more, int filled, float shake, const char *word, bool over_app)
{
    Color c = over_app ? theme.text : hex(0xffffff);
    int hit = -1;
    float key = fminf(78, (H - top - 250) / 4), gap = fminf(24, key * .30f), wide = key * 3 + gap * 2, x = (W - wide) / 2, y = top + 104;
    text(Bold, 20, W / 2, top + 20, c, title, Center);
    if (more) text(Regular, 14, W / 2, top + 42, with(c, .75f), more, Center);
    for (int i = 0; i < 6; i++) {
        float cx = W / 2 + 27 * ((float)i - 2.5f) + shake, r = 6.5f;
        if (i < filled) { box({ cx - r, top + 60, 2 * r, 2 * r }, r, c); glow({ cx, top + 60 + r }, 20, with(c, .22f)); } else ring({ cx - r, top + 60, 2 * r, 2 * r }, r, 1.4f, with(c, .75f));
    }
    if (over_app) behind({ x - 30, y - 30, wide + 60, key * 4 + gap * 3 + 60 });
    for (int i = 0; i < 12; i++) {
        Rect r = { x + (key + gap) * (float)(i % 3), y + (key + gap * .72f) * (float)(i / 3), key, key };
        uint32_t k = id + (uint32_t)i;
        if (i == 9 || i == 11) {
            float p = clamp01(pressed(k));
            if (i == 9) { if (!word) continue; text(Medium, 16, r.mx(), r.my() + 6, with(c, 1 - .4f * p), word, Center); } else symbol(sym_erase, { r.mx(), r.my() }, 27, with(c, filled ? 1 - .4f * p : .4f));
            if (button(k, r)) hit = i == 9 ? 11 : 10;
            continue;
        }
        Rect q = glass_button(k, r, key / 2, over_app ? theme.dark ? hex(0x3a4048, .42f) : hex(0xffffff, .55f) : hex(0xffffff, .10f), over_app);
        char t[2] = { (char)('0' + (i == 10 ? 0 : i + 1)), 0 };
        text(Large, 34, q.mx(), q.my() + 12, c, t, Center);
        if (clicked(k)) { hit = t[0] - '0'; buzz("light"); }
    }
    return hit;
}

static void draw_lock(float seen)
{
    float o = opened.value;
    if (o > .999f && !opened.moving()) return;
    State was = now;
    float gone = smooth(o, 0, .42f), ask = clamp01(asks.value);
    bool live = locked && panel.value < .05f && seen > .8f;
    now.live = live && !asking;
    hot(300, { 0, 0, W, H }, hot_glass);
    /* The glass that gathers under a finger that holds; it opens and runs over the whole screen. */
    double h = held(300);
    if (h > 0) hold_at = { press_at.x, press_at.y };
    holding.aim(h > .06 ? 1 : 0, h > .06 ? .50f : .30f, h > .06 ? 1 : .8f);
    holding.step(dt);
    float k = clamp01(holding.value), out = clamp01(o);
    if (k > .01f || (out > .001f && !locked)) {
        float r = lerp(26 + 50 * k, hypotf(W, H) * 1.05f, !locked ? out * out * (3 - 2 * out) : 0);
        Glass g;
        g.radius = r;
        g.frost = 0;
        g.strength = (1.2f + .6f * k) * (1 - .5f * out);
        g.opacity = !locked ? 1 - smooth(out, .45f, .95f) : smooth(k, 0, .25f);
        g.glow = .5f * k * (1 - out);
        glow({ hold_at.x, hold_at.y + 6 }, r * 1.7f, with(sun(), .15f * k * (1 - out)));
        glass({ hold_at.x - r, hold_at.y - r, 2 * r, 2 * r }, g);
        if (locked) { arc(hold_at, r + 8, 2.6f, 0, 1, hex(0xffffff, .16f * k)); arc(hold_at, r + 8, 2.6f, 0, clamp01((float)h / .52f), hex(0xffffff, k)); }
        static double sprinkled;
        if (locked && h > .06 && clock_now > sprinkled) { sprinkled = clock_now + .09; burst(hold_at, 1, 40 + 80 * k); }
    }
    if (h > .52 && locked && !asking) {
        finger.button = 0;
        if (Press *p = press_of(300, false)) p->at.aim(0, .3f, 1);
        holding.aim(0);
        if (choice.pass[0]) { asking = true; typed_code[0] = 0; asks.aim(1, .42f, .9f); buzz("soft"); burst(hold_at, 8, 150); } else unlock();
    }
    asks.step(dt);
    /* The clock is made of glass. */
    now.alpha *= seen * (1 - gone) * (1 - ask);
    if (now.alpha > .004f) {
        Clock c = tell_time();
        char t[48];
        float size = fminf(W * .315f, 138), rise = -46 * gone - 30 * ask, top = safe_top + 26;
        date_words(t, sizeof t, c);
        text(Medium, 19, W / 2, top + rise + 12, hex(0xffffff, .94f), t, Center);
        time_text(t, c);
        glass_text(size, W / 2, top + rise + 28 + size * .76f, t, 1, 1);
        float y = H - safe_bottom - 74;
        for (int n = 0; n < 2; n++) {
            uint32_t id = 301 + (uint32_t)n;
            bool on = n ? dark_apps : phone.torch;
            Rect q = glass_button(id, { n ? W - 48 - 52 : 48, y, 52, 52 }, 26, with(hex(0xffffff), on ? .92f : .06f), false);
            symbol(n ? sym_moon : sym_torch, { q.mx(), q.my() }, 25, on ? hex(0x101418) : hex(0xffffff));
            if (clicked(id)) { buzz("light"); if (n) { choice.look = dark_apps ? 1 : 2; choices_changed(); } else { phone.torch = !phone.torch; set_device("torch", phone.torch ? "1" : "0"); } }
        }
        symbol(sym_lock, { W / 2, y + 10 }, 19, hex(0xffffff, .92f));
        text(Medium, 14.5f, W / 2, y + 40, hex(0xffffff, .88f), "Hold to open", Center);
    }
    now = was;
    if (ask > .004f) {
        now.alpha *= ask * (1 - gone);
        now.live = live && asking;
        shakes.step(dt);
        double wait = wait_until - clock_now;
        char t[64];
        snprintf(t, sizeof t, "Try again in %d seconds", (int)wait + 1);
        int filled = (int)strlen(typed_code), hit = pass_pad(310, H * .5f - 270 + 40 * (1 - ask), "Enter passcode", wait > 0 ? t : wrong ? "That was not right" : nullptr, filled, shakes.value, "Cancel", false);
        if (hit == 11) { asking = false; asks.aim(0); }
        else if (hit == 10) { if (filled) typed_code[filled - 1] = 0; }
        else if (hit >= 0 && filled < 6 && wait <= 0) {
            typed_code[filled] = (char)('0' + hit);
            typed_code[++filled] = 0;
            if (filled == 6) {
                if (pass_right(typed_code)) { hold_at = { W / 2, H * .55f }; unlock(); }
                else { typed_code[0] = 0; shakes.speed = 900; shakes.value = 1; shakes.target = 0; buzz("soft"); if (++wrong % 5 == 0) wait_until = clock_now + 30; }
            }
        }
        if (wrong >= 5) {
            /* Someone who forgot it can start afresh: the notes go with the passcode. */
            Rect r = { W / 2 - 130, H - safe_bottom - 78, 260, 50 };
            Rect q = glass_button(330, r, 25, hex(0xc62f2f, .55f), false);
            double e = held(330);
            if (e > .1) box({ q.x + 6, q.y + q.h - 8, (q.w - 12) * clamp01((float)e / 3), 3 }, 1.5f, hex(0xffffff));
            text(Bold, 15, q.mx(), q.my() + 5, hex(0xffffff), "Hold to erase and start again", Center);
            text(Regular, 12.5f, W / 2, r.y - 12, hex(0xffffff, .8f), "Deletes the passcode, your notes and learned words", Center);
            if (e > 3) { finger.button = 0; for (int a = 0; a < apps; a++) if (app[a].closed) app[a].closed(); erase_everything(); keyboard_forget(); pass_set(nullptr); unlock(); }
        }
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
        g.tint = mix(app[a].color, theme.page, t);            /* solid all the way: nothing behind an app shows through it */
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
        app[a].draw();
        now = here;
    }
    if (w.from_icon) {
        float k = 1 - smooth(open, .06f, .40f);
        icon_draw(a, { r.mx(), r.my() }, fminf(fminf(r.w, r.h), 190), k);
    }
    float cards = overview.value * (1 - fminf(1, fabsf(w.lift.value) / 160));
    if (cards > .01f) {
        box({ r.x + 6, r.y - 33, 22, 22 }, 11, with(app[a].color, cards));
        icon_draw(a, { r.x + 17, r.y - 22 }, 22, cards);
        text(Bold, 14.5f, r.x + 36, r.y - 17, hex(0xffffff, cards), app[a].name);
    }
    now = was;
    /* Close enough to its icon that the icon can take over: same place, same size, same colour. */
    bool there = w.from_icon && fabsf(r.w - w.origin.w) < .6f && fabsf(r.mx() - w.origin.mx()) < .6f && fabsf(r.my() - w.origin.my()) < .6f && fabsf(w.y.speed) < 40;
    if (w.leaving && !w.gone && (!moving || w.fade.value < .01f || there)) {
        w.shown = false;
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
            Rect q = glass_button(39, r, 21, hex(0xffffff, .06f), false);
            text(Bold, 14.5f, q.mx(), q.my() + 5, ink(), "Close all", Center);
            if (clicked(39)) { buzz("light"); while (norder > 1) { int a = order[norder - 1]; throw_away(a, -900); } if (norder) throw_away(order[0], -900); }
        }
        now = was;
    }
}

/* ---- the control center: over whatever is there, an app or the home screen ---- */

/* Where a piece is while the panel is on its way: the upper ones lead, the rest follow. */
static State panel_place(Rect r)
{
    /* Each piece pops out of the corner in its turn, a little too far, and settles; closing, they go back into it. */
    float p = panel.value, far = clamp01((r.my() / H + (W - r.mx()) / W * .35f) * .95f), late = .55f * far, q = p - late * (1 - fminf(1, p)) * 1.6f, in = fmaxf(0, q), past = fmaxf(0, p - 1);
    float open = in < 1 ? 1 - (1 - in) * (1 - in) : 1, s = lerp(.42f, 1, open) + past * (.7f + .8f * far);
    float mx = lerp(W - 34, r.mx(), lerp(.30f, 1, open)), my = lerp(safe_top - 14, r.my(), lerp(.30f, 1, open)) + past * (r.my() - 60) * .5f;
    State was = enter(mx - r.w * s / 2, my - r.h * s / 2, s);
    now.alpha *= smooth(in, .02f, .45f);
    return was;
}

void notes_new();
void clock_tick();
void clock_page(int page);
static void open_page(int page) { settings_open(page); buzz("light"); open_app(app_settings); }

static void draw_panel()
{
    if (panel.value < .001f) return;
    State was = now;
    float p = clamp01(panel.value);
    keep_moving = true;
    float bright = mode == in_app && !dark_apps && !page_dark ? 1 : 0;       /* over a white page it has to be darker */
    backdrop(lerp(3, 30, p), hex(0x0b0f17, (.34f + .24f * bright) * p), smooth(p, 0, .22f));
    behind({ 0, 0, W, H });                             /* its pieces stand in that blur */
    now.live = panel.target > .5f;
    hot(100, { 0, 0, W, H });                           /* a touch beside the pieces closes it */
    bool close = clicked(100);
    const Color white = hex(0xffffff), smoke = hex(0xdfe6f2, .16f), night = hex(0x10151c);
    float wide = fminf(W - 52, 390), x = (W - wide) / 2, gap = 15, one = (wide - gap * 3) / 4, two = one * 2 + gap, y = safe_top + 34;
    if (W > 600) x = W - wide - 24;
    char t[64];

    /* What connects the phone, and its battery. */
    Rect r = { x, y, two, two };
    State here = panel_place(r);
    Rect q = glass_button(102, { 0, 0, two, two }, 34, smoke, true);
    now.live = false;
    for (int n = 0; n < 2; n++) {
        bool on = n ? phone.battery >= 0 : phone.wifi || phone.cell;
        float d = fminf(46, one * .62f), cy = q.y + q.h * (n ? .73f : .27f), cx = q.x + 16 + d / 2;
        box({ cx - d / 2, cy - d / 2, d, d }, d / 2, on ? n ? phone.battery < 20 && !phone.charging ? hex(0xff9f0a) : hex(0x32c25c) : hex(0x1b7cf2) : hex(0xffffff, .16f));
        symbol(n ? phone.charging ? sym_charging : sym_battery : phone.wifi ? sym_wifi : phone.cell ? sym_cell : sym_nowifi, { cx, cy }, d * .54f, white);
        snprintf(t, sizeof t, "%d%%", phone.battery);
        float tx = cx + d / 2 + 11, room = q.x + q.w - tx - 10;
        text_in(Bold, 15, tx, cy - 2, room, white, n ? "Battery" : phone.wifi ? "Wi-Fi" : phone.cell ? "Cellular" : "Offline");
        text_in(Regular, 13, tx, cy + 15, room, hex(0xffffff, .70f), n ? phone.battery < 0 ? "Unknown" : t : on ? "Connected" : "No network");
    }
    now.live = panel.target > .5f;
    if (clicked(102)) { close = false; open_page(press_at.y > y + two / 2 ? 5 : 1); }
    now = here;

    /* Two levels that are pulled up and down. Pulled past the end, the glass gives. */
    static Spring give[2] = { Spring(0, .4f, .45f, .05f), Spring(0, .4f, .45f, .05f) }, shown[2] = { Spring(-1, .2f, 1), Spring(-1, .2f, 1) }, touched[2] = { Spring(0, .3f, .7f), Spring(0, .3f, .7f) };
    for (int n = 0; n < 2; n++) {
        r = { x + two + gap + (one + gap) * (float)n, y, one, two };
        float &v = n ? phone.volume : phone.brightness;
        if (shown[n].value < 0) shown[n].snap(v);
        here = panel_place(r);
        Pull u = level(104 + (uint32_t)n, { 0, 0, r.w, r.h }, v, true);
        if (u.held) { if (fabsf(u.value - v) > .002f) { v = u.value; set_level(n ? "volume" : "brightness", v); } give[n].aim(u.past, .10f, 1); shown[n].aim(v, .08f, 1); }
        else { give[n].aim(0, .42f, .40f); shown[n].aim(v, .2f, 1); }
        touched[n].aim(u.held ? 1 : 0);
        give[n].step(dt); shown[n].step(dt); touched[n].step(dt);
        float g0 = give[n].value, m = touched[n].value, thin = fminf(fabsf(g0) * .30f, 9) - 5 * m;
        Rect in = { thin / 2, (g0 > 0 ? -g0 * 1.2f : -g0 * .2f) - 3 * m, r.w - thin, r.h + fabsf(g0) + 6 * m };
        float round = 30, full = in.h * clamp01(shown[n].value);
        glow({ in.x + in.w / 2, in.y + in.h - full }, 90, with(sun(), .16f * clamp01(m)));
        Lens g;
        g.radius = round;
        g.tint = smoke;
        g.glow = .20f * clamp01(m);
        g.shadow = .45f;
        lens(in, g);
        Rect clip = now.clip;
        float clip_radius = now.clip_radius;
        now.clip = { now.ox + in.x * now.s, now.oy + in.y * now.s, in.w * now.s, in.h * now.s };
        now.clip_radius = round * now.s;
        box({ in.x, in.y + in.h - full, in.w, full }, 0, hex(0xffffff, .94f));
        if (m > .01f && full > 2) glow({ in.x + in.w / 2, in.y + in.h - full }, 46, with(mix(sun(), white, .3f), .35f * clamp01(m)));
        now.clip = clip;
        now.clip_radius = clip_radius;
        if (m > .02f) { snprintf(t, sizeof t, "%d", (int)(v * 100 + .5f)); text(Bold, 14, in.x + in.w / 2, in.y + 26, with(mix(white, night, smooth(shown[n].value, .78f, .90f)), clamp01(m)), t, Center); }
        symbol(n ? sym_sound : sym_sun, { in.x + in.w / 2, in.y + in.h - 31 }, 25 * (1 + .12f * m) * (.92f + .12f * shown[n].value), mix(white, night, smooth(shown[n].value, .10f, .22f)));
        now = here;
    }
    y += two + gap;

    /* Round pieces: four that switch something, four that go somewhere. */
    static Spring lit[4] = { Spring(0, .42f, .78f), Spring(0, .42f, .78f), Spring(0, .42f, .78f), Spring(0, .42f, .78f) };
    static const Symbol signs[8] = { sym_torch, sym_moon, sym_cup, sym_drop, sym_lock, sym_compose, sym_clock, sym_gear };
    static const char *const words[8] = { "Flashlight", "Dark mode", "Stay awake", "Light effects", "Lock", "New note", "Timer", "Settings" };
    static const Color lamps[4] = { hex(0xffffff), hex(0xffffff), hex(0xffd76a), hex(0xbfe3ff) };
    const bool on[4] = { phone.torch, dark_apps, choice.awake, choice.effects };
    for (int n = 0; n < 8; n++) {
        uint32_t id = 110 + (uint32_t)n;
        r = { x + (one + gap) * (float)(n % 4), y + (one + 34) * (float)(n / 4), one, one };
        here = panel_place(r);
        float l = 0;
        if (n < 4) { lit[n].aim(on[n]); lit[n].step(dt); l = clamp01(lit[n].value); }
        if (l > .01f) glow({ one / 2, one / 2 + 3 }, one * .95f, with(lamps[n], .12f * l));      /* a lamp that is on lights what is around it */
        q = glass_button(id, { 0, 0, one, one }, one / 2, smoke, true);
        if (l > .004f) {                                /* the light spreads from the middle until it fills the glass */
            float d = fminf(q.w, q.h) * clamp01(l * 1.02f);
            box({ q.mx() - d / 2, q.my() - d / 2, d, d }, d / 2, with(lamps[n & 3], .94f * smooth(l, 0, .3f)));
            shine(id, q, one / 2, hex(0xffffff));
        }
        float hop = n < 4 ? 1 + fminf(.22f, fabsf(lit[n].speed) * .035f) : 1;
        symbol(signs[n], { q.mx(), q.my() }, 26 * hop, mix(white, night, smooth(l, .25f, .6f)));
        text(Medium, 11.5f, one / 2, one + 17, hex(0xffffff, .86f), words[n], Center);
        if (clicked(id)) {
            buzz("light");
            if (n == 0) { phone.torch = !phone.torch; set_device("torch", phone.torch ? "1" : "0"); }
            if (n == 1) choice.look = dark_apps ? 1 : 2;
            if (n == 2) choice.awake = !choice.awake;
            if (n == 3) choice.effects = !choice.effects;
            if (n < 4) choices_changed();
            if (n == 4) lock_now();
            if (n == 5) { notes_new(); open_app(app_notes); }
            if (n == 6) { clock_page(2); open_app(app_clock); }
            if (n == 7) open_page(0);
        }
        now = here;
    }
    now = was;
    if (close) close_panel();
}

/* A drop of glass that is pulled out of the edge, with an arrow in it. */
static void draw_back()
{
    float k = back_pull.value;
    if (k < .01f) return;
    float w = 16 + 40 * k, h = 78 - 30 * clamp01(k), x = -26 + 40 * k, y = back_y.value;
    behind({ 0, y - 90, 130, 180 });
    Lens g;
    g.radius = fminf(w, h) / 2;
    g.tint = back_ready ? with(theme.accent, .85f) : control(20, 0).tint;
    g.shadow = .6f;
    lens({ x, y - h / 2, w, h }, g);
    symbol(sym_back, { x + w / 2 - 1, y }, 15 + 8 * clamp01(k), with(back_ready ? hex(0xffffff) : theme.text, smooth(k, .25f, .7f)));
}

/* ---- the bars ---- */

static void draw_bars(float seen)
{
    /* Dark on a light app, white on everything else. */
    float dark = 0;
    if (mode == in_app && !dark_apps && !page_dark && windows[front].shown) {
        Window &w = windows[front];
        dark = (w.from_icon ? smooth((w.w.value - w.origin.w) / fmaxf(W - w.origin.w, 1), .6f, .95f) : 1) * (1 - overview.value);
    }
    dark *= 1 - smooth(panel.value, .1f, .6f);
    Color c = mix(hex(0xffffff), hex(0x14181e), dark);
    State was = now;
    now.alpha *= seen;
    now.live = seen > .5f && !locked;
    char t[24];
    float y = safe_top > 50 ? safe_top * .60f : safe_top * .5f, side = W > 360 ? 34 : 18, x = W - side + 4;
    time_text(t, tell_time());
    text(Bold, 16, side, y + 5.5f, with(c, smooth(opened.value, .4f, .9f)), t);
    /* The battery, filled as far as it is. */
    ring({ x - 27, y - 6.5f, 25, 13 }, 4.2f, 1.2f, with(c, .55f));
    box({ x - 1, y - 2, 1.8f, 4 }, .9f, with(c, .55f));
    if (phone.battery >= 0) box({ x - 25, y - 4.5f, fmaxf(3, 21 * (float)phone.battery / 100), 9 }, 2.4f, phone.charging ? hex(0x34c759) : c);
    x -= 32;
    if (phone.battery >= 0) { snprintf(t, sizeof t, "%d", phone.battery); x -= text(Bold, 12.5f, x, y + 4.5f, c, t, Right) + 5; }
    symbol(phone.wifi ? sym_wifi : phone.cell ? sym_cell : sym_nowifi, { x - 9, y }, 18, c);

    now.alpha *= smooth(opened.value, .3f, .8f) * (1 - smooth(panel.value, .2f, .8f) * .35f);
    static const Symbol keys[3] = { sym_back, sym_home, sym_recents };
    float wide = fminf(W, 440), w = wide / 3, left = (W - wide) / 2;
    for (int n = 0; n < 3; n++) {
        uint32_t id = 200 + (uint32_t)n;
        float k = pressed(id), cx = left + w * ((float)(choice.back_right ? 2 - n : n) + .5f), cy = nav_top + 26;
        if (k > .01f) glow({ cx, cy }, 26 + 18 * clamp01(k), with(mix(c, sun(), dark < .5f ? .6f : 0), .26f * clamp01(k)));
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

/* A round window in the dark, with the wallpaper behind it. Its rim fills as OpenHarmony's services start; then it opens onto the lock screen. */
static bool draw_boot()
{
    float t = (float)(clock_now - boot_began);
    if (!boot_done) {
        progress.aim(fminf(1, (float)nservices / 40));
        if ((t > 3.4f && nservices >= 30) || t > 9) { boot_done = clock_now; progress.aim(1, .3f, 1); hole.aim(1); }
    }
    progress.step(dt);
    hole.step(dt);
    float o = hole.value, cx = W / 2, cy = lerp(H * .40f, H * .5f, o), r = lerp(82, hypotf(W, H) * .56f, o * o * (3 - 2 * o)), in = smooth(t, .15f, 1.1f);
    light.swell = 1 + .9f * (1 - smooth(t, .3f, 3.4f));
    State was = now;
    now.alpha *= in;
    Glass g;
    g.radius = r;
    g.frost = 0;
    g.strength = lerp(1.1f, 0, smooth(o, 0, .7f));
    g.shift = { 0, lerp(H * .10f, 0, o) };
    glow({ cx, cy + 8 }, r * 2.1f, with(Color{ light.palette.low[0], light.palette.low[1], light.palette.low[2], 1 }, .26f * (1 - o)));
    glass({ cx - r, cy - r, 2 * r, 2 * r }, g);
    now = was;
    float k = 1 - smooth(o, 0, .35f);
    if (k > .004f) {
        now.alpha *= k;
        Color white = hex(0xffffff);
        arc({ cx, cy }, r + 12, 2, 0, 1, with(white, .12f * in));
        arc({ cx, cy }, r + 12, 2, 0, progress.value, with(white, in));
        /* The wheel draws itself: the ring first, then the spokes, one after the other, while it turns into place. */
        float spin = (1 - smooth(t, .2f, 2.2f)) * -.42f + o * .25f, size = r / 82, all = smooth(t, .3f, 1.2f);
        arc({ cx, cy }, 30 * size, 3.6f * size, spin, all, white);
        arc({ cx, cy }, 8.5f * size, 3.6f * size, spin, all, white);
        for (int i = 0; i < 8; i++) {
            float g1 = smooth(t, .7f + .09f * (float)i, 1.25f + .09f * (float)i), a = ((float)i / 8 + spin) * 6.2831853f, from = 10 * size, to = lerp(10, 47, g1) * size;
            if (g1 > .001f) line({ cx + from * sinf(a), cy - from * cosf(a) }, { cx + to * sinf(a), cy - to * cosf(a) }, 3.6f * size, white);
        }
        const char *name = "Harbor OS";                 /* letter by letter */
        float size2 = 33, x = cx - width(Bold, size2, name) / 2;
        for (int i = 0; name[i]; i++) {
            char one[2] = { name[i], 0 };
            float a = smooth(t, 1.35f + .06f * (float)i, 1.85f + .06f * (float)i);
            text(Bold, size2, x, H * .40f + 164 + 10 * (1 - a), with(white, a), one);
            x += width(Bold, size2, one);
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
void terminal_run(const char *);
void clock_tick();

int main()
{
    /* It can be started before the phone's screen is known. */
    char t[200] = "";
    int w = 0, h = 0;
    float scale = 3;
    for (int i = 0; i < 100; i++) {
        if (device("screen", t, sizeof t) && sscanf(t, "%d %d %f %f %f %f", &w, &h, &scale, &phone_top, &phone_bottom, &phone_corner) == 6 && w > 0) break;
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
    if (!gfx_open(w, h, scale, PLACES "/system/etc/harbor/letters")) { say("could not get ready to draw"); return 1; }
    phone_scale = scale;
    if (char *order = whole_file(PLACES "/system/etc/harbor/emoji", nullptr, 8192)) {
        Pixels p = read_picture_file(PLACES "/system/etc/harbor/emoji.png", 4096);
        if (!p.data || !load_emoji(order, p.data, p.w, p.h)) say("the emoji could not be read");
        free(p.data);
        free(order);
    }
    if (Pixels p = read_picture_file(HOMES "wallpaper.jpg", 2048); p.data) { photo_wallpaper(image_make(p.data, p.w, p.h)); free(p.data); }
    touch_open(scale);
    load_choices();
    set_size();
    look_at_phone();
    find_services();
    light_now = light_for(choice.light);
    light_from = light_to = palettes[light_now];
    light.photo = light_now == wall_photo;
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
        if (clock_now - last > 4 && !booting && choice.pass[0]) lock_now();       /* Harbor was left: iOS had paused it */
        dt = (float)fmin(clock_now - last, .05);
        last = clock_now;
        if (clock_now - slow > 2) { slow = clock_now; look_at_phone(); follow_choices(); }
        if (clock_now - medium > (booting ? .2 : 2)) { medium = clock_now; find_services(); }
        demo();
        clock_tick();

        bool busy = touch.down || touch.ended || booting || keep_moving;
        keep_moving = false;
        if (touch.began) for (auto &p : presses) if (p.id && !p.at.moving() && p.at.value == 0 && !p.x.moving() && !p.y.moving()) p.id = 0;
        touch_step();
        if (finger.level && finger.level_now < 0) {     /* a level starts from what it is */
            float v = finger.level == 104 || finger.level == 0x1000u + 36 * 16 ? phone.brightness : phone.volume;
            finger.level_from = finger.level_now = v;
        }
        Spring *const all[] = { &away, &overview, &scroll_cards, &panel, &turn, &opened, &back_pull, &back_y };
        for (Spring *q : all) busy |= q->step(dt);
        busy |= asks.moving() || shakes.moving() || holding.moving();
        for (auto &v : windows) if (v.shown) busy |= v.step();
        for (auto &p : presses) if (p.id) { busy |= p.at.step(dt); busy |= p.x.step(dt); busy |= p.y.step(dt); }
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
        light.sea = false;
        light.swell = 1 - opened.value;
        light.photo += ((light_now == wall_photo) - light.photo) * fminf(1, dt * 5);
        if (locked || opened.value < 1) light.mist = fmaxf(light.mist, .92f * clamp01(asks.value));

        nhots[drawing] = 0;
        page_dark = false;
        if (!(mode == in_app && front == app_camera) && !(windows[app_camera].shown && windows[app_camera].from_icon && windows[app_camera].w.value > W * .6f)) app[app_camera].closed();
        gfx_begin();
        float shown = booting ? smooth(hole.value, .45f, 1) : 1;
        if (booting) booting = draw_boot();
        else if (!covered) scene(1);
        covered = false;
        if (shown > .01f) {
            if (opened.value > .004f) {
                draw_home(1 - smooth(away.value, 0, .62f));
                draw_windows();
            }
            draw_lock(shown);
            State was = now;
            now.live = !locked && panel.value < .05f;
            busy |= keyboard_draw();
            now = was;
            draw_back();
            draw_panel();
            draw_bars(shown);
            on_light = mode == in_app && !dark_apps && !page_dark && away.value > .7f && panel.value < .4f;
            now.live = false;
            keep_moving |= sparks_draw();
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
    if (at(0, .3f)) nservices = nservices > 30 ? nservices : 30;
    if (!strcmp(what, "boot") || !strcmp(what, "lock")) return;
    if (!strcmp(what, "code")) { if (at(1, 5)) { asking = true; asks.aim(1); snprintf(typed_code, 8, "12"); } return; }
    if (at(1, 5.0f)) { hold_at = { W * .6f, H * .7f }; unlock(); }
    if (!strcmp(what, "home")) return;
    if (!strcmp(what, "tour")) {
        if (at(2, 6.4f)) open_app(app_browser);
        if (at(3, 9.4f)) go_home();
        if (at(4, 10.6f)) open_app(app_gallery);
        if (at(5, 12.0f)) panel.aim(1, .42f, .80f);
        if (at(6, 13.6f)) close_panel();
        if (at(7, 14.4f)) open_app(app_calculator);
        if (at(8, 15.8f)) toggle_overview();
        if (at(9, 17.2f)) go_home();
        return;
    }
    if (!strncmp(what, "panel", 5)) { if (at(2, 6)) { if (what[5]) open_app(atoi(what + 5) % apps); } if (at(3, 7)) panel.aim(1, .46f, .68f); return; }
    if (!strncmp(what, "web ", 4)) { if (at(2, 6.2f)) open_app(app_browser); if (at(3, 7)) browser_open(what + 4); return; }
    if (!strncmp(what, "run ", 4)) { if (at(2, 6.2f)) open_app(app_terminal); if (at(3, 7)) terminal_run(what + 4); return; }
    if (at(2, 6.2f)) {
        if (!strncmp(what, "page", 4)) { settings_open(atoi(what + 4)); open_app(app_settings); }
        else if (!strncmp(what, "app", 3)) open_app(atoi(what + 3) % apps);
        else open_app(app_settings);
        if (!strcmp(what, "overview")) toggle_overview();
    }
}
