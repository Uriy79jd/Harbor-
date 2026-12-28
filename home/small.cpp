/* Calculator, Clock and Calendar. */
#include "apps.h"
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static void ground(uint32_t id) { box({ 0, 0, W, H }, 0, theme.page); hot(id, { 0, 0, W, H }, hot_wall); }

/* ---- Calculator ---- */

static struct { char op[24]; double n[24]; int count; char entry[32]; char said[160]; bool fresh, wrong; } sum = { {}, {}, 0, "0", "", true, false };

static void number(char *out, size_t cap, double v)
{
    char t[40];
    if (v != v || v > 1e300 || v < -1e300) { snprintf(out, cap, "Not a number"); return; }
    double a = fabs(v);
    if (a != 0 && (a >= 1e13 || a < 1e-7)) { snprintf(out, cap, "%.7g", v); return; }
    snprintf(t, sizeof t, "%.*f", a >= 1e9 ? 3 : a >= 1e5 ? 6 : 9, v);
    if (strchr(t, '.')) { size_t n = strlen(t); while (t[n - 1] == '0') t[--n] = 0; if (t[n - 1] == '.') t[--n] = 0; }
    if (!strcmp(t, "-0")) strcpy(t, "0");
    snprintf(out, cap, "%s", t);
}

static void grouped(char *out, const char *s)
{
    if (strpbrk(s, "eN")) { strcpy(out, s); return; }
    const char *p = s;
    if (*p == '-') { memcpy(out, "\u2212", 3); out += 3; p++; }
    int whole = (int)strcspn(p, ".");
    for (int i = 0; i < whole; i++) { *out++ = p[i]; if ((whole - i - 1) % 3 == 0 && i < whole - 1) *out++ = ','; }
    strcpy(out, p + whole);
}

static double total()
{
    double n[25];
    char op[24];
    int k = 0;
    n[0] = sum.n[0];
    for (int i = 0; i < sum.count; i++) {
        double b = sum.n[i + 1];
        if (sum.op[i] == '*') n[k] *= b; else if (sum.op[i] == '/') n[k] = b == 0 ? (double)NAN : n[k] / b; else { op[k] = sum.op[i]; n[++k] = b; }
    }
    double r = n[0];
    for (int i = 0; i < k; i++) r = op[i] == '+' ? r + n[i + 1] : r - n[i + 1];
    return r;
}

static void say_sum(bool all)
{
    char t[48], g[64];
    sum.said[0] = 0;
    for (int i = 0; i < sum.count + (all ? 1 : 0); i++) {
        number(t, sizeof t, sum.n[i]);
        grouped(g, t);
        size_t n = strlen(sum.said);
        const char *o = i < sum.count ? sum.op[i] == '*' ? " \u00d7 " : sum.op[i] == '/' ? " \u00f7 " : sum.op[i] == '-' ? " \u2212 " : " + " : "";
        snprintf(sum.said + n, sizeof sum.said - n, "%s%s", g, o);
    }
}

static void press(char c)
{
    size_t n = strlen(sum.entry);
    if (sum.wrong && c != 'C') return;
    if ((c >= '0' && c <= '9') || c == '.') {
        if (sum.fresh) { strcpy(sum.entry, "0"); n = 1; sum.fresh = false; if (!sum.count) sum.said[0] = 0; }
        if (n > 14 || (c == '.' && strchr(sum.entry, '.'))) return;
        if (!strcmp(sum.entry, "0") && c != '.') n = 0;
        sum.entry[n] = c;
        sum.entry[n + 1] = 0;
    } else if (c == 'C') { sum.count = 0; strcpy(sum.entry, "0"); sum.said[0] = 0; sum.fresh = true; sum.wrong = false; }
    else if (c == '<') { if (sum.fresh || n <= 1 || (n == 2 && sum.entry[0] == '-')) { strcpy(sum.entry, "0"); sum.fresh = true; } else sum.entry[n - 1] = 0; }
    else if (c == '%') { number(sum.entry, sizeof sum.entry, atof(sum.entry) / 100); sum.fresh = false; }
    else if (c == '=') {
        if (!sum.count) return;
        sum.n[sum.count] = atof(sum.entry);
        say_sum(true);
        double r = total();
        sum.wrong = r != r;
        number(sum.entry, sizeof sum.entry, r);
        sum.count = 0;
        sum.fresh = true;
    } else {
        if (sum.fresh && sum.count) { sum.op[sum.count - 1] = c; say_sum(false); return; }
        if (sum.count >= 22) return;
        sum.n[sum.count] = atof(sum.entry);
        sum.op[sum.count++] = c;
        sum.fresh = true;
        say_sum(false);
    }
}

void calculator_draw()
{
    ground(0x4000);
    static const char keys[5][5] = { "C<%/", "789*", "456-", "123+", "0 .=" };
    float wide = fminf(W - 36, 400), gap = 13, one = (wide - gap * 3) / 4, x = (W - wide) / 2, room = nav_top - 14 - safe_top, tall = fminf(one, (room * .70f - gap * 4) / 5), top = nav_top - 14 - tall * 5 - gap * 4;
    char g[80];
    grouped(g, sum.entry);
    float size = 76, w = width(Large, size, g);
    bool words = strpbrk(g, "N") != nullptr;
    if (words) { text(Medium, 30, x + wide - 8, top - 34, theme.text, g, Right); }
    else { if (w > wide - 16) size *= (wide - 16) / w; text(Large, size, x + wide - 8, top - 30, theme.text, g, Right); }
    text_in(Regular, 20, x + wide - 8, top - 112, wide - 16, theme.quiet, sum.said, Right);
    behind({ x - 30, top - 30, wide + 60, nav_top - top + 30 });
    for (int row = 0; row < 5; row++) for (int c = 0; c < 4; c++) {
        char k = keys[row][c];
        if (k == ' ') continue;
        Rect r = { x + (one + gap) * (float)c, top + (tall + gap) * (float)row, k == '0' ? one * 2 + gap : one, tall };
        uint32_t id = 0x4010 + (uint32_t)(row * 4 + c);
        bool act = strchr("/*-+=", k), aid = strchr("C<%", k), chosen = act && sum.fresh && sum.count && sum.op[sum.count - 1] == k;
        Color tint = act ? with(chosen ? mix(theme.accent, hex(0xffffff), .75f) : theme.accent, .93f) : aid ? with(theme.dark ? hex(0x4a515b) : hex(0xcfd6df), .72f) : with(theme.card, theme.dark ? .82f : .80f);
        Rect q = glass_button(id, r, tall / 2, tint, true);
        Color ink = act ? chosen ? theme.accent : hex(0xffffff) : theme.text;
        Vec m = { k == '0' ? q.x + one / 2 : q.mx(), q.my() };
        if (k == '/') symbol(sym_divide, m, 34, ink); else if (k == '*') symbol(sym_times, m, 34, ink); else if (k == '-') symbol(sym_minus, m, 34, ink); else if (k == '+') symbol(sym_plus, m, 34, ink);
        else if (k == '=') symbol(sym_equals, m, 34, ink); else if (k == '<') symbol(sym_erase, m, 30, ink);
        else if (k == 'C') text(Medium, 25, m.x, m.y + 9, ink, sum.count || strcmp(sum.entry, "0") ? "C" : "AC", Center);
        else if (k == '%') text(Medium, 27, m.x, m.y + 9.5f, ink, "%", Center);
        else { char t[2] = { k, 0 }; text(k == '.' ? Bold : Large, 35, m.x, m.y + 12, ink, t, Center); }
        if (clicked(id)) { press(k); buzz("light"); }
    }
}

/* ---- Clock ---- */

static int tab;
static bool watch_runs;
static double watch_from, watch_had, laps[60];
static int nlaps;
static double timer_ends, timer_left;
static int timer_set = 300;
static bool timer_rings;
static int rung;
static Scroll lap_scroll;

void clock_page(int page) { tab = page; }
static double watch_time() { return watch_had + (watch_runs ? clock_now - watch_from : 0); }

/* Called in every frame, whatever is open. */
void clock_tick()
{
    if (timer_ends && clock_now >= timer_ends) { timer_ends = 0; timer_left = 0; timer_rings = true; rung = 0; tab = 2; open_app(app_clock); }
    static double again;
    if (timer_rings && clock_now > again) { again = clock_now + .7; if (rung++ < 40) buzz(rung & 1 ? "soft" : "light"); else timer_rings = false; }
}

static void round_key(uint32_t id, float x, float y, const char *word, Color c, bool &hit)
{
    Rect q = glass_button(id, { x - 41, y - 41, 82, 82 }, 41, with(c, .20f), true);
    text(Medium, 16.5f, q.mx(), q.my() + 6, theme.dark ? mix(c, hex(0xffffff), .35f) : mix(c, hex(0), .22f), word, Center);
    hit = clicked(id);
    if (hit) buzz("light");
}

static void dial(Vec m, float r)
{
    Clock c = tell_time();
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    float s = (float)(t.tv_sec % 60) + (float)t.tv_nsec * 1e-9f;
    glow({ m.x, m.y + 12 }, r * 1.35f, hex(0, theme.dark ? .5f : .16f));
    box({ m.x - r, m.y - r, 2 * r, 2 * r }, r, theme.dark ? hex(0x262b32) : hex(0xffffff), theme.dark ? hex(0x1a1e23) : hex(0xf4f6f9));
    ring({ m.x - r, m.y - r, 2 * r, 2 * r }, r, 1, hex(0xffffff, theme.dark ? .12f : .9f));
    for (int i = 0; i < 60; i++) { float a = (float)i / 60 * 6.2831853f, o = r - 11, in = o - (i % 5 ? 5 : 10); line({ m.x + o * sinf(a), m.y - o * cosf(a) }, { m.x + in * sinf(a), m.y - in * cosf(a) }, i % 5 ? 1 : 2, with(theme.text, i % 5 ? .25f : .75f)); }
    for (int i = 1; i <= 12; i++) { char n[4]; snprintf(n, sizeof n, "%d", i); float a = (float)i / 12 * 6.2831853f, o = r - 36; text(Medium, 19, m.x + o * sinf(a), m.y - o * cosf(a) + 7, theme.text, n, Center); }
    auto hand = [&](float turn, float len, float back, float w, Color k) { float a = turn * 6.2831853f; line({ m.x - back * sinf(a), m.y + back * cosf(a) }, { m.x + len * sinf(a), m.y - len * cosf(a) }, w, k); };
    float n = ((float)c.minute + s / 60) / 60;
    hand(((float)(c.hour % 12) + n) / 12, r * .50f, 0, 6, theme.text);
    hand(n, r * .74f, 0, 4.4f, theme.text);
    hand(s / 60, r * .82f, r * .16f, 1.8f, hex(0xff5a36));
    box({ m.x - 5, m.y - 5, 10, 10 }, 5, hex(0xff5a36));
}

static void hms(char *out, size_t cap, double t, bool fine)
{
    int s = (int)t;
    if (s >= 3600) snprintf(out, cap, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60); else snprintf(out, cap, "%02d:%02d", s / 60, s % 60);
    size_t n = strlen(out);
    if (fine) snprintf(out + n, cap - n, ".%02d", (int)((t - (double)s) * 100));
}

void clock_draw()
{
    ground(0x4100);
    char t[64];
    float x = (W - fminf(W - 32, 560)) / 2;
    text(Bold, 31, x + 6, safe_top + 48, theme.text, tab == 0 ? "Clock" : tab == 1 ? "Stopwatch" : "Timer");
    static const char *const names[3] = { "Clock", "Stopwatch", "Timer" };
    int was = tab;
    tab = choices({ x, nav_top - 64, W - 2 * x, 48 }, 0x4110, names, 3, tab);
    if (was == 2 && tab != 2) timer_rings = false;
    float top = safe_top + 74, low = nav_top - 78, mid = (top + low) / 2, cx = W / 2;
    behind({ 0, low - 160, W, 160 });
    bool a = false, b = false;
    if (tab == 0) {
        keep_moving = true;
        dial({ cx, mid - 40 }, fminf(W * .39f, 170));
        Clock c = tell_time();
        date_words(t, sizeof t, c);
        text(Medium, 18, cx, mid + fminf(W * .39f, 170) + 16, theme.quiet, t, Center);
    } else if (tab == 1) {
        double v = watch_time();
        keep_moving |= watch_runs;
        hms(t, sizeof t, v, true);
        float size = fminf(78, 78 * (W - 48) / width(Large, 78, v >= 3600 ? "0:00:00.00" : "00:00.00")), full = width(Large, size, v >= 3600 ? "0:00:00.00" : "00:00.00");
        /* Each digit has its own place, so that nothing shakes while it runs. */
        float w0 = width(Large, size, "0"), px = cx - full / 2;
        for (const char *p = t; *p; p++) { char one[2] = { *p, 0 }; bool d = *p >= '0' && *p <= '9'; float w = d ? w0 : width(Large, size, one); text(Large, size, px + w / 2, top + 96, theme.text, one, Center); px += w; }
        if (nlaps) {
            Rect list = { x, top + 140, W - 2 * x, low - 116 - top - 140 };
            State s = now;
            now.clip = { now.ox + list.x * now.s, now.oy + list.y * now.s, list.w * now.s, list.h * now.s };
            now.clip_radius = 0;
            hot(0x4120, list, hot_scroll, &lap_scroll);
            for (int i = nlaps; i--;) {
                float y = list.y + 44 * (float)(nlaps - 1 - i) - lap_scroll.y;
                if (y > list.y + list.h || y < list.y - 44) continue;
                snprintf(t, sizeof t, "Lap %d", i + 1);
                text(Regular, 16.5f, x + 10, y + 28, theme.quiet, t);
                hms(t, sizeof t, laps[i] - (i ? laps[i - 1] : 0), true);
                text(Regular, 16.5f, x + list.w - 10, y + 28, theme.text, t, Right);
                box({ x + 10, y + 43.4f, list.w - 20, .6f }, 0, theme.line);
            }
            lap_scroll.most = fmaxf(0, 44 * (float)nlaps - list.h);
            now = s;
        }
        round_key(0x4121, x + 50, low - 56, watch_runs ? "Lap" : "Reset", hex(0x7d8896), a);
        round_key(0x4122, W - x - 50, low - 56, watch_runs ? "Stop" : "Start", watch_runs ? hex(0xf0412e) : hex(0x2fb457), b);
        if (a) { if (watch_runs) { if (nlaps < 60) laps[nlaps++] = v; lap_scroll = Scroll(); } else { watch_had = 0; nlaps = 0; } }
        if (b) { if (watch_runs) { watch_had = v; watch_runs = false; } else { watch_from = clock_now; watch_runs = true; } }
    } else {
        bool on = timer_ends || timer_left > 0;
        double left = timer_ends ? timer_ends - clock_now : timer_left > 0 ? timer_left : timer_set;
        float r = fminf(W * .37f, 160), cy = mid - 56;
        keep_moving |= timer_ends != 0 || timer_rings;
        arc({ cx, cy }, r, 7, 0, 1, theme.soft);
        if (on) arc({ cx, cy }, r, 7, 0, clamp01((float)(left / timer_set)), theme.accent);
        if (timer_rings) { float k = .5f + .5f * sinf((float)clock_now * 9); glow({ cx, cy }, r * 1.4f, with(theme.accent, .35f * k)); }
        hms(t, sizeof t, timer_rings ? 0 : ceil(left), false);
        text(Large, left >= 3600 ? 56 : 68, cx, cy + 22, theme.text, t, Center);
        if (timer_rings) text(Medium, 16, cx, cy + 54, theme.accent, "Time is up", Center);
        if (!on && !timer_rings) {
            static const int add[4] = { 60, 300, 900, -60 };
            static const char *const word[4] = { "+1 min", "+5 min", "+15 min", "\u22121 min" };
            behind({ 0, cy + r, W, 90 });
            float w = (W - 2 * x - 24) / 4;
            for (int i = 0; i < 4; i++) {
                uint32_t id = 0x4130 + (uint32_t)i;
                Rect q = glass_button(id, { x + (w + 8) * (float)i, cy + r + 26, w, 42 }, 21, control(21, 0).tint, true);
                text(Medium, 14.5f, q.mx(), q.my() + 5, theme.text, word[i], Center);
                if (clicked(id)) { timer_set = (int)fmax(60, fmin(24 * 3600 - 60, timer_set + add[i])); buzz("light"); }
            }
        }
        behind({ 0, low - 160, W, 160 });
        round_key(0x4135, x + 50, low - 56, on ? "Cancel" : "Reset", hex(0x7d8896), a);
        round_key(0x4136, W - x - 50, low - 56, timer_rings ? "Done" : timer_ends ? "Pause" : on ? "Resume" : "Start", timer_ends ? hex(0xf79a1c) : hex(0x2fb457), b);
        if (a) { timer_ends = timer_left = 0; timer_rings = false; if (!on) timer_set = 300; }
        if (b) { if (timer_rings) timer_rings = false; else if (timer_ends) { timer_left = left; timer_ends = 0; } else { timer_ends = clock_now + left; timer_left = 0; } }
    }
}

/* ---- Calendar ---- */

#define EVENTS HOMES "events"
static int year, month, chosen;                         /* month: 0 to 11 */
static char *events;                                    /* lines: 20261227 what */
static char event_text[160];
static Field event_field = { event_text, sizeof event_text, 0, 0 };
static bool writing;
static Scroll day_scroll;
static Spring month_slide(0, .36f, .95f, .001f);

static int days_in(int y, int m) { static const int n[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 1 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : n[m]; }
static int weekday(int y, int m, int d) { static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }; if (m < 2) y--; return (y + y / 4 - y / 100 + y / 400 + t[m] + d) % 7; }
static void today(int &y, int &m, int &d) { long off = 0; char t[64]; if (device("clock", t, sizeof t)) off = atol(t); time_t n = time(nullptr) + off; tm k; gmtime_r(&n, &k); y = k.tm_year + 1900; m = k.tm_mon; d = k.tm_mday; }
static bool has_event(int key) { char k[12]; snprintf(k, sizeof k, "%d ", key); for (const char *p = events; p && *p;) { if (!strncmp(p, k, strlen(k))) return true; p = strchr(p, '\n'); if (p) p++; } return false; }

static void change_events(int key, const char *add, int remove)
{
    size_t old = events ? strlen(events) : 0;
    char *t = (char *)malloc(old + 200), *o = t;
    int n = 0;
    for (const char *p = events; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t k = e ? (size_t)(e - p) + 1 : strlen(p);
        bool here = atoi(p) == key;
        if (!here || n != remove) { memcpy(o, p, k); o += k; }
        if (here) n++;
        p += k;
    }
    if (add) o += snprintf(o, 190, "%d %s\n", key, add);
    *o = 0;
    free(events);
    events = t;
    write_file(EVENTS, t, strlen(t));
}

bool calendar_back() { if (!writing) return false; writing = false; return true; }

void calendar_draw()
{
    ground(0x4200);
    int ty, tm_, td;
    today(ty, tm_, td);
    if (!year) { year = ty; month = tm_; chosen = td; events = whole_file(EVENTS, nullptr, 1 << 18); if (!events) events = (char *)calloc(1, 1); }
    char t[200];
    static const char *const names[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    float wide = fminf(W - 32, 520), x = (W - wide) / 2, cell = wide / 7, red = 1;
    (void)red;
    const Color mark = hex(0xf0412e);
    snprintf(t, sizeof t, "%s", names[month]);
    float w = text(Bold, 31, x + 6, safe_top + 48, theme.text, t);
    snprintf(t, sizeof t, "%d", year);
    text(Regular, 31, x + 14 + w, safe_top + 48, theme.quiet, t);
    behind({ W - 160, safe_top - 10, 160, 90 });
    bool l, r;
    Rect a = glass_button(0x4201, { x + wide - 96, safe_top + 14, 44, 44 }, 22, control(22, 0).tint, true), b = glass_button(0x4202, { x + wide - 44, safe_top + 14, 44, 44 }, 22, control(22, 0).tint, true);
    symbol(sym_back, { a.mx() - 1, a.my() }, 21, theme.text);
    symbol(sym_chevron, { b.mx() + 1, b.my() }, 21, theme.text);
    l = clicked(0x4201); r = clicked(0x4202);
    if (l) { if (--month < 0) { month = 11; year--; } month_slide.snap(-1); }
    if (r) { if (++month > 11) { month = 0; year++; } month_slide.snap(1); }
    if (l || r) { chosen = year == ty && month == tm_ ? td : 1; month_slide.aim(0); buzz("light"); }
    month_slide.step(dt);
    if (month_slide.moving()) keep_moving = true;
    static const char *const week[7] = { "S", "M", "T", "W", "T", "F", "S" };
    float y = safe_top + 84;
    for (int i = 0; i < 7; i++) text(Medium, 13, x + cell * ((float)i + .5f), y, i % 6 ? theme.quiet : with(theme.quiet, .55f), week[i], Center);
    y += 12;
    int first = weekday(year, month, 1), n = days_in(year, month), rows = (first + n + 6) / 7;
    State was = now;
    now.alpha *= 1 - fabsf(month_slide.value);
    enter(month_slide.value * 90, 0, 1);
    for (int d = 1; d <= n; d++) {
        int at = first + d - 1;
        Rect c = { x + cell * (float)(at % 7), y + 48 * (float)(at / 7), cell, 48 };
        uint32_t id = 0x4210 + (uint32_t)d;
        bool now_ = year == ty && month == tm_ && d == td, on = d == chosen;
        float k = clamp01(pressed(id));
        if (on) { glow({ c.mx(), c.my() + 4 }, 30, with(now_ ? mark : theme.text, .16f)); box({ c.mx() - 19, c.my() - 19, 38, 38 }, 19, now_ ? mark : theme.text); }
        else if (k > .01f) box({ c.mx() - 19, c.my() - 19, 38, 38 }, 19, with(theme.text, .10f * k));
        snprintf(t, sizeof t, "%d", d);
        text(on || now_ ? Bold : Regular, 18, c.mx(), c.my() + 6.5f, on ? now_ ? hex(0xffffff) : theme.page : now_ ? mark : at % 7 % 6 ? theme.text : with(theme.text, .5f), t, Center);
        if (has_event(year * 10000 + (month + 1) * 100 + d)) box({ c.mx() - 2.5f, c.my() + 20, 5, 5 }, 2.5f, on ? theme.accent : with(theme.accent, .8f));
        if (button(id, c)) { chosen = d; writing = false; buzz("light"); }
    }
    now = was;
    y += 48 * (float)rows + 10;
    box({ x + 6, y, wide - 12, .7f }, 0, theme.line);
    /* What is on that day. */
    static const char *const long_week[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    int key = year * 10000 + (month + 1) * 100 + chosen, i = 0, gone = -1;
    float low = fminf(nav_top, keyboard_top()) - 62;
    snprintf(t, sizeof t, "%s, %s %d", long_week[weekday(year, month, chosen)], names[month], chosen);
    text(Bold, 17, x + 6, y + 34, theme.text, t);
    float ly = y + 52 - day_scroll.y;
    Rect list = { 0, y + 44, W, fmaxf(0, low - y - 44) };
    now.clip = { now.ox + list.x * now.s, now.oy + list.y * now.s, list.w * now.s, list.h * now.s };
    now.clip_radius = 0;
    hot(0x4240, list, hot_scroll, &day_scroll);
    for (const char *p = events; p && *p;) {
        const char *e = strchr(p, '\n');
        int len = e ? (int)(e - p) : (int)strlen(p);
        if (atoi(p) == key && len > 9) {
            snprintf(t, sizeof t, "%.*s", len - 9, p + 9);
            box({ x, ly, wide, 46 }, 14, theme.card);
            box({ x + 12, ly + 12, 3.5f, 22 }, 1.7f, theme.accent);
            text_in(Regular, 16.5f, x + 26, ly + 29, wide - 76, theme.text, t);
            symbol(sym_cross, { x + wide - 24, ly + 23 }, 15, with(theme.text, .40f));
            if (button(0x4250 + (uint32_t)(i & 15), { x + wide - 48, ly, 48, 46 })) gone = i;
            ly += 54;
            i++;
        }
        if (!e) break;
        p = e + 1;
    }
    if (!i) text(Regular, 15.5f, x + 6, ly + 18, theme.quiet, "Nothing planned");
    day_scroll.most = fmaxf(0, ly + day_scroll.y - low + 10);
    now = was;
    if (gone >= 0) change_events(key, nullptr, gone);
    Rect f = { x, low + 6, wide, 46 };
    behind(f.inset(-30));
    Lens g = control(23, 0);
    lens(f, g);
    symbol(sym_plus, { f.x + 24, f.my() }, 20, theme.accent);
    bool tapped;
    field_line(event_field, 0x4260, { f.x + 44, f.y, f.w - 60, f.h }, "Add something to this day", writing, tapped);
    if (tapped) { writing = true; keyboard_show(); }
    if (writing) {
        keyboard_for(&event_field, type_line, "add");
        if (keyboard_entered()) { if (event_field.len) change_events(key, event_text, -1); field_set(event_field, ""); writing = false; }
    }
}
