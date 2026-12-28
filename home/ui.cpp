#include "ui.h"

extern bool keep_moving;

double clock_now;
float dt, pace = 1;
Theme theme;

bool Spring::step(float d)
{
    if (!moving() || d <= 0) return false;
    float w = 6.2831853f / fmaxf(response, .02f), x = value - target, v = speed, next, going;
    if (damping < .999f) {
        float r = w * sqrtf(1 - damping * damping), e = expf(-damping * w * d), c = cosf(r * d), s = sinf(r * d);
        next = e * (x * c + (v + damping * w * x) / r * s);
        going = e * (v * c - (damping * w * v + w * w * x) / r * s);
    } else {
        float e = expf(-w * d);
        next = e * (x + (v + w * x) * d);
        going = e * (v - w * (v + w * x) * d);
    }
    if (fabsf(next) < fine && fabsf(going) < fine * 12) { snap(target); return false; }
    value = target + next;
    speed = going;
    return true;
}

Theme theme_for(bool dark)
{
    if (dark) return { hex(0x0b0d10), hex(0x1d2126), hex(0xe9edf2), hex(0xe9edf2, .60f), hex(0xffffff, .09f), hex(0x4d8dff), hex(0xffffff), hex(0xffffff, .11f), hex(0xffa566), true };
    return { hex(0xf0f3f6), hex(0xffffff), hex(0x14181e), hex(0x14181e, .58f), hex(0x14181e, .08f), hex(0x1b66f0), hex(0xffffff), hex(0x14181e, .07f), hex(0xc2500c), false };
}

Vec press_at;

void shine(uint32_t id, Rect r, float radius, Color c)
{
    float k = clamp01(pressed(id));
    if (k < .01f) return;
    State was = now;
    Rect q = { now.ox + r.x * now.s, now.oy + r.y * now.s, r.w * now.s, r.h * now.s }, a = now.clip;
    /* Inside the button, and inside whatever holds the button. */
    float x0 = fmaxf(q.x, a.x), y0 = fmaxf(q.y, a.y), x1 = fminf(q.x + q.w, a.x + a.w), y1 = fminf(q.y + q.h, a.y + a.h);
    if (x1 <= x0 || y1 <= y0) return;
    now.clip = { x0, y0, x1 - x0, y1 - y0 };
    now.clip_radius = radius * now.s;
    Vec m = { (press_at.x - now.ox) / now.s, (press_at.y - now.oy) / now.s };
    m.x = fmaxf(r.x, fminf(r.x + r.w, m.x));
    m.y = fmaxf(r.y, fminf(r.y + r.h, m.y));
    float reach = fmaxf(r.w, r.h);
    glow(m, lerp(reach * 1.15f, fminf(reach, 60) * .9f, k), with(c, .26f * k));
    box(r, radius, with(c, .07f * k), with(c, .01f * k));
    now = was;
}

/* ---- pages, as HarmonyOS lays them out: a large name, rows with round symbols on white cards ---- */

Page page_begin(uint32_t id, Scroll &s, const char *title, bool back, float bottom)
{
    Page p;
    p.id = id;
    p.scroll = &s;
    p.wide = fminf(W - 32, 560);
    p.x = (W - p.wide) / 2;
    p.top = safe_top + (back ? 62 : 72);
    p.room = H - p.top;
    box({ 0, 0, W, H }, 0, theme.page);
    hot(id + 1, { 0, p.top, W, H - p.top }, hot_scroll, &s);
    p.y = p.top + 8 - s.y;
    (void)title; (void)bottom;
    return p;
}

/* The glass of controls inside apps: clear on a light page, smoky on a dark one. */
Lens control(float radius, float k)
{
    Lens g;
    g.radius = radius;
    g.tint = theme.dark ? hex(0x3a4048, .42f) : hex(0xffffff, .38f);
    g.glow = .7f * clamp01(k);
    g.shadow = theme.dark ? .9f : .40f;
    return g;
}

void page_top(const Page &p, const char *title, bool back)
{
    float over = smooth(p.scroll->y, 2, 46);
    /* What scrolls up fades under the bar, and the title floats over it in glass. */
    box({ 0, 0, W, safe_top }, 0, theme.page);
    box({ 0, safe_top, W, p.top - safe_top + 6 }, 0, theme.page, with(theme.page, 1 - over));
    float big = back ? 0 : 1 - over, x = back ? p.x + 50 : p.x;
    behind({ 0, safe_top - 20, W, p.top - safe_top + 60 });
    if (back) {
        float k = pressed(p.id + 2);
        (void)k;
        Rect r = glass_button(p.id + 2, { p.x - 4, safe_top + 9, 44, 44 }, 22, control(22, 0).tint, true);
        symbol(sym_back, { r.mx() - 1, r.my() }, 23, theme.text);
    }
    float w = width(Bold, 17.5f, title) + 36;
    if (over > .01f) { Lens g = control(22, 0); g.opacity = over; lens({ x, safe_top + 9, w, 44 }, g); }
    if (back) text(Bold, lerp(21, 17.5f, over), lerp(x + 6, x + 18, over), safe_top + lerp(38.5f, 37.2f, over), theme.text, title);
    else {
        text(Bold, 31, p.x + 6, safe_top + 48 - 10 * over, with(theme.text, big), title);
        text(Bold, 17.5f, x + 18, safe_top + 37.2f, with(theme.text, over), title);
    }
}

void page_end(Page &p)
{
    float bottom = H - nav_top + 26;
    p.scroll->most = fmaxf(0, p.y + p.scroll->y - (H - bottom));
    /* It scrolls on under the navigation buttons and fades out before it reaches them. */
    box({ 0, nav_top - 34, W, 34 }, 0, with(theme.page, 0), with(theme.page, .94f));
    box({ 0, nav_top, W, H - nav_top }, 0, with(theme.page, .94f), theme.page);
}

bool page_back(const Page &p) { return clicked(p.id + 2); }

static bool visible(float y, float h) { return y + h > 0 && y < H; }

void card_begin(Page &p, float height) { if (visible(p.y, height)) box({ p.x, p.y, p.wide, height }, 22, theme.card); }
void card_end(Page &p) { p.y += 14; }

void note(Page &p, const char *s)
{
    p.y -= 4;
    int n = wrap(Regular, 13, p.x + 18, p.y + 13, p.wide - 36, 18, theme.quiet, s);
    p.y += 18 * (float)n + 16;
}

static void hairline(const Page &p, float y, float from) { box({ p.x + from, y, p.wide - from - 18, .6f }, 0, theme.line); }

void fact(Page &p, const char *name, const char *value, bool first)
{
    if (visible(p.y, 50)) {
        if (!first) hairline(p, p.y, 18);
        text(Regular, 16, p.x + 18, p.y + 30.5f, theme.text, name);
        text_in(Regular, 15, p.x + p.wide - 18, p.y + 30.5f, p.wide - 56 - width(Regular, 16, name), theme.quiet, value, Right);
    }
    p.y += 50;
}

bool row(Page &p, uint32_t id, Symbol s, Color c, const char *name, const char *value, bool first)
{
    Rect r = { p.x, p.y, p.wide, 54 };
    if (visible(p.y, 54)) {
        float k = pressed(id);
        if (k > .01f) shine(id, r.inset(4), 18, with(theme.accent, theme.dark ? .55f : .42f));
        if (!first) hairline(p, p.y, 60);
        box({ r.x + 16, r.y + 12, 30, 30 }, 15, mix(c, hex(0xffffff), .16f), c);
        symbol(s, { r.x + 31, r.y + 27 }, 18.5f, hex(0xffffff));
        text(Regular, 16.5f, r.x + 60, r.y + 32.8f, theme.text, name);
        float room = r.w - 60 - 38 - width(Regular, 16.5f, name) - 12;
        if (value) text_in(Regular, 15.5f, r.x + r.w - 37, r.y + 32.6f, room, theme.quiet, value, Right);
        symbol(sym_chevron, { r.x + r.w - 22, r.y + 27 }, 15, with(theme.text, .28f));
    }
    p.y += 54;
    return button(id, r);
}

bool toggle(Page &p, uint32_t id, const char *name, bool &on, bool first)
{
    static struct { uint32_t id; Spring at; } seen[24];
    Rect r = { p.x, p.y, p.wide, 56 };
    int i = 0;
    while (i < 23 && seen[i].id && seen[i].id != id) i++;
    if (seen[i].id != id) { seen[i].id = id; seen[i].at = Spring(on, .40f, .74f); }
    bool hit = button(id, r);
    if (hit) { on = !on; buzz("light"); }
    seen[i].at.aim(on);
    seen[i].at.step(dt);
    if (visible(p.y, 56)) {
        const float w = 48, h = 28;
        float t = seen[i].at.value, k = clamp01(pressed(id)), go = fminf(1, fabsf(seen[i].at.speed) * .10f), x = r.x + r.w - 17 - w, y = r.y + 28 - h / 2;
        if (!first) hairline(p, p.y, 18);
        text_in(Regular, 16.5f, r.x + 18, r.y + 34, r.w - 100, theme.text, name);
        Rect track = Rect{ x, y, w, h }.scaled(1 + .03f * k);
        box(track, track.h / 2, with(theme.text, theme.dark ? .20f : .13f));
        /* The colour runs out from under the knob until it fills the track; back in the same way. */
        float cx = x + 14 + (w - 28) * t, fill = clamp01(t);
        if (fill > .003f) {
            float left = lerp(cx, track.x, smooth(fill, 0, .85f)), right = lerp(cx, track.x + track.w, smooth(fill, .35f, 1)), a = lerp(cx - 12, left, fill), b = lerp(cx + 12, right, fill), hh = lerp(18, track.h, smooth(fill, 0, .5f));
            box({ a, track.my() - hh / 2, b - a, hh }, hh / 2, with(theme.accent, smooth(fill, 0, .25f)));
        }
        /* The knob: stretched by its own speed, wider while a finger is on it, and glass on its way. */
        float kw = 24 + 7 * k + 13 * go, kh = 24 - 3.5f * go + 2 * k, move = clamp01(go * 1.3f + k * .8f);
        cx = lerp(x + 2 + kw / 2, x + w - 2 - kw / 2, t);
        Rect knob = { cx - kw / 2, r.y + 28 - kh / 2, kw, kh };
        if (move > .04f && now.s > .98f) {
            keep_moving = true;
            behind({ x - 26, r.y - 4, w + 52, 64 });
            Lens g;
            g.radius = kh / 2;
            g.blur = 0;
            g.tint = hex(0xffffff, 1 - .62f * move);
            g.shadow = .5f;
            lens(knob, g);
        } else { glow({ knob.mx(), knob.my() + 1.5f }, 17, hex(0, .17f)); box(knob, kh / 2, hex(0xffffff)); }
    }
    p.y += 56;
    return hit;
}

bool wide_button(Page &p, uint32_t id, const char *name, bool strong)
{
    float k = pressed(id);
    Rect r = Rect{ p.x, p.y, p.wide, 50 }, q = r.scaled(1 - .03f * k);
    Color base = strong ? theme.accent : theme.card;
    box(q, 25, mix(base, hex(0xffffff), strong ? .09f : .03f), base);
    shine(id, q, 25, strong ? hex(0xffffff) : with(theme.accent, .6f));
    text(Bold, 16.5f, q.mx(), q.my() + 6, strong ? theme.on_accent : theme.accent, name, Center);
    p.y += 50 + 14;
    return button(id, r);
}

int choices(Rect r, uint32_t id, const char *const *names, int n, int chosen)
{
    static struct { uint32_t id; Spring at; } seen[6];
    int i = 0;
    float held = 0;
    for (int k = 0; k < n; k++) held = fmaxf(held, pressed(id + 1 + (uint32_t)k));
    while (i < 5 && seen[i].id && seen[i].id != id) i++;
    if (seen[i].id != id) { seen[i].id = id; seen[i].at = Spring((float)chosen, .34f, .80f); }
    for (int k = 0; k < n; k++) if (button(id + 1 + (uint32_t)k, { r.x + r.w / (float)n * (float)k, r.y, r.w / (float)n, r.h }) && k != chosen) { chosen = k; buzz("light"); }
    seen[i].at.aim((float)chosen);
    seen[i].at.step(dt);
    float w = (r.w - 8) / (float)n;
    box(r, r.h / 2, theme.soft);
    box({ r.x + 4 + w * seen[i].at.value, r.y + 4, w, r.h - 8 }, (r.h - 8) / 2, mix(theme.accent, hex(0xffffff), .18f), theme.accent);
    for (int k = 0; k < n; k++) shine(id + 1 + (uint32_t)k, { r.x + 4 + w * (float)k, r.y + 4, w, r.h - 8 }, (r.h - 8) / 2, k == chosen || theme.dark ? hex(0xffffff) : with(theme.accent, .6f));
    for (int k = 0; k < n; k++)
        text(Medium, 14.5f, r.x + 4 + w * ((float)k + .5f), r.my() + 5, mix(theme.text, theme.on_accent, clamp01(1 - fabsf(seen[i].at.value - (float)k))), names[k], Center);
    /* While it glides, a drop of glass runs over the words and bends them. */
    float move = clamp01(fmaxf(clamp01(held) * .6f, fminf(1, fabsf(seen[i].at.speed) * .22f)));
    if (move > .02f && now.s > .98f) {
        behind(r.inset(-26));
        Lens g;
        g.radius = r.h / 2 + 3;
        g.blur = 0;
        g.tint = hex(0xffffff, .04f);
        g.opacity = move;
        lens(Rect{ r.x + 4 + w * seen[i].at.value, r.y + 4, w, r.h - 8 }.inset(-5 - 3 * move), g);
    }
    return chosen;
}

void page_level(Page &p, uint32_t id, Symbol s, const char *name, float &value)
{
    Rect r = { p.x + 16, p.y, p.wide - 32, 46 };
    Pull u = level(id, r, value, false);
    if (u.held) { value = u.value; set_level(name, value); }
    State was = now;
    static struct { Spring grip, shown, squeeze; bool set; } all[4];
    auto &q = all[id >> 4 & 3];
    if (!q.set) { q.set = true; q.grip = Spring(0, .32f, .68f); q.shown = Spring(value, .16f, .82f); q.squeeze = Spring(0, .40f, .36f, .05f); }
    q.grip.aim(u.held ? 1 : 0);
    q.shown.aim(value, u.held ? .10f : .34f, u.held ? 1 : .74f);
    /* Pulled past an end, the whole bar gives, and swings back. */
    float raw = u.held ? (press_at.x - now.ox) / now.s - r.x : 0, past = u.held && value >= .999f ? rubber(raw - r.w, 30) : u.held && value <= .001f ? -rubber(-raw, 30) : 0;
    q.squeeze.aim(past, u.held ? .10f : .42f, u.held ? 1 : .34f);
    bool moves = q.grip.step(dt);
    moves |= q.shown.step(dt);
    moves |= q.squeeze.step(dt);
    if (moves) keep_moving = true;
    float k = clamp01(q.grip.value), z = q.squeeze.value, h = 40 + 8 * k - fminf(8, fabsf(z) * .32f), y = r.my();
    Rect bar = { r.x + fmaxf(0, z) * .35f + fminf(0, z), y - h / 2, r.w + fabsf(z) * .65f, h };
    float end = bar.x + h / 2 + (bar.w - h) * clamp01(q.shown.value);
    box(bar, h / 2, theme.soft);
    box({ bar.x, bar.y, end + h / 2 - bar.x, h }, h / 2, theme.accent);
    symbol(s, { bar.x + h / 2 + 1, y }, 19 + 2 * k, with(theme.on_accent, smooth(end - bar.x, h * .9f, h * 1.7f)));
    float kw = h - 8 + 14 * k + fminf(18, fabsf(q.shown.speed) * 6), kh = h - 8 + 6 * k;
    Rect knob = { fmaxf(bar.x + 4 - 6 * k, fminf(bar.x + bar.w - 4 + 6 * k - kw, end - kw / 2)), y - kh / 2, kw, kh };
    if (now.s > .98f && k > .03f) {
        behind({ knob.x - 40, r.y - 60, kw + 80, 130 });
        Lens g;
        g.radius = kh / 2;
        g.blur = 0;
        g.tint = hex(0xffffff, 1 - .78f * k);
        g.shadow = .6f;
        lens(knob, g);
        /* What it stands at, in a drop above the finger. */
        char t[8];
        snprintf(t, sizeof t, "%d", (int)(value * 100 + .5f));
        float bw = 46 * k, bh = 32 * k, by = r.y - 10 - 26 * q.grip.value;
        g = control(bh / 2, 0);
        g.opacity = k;
        lens({ knob.mx() - bw / 2, by - bh / 2, bw, bh }, g);
        text(Bold, 15 * k, knob.mx(), by + 5.3f * k, with(theme.text, k), t, Center);
    } else { glow({ knob.mx(), y + 1.5f }, h * .6f, hex(0, .16f)); box(knob, kh / 2, hex(0xffffff)); }
    now = was;
    p.y += 46;
}

/* ---- soft glass ---- */

Rect stretch(uint32_t id, Rect r)
{
    float k = pressed(id);
    Vec d = pulled(id);
    float ax = fabsf(d.x), ay = fabsf(d.y), grow = 1 + fminf(.055f, 5 / fmaxf(r.w, r.h)) * k;
    float w = fmaxf(r.w * .72f, r.w * grow + ax * .62f - ay * .16f), h = fmaxf(r.h * .72f, r.h * grow + ay * .62f - ax * .16f);
    return { r.mx() + d.x * .52f - w / 2, r.my() + d.y * .52f - h / 2, w, h };
}

Rect glass_button(uint32_t id, Rect r, float radius, Color tint, bool over_app)
{
    hot(id, r, hot_glass);
    float k = clamp01(pressed(id));
    Rect q = stretch(id, r);
    float round = radius >= fminf(r.w, r.h) / 2 - .5f ? fminf(q.w, q.h) / 2 : radius;
    Color sun = { light.palette.sun[0], light.palette.sun[1], light.palette.sun[2], 1 };
    /* The light that comes through the glass and falls on what is under it. */
    if (k > .01f) {
        Vec m = { (press_at.x - now.ox) / now.s, (press_at.y - now.oy) / now.s };
        m.x = fmaxf(q.x, fminf(q.x + q.w, m.x));
        m.y = fmaxf(q.y, fminf(q.y + q.h, m.y)) + 6;
        glow(m, fminf(fmaxf(q.w, q.h), 130) * .55f + 38, with(over_app && !theme.dark ? theme.accent : sun, .20f * k));
    }
    if (over_app) {
        Lens g;
        g.radius = round;
        g.tint = tint;
        g.glow = .55f * k;
        g.strength = 1 + .35f * k;
        g.shadow = theme.dark ? .8f : .42f;
        lens(q, g);
    } else {
        Glass g;
        g.radius = round;
        g.tint = tint;
        g.glow = .8f * k;
        g.strength = 1 + .4f * k;
        glass(q, g);
    }
    shine(id, q, round, over_app && !theme.dark && tint.a < .9f ? with(theme.accent, .5f) : sun);
    return q;
}

bool on_light;
static struct Spark { Vec p, v; float age, life, size; } sparks[240];
static unsigned dice = 7;
static float roll() { dice = dice * 1664525u + 1013904223u; return (float)(dice >> 8 & 0xffff) / 65535.f; }

void burst(Vec at, int n, float speed, Vec along)
{
    if (!choice.effects) return;
    static int turn;
    while (n--) {
        float a = roll() * 6.2831853f, v = speed * (.25f + .75f * roll()), r = 6 + 16 * roll();
        sparks[turn++ % 240] = { { at.x + cosf(a) * r, at.y + sinf(a) * r }, { cosf(a) * v + along.x * (.10f + .22f * roll()), sinf(a) * v + along.y * (.10f + .22f * roll()) - 14 }, 0, .45f + .55f * roll(), 1.3f + 2.0f * roll() * roll() };
    }
}

bool sparks_draw()
{
    bool any = false;
    Color sun = { light.palette.sun[0], light.palette.sun[1], light.palette.sun[2], 1 };
    for (Spark &s : sparks) {
        if (s.life <= 0) continue;
        s.age += dt;
        if (s.age >= s.life) { s.life = 0; continue; }
        any = true;
        float slow = expf(-3.2f * dt), t = s.age / s.life, a = (1 - t) * smooth(t, 0, .12f);
        s.v.x *= slow; s.v.y *= slow;
        s.p.x += s.v.x * dt; s.p.y += s.v.y * dt;
        if (on_light) { glow(s.p, s.size * 2.6f, with(theme.accent, .22f * a)); box({ s.p.x - s.size * .3f, s.p.y - s.size * .3f, s.size * .6f, s.size * .6f }, s.size * .3f, with(mix(theme.accent, hex(0xffffff), .35f), a)); }
        else spark(s.p, s.size * 2.4f, with(mix(sun, hex(0xffffff), .35f), .55f * a));
    }
    return any;
}

Rect top_button(uint32_t id, float x, Symbol s, bool &hit)
{
    if (x < 0) x = W + x;
    Rect r = glass_button(id, { x - 22, safe_top + 9, 44, 44 }, 22, control(22, 0).tint, true);
    symbol(s, { r.mx(), r.my() }, 22, theme.text);
    hit = clicked(id);
    return r;
}

void field_line(Field &f, uint32_t id, Rect r, const char *hint, bool on, bool &tapped)
{
    State was = now;
    Rect c = { now.ox + r.x * now.s, now.oy + r.y * now.s, r.w * now.s, r.h * now.s };
    float x0 = fmaxf(c.x, now.clip.x), x1 = fminf(c.x + c.w, now.clip.x + now.clip.w);
    now.clip = { x0, c.y, fmaxf(0, x1 - x0), c.h };
    now.clip_radius = 0;
    float at = width_to(Regular, 16.5f, f.text, f.text + f.caret), off = on ? fmaxf(0, at - r.w + 8) : 0, base = r.my() + 5.8f;
    if (!f.len) text_in(Regular, 16.5f, r.x, base, r.w, with(theme.text, .42f), hint);
    text(Regular, 16.5f, r.x - off, base, theme.text, f.text);
    if (on) { keep_moving = true; if (fmod(clock_now, 1.06) < .62) box({ r.x + at - off, r.my() - 11, 2, 22 }, 1, theme.accent); }
    now = was;
    tapped = button(id, r);
    if (tapped && on) {
        float x = (press_at.x - now.ox) / now.s - r.x + off;
        int c0 = 0;
        for (const char *p = f.text; *p;) { const char *q = p; next(q); if (width_to(Regular, 16.5f, f.text, q) > x + 4) break; c0 = (int)(q - f.text); p = q; }
        f.caret = c0;
    }
}
