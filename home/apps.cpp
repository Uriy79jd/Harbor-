/* Settings and the System log. */
#include "ui.h"
#include <stdlib.h>

void page_top(const Page &p, const char *title, bool back);

enum { page_main, page_network, page_display, page_sound, page_motion, page_battery, page_storage, page_system, page_about, pages };
static const char *const names[pages] = { "Settings", "Network", "Display and light", "Sound and touch", "Animations and keys", "Battery", "Storage and memory", "OpenHarmony", "About phone" };
static const Symbol signs[pages] = { sym_wheel, sym_wifi, sym_sun, sym_sound, sym_windows, sym_battery, sym_storage, sym_chip, sym_info };
static const uint32_t colors[pages] = { 0, 0x1b7cf2, 0xf79a1c, 0xe8478b, 0x7a5af0, 0x2fb457, 0x11a3b5, 0x3b4a6b, 0x7d8896 };
static const char *const lights[5] = { "Dawn", "Midday", "Dusk", "Night", "Clock" };
static int open_page, shown_page;
static Spring slide(0, .42f, .90f, .0008f);
static Scroll scrolls[pages];
#define ID(n) (0x1000u + (uint32_t)(n) * 16)

void settings_open(int page) { open_page = page; if (page) shown_page = page; slide.snap(page ? 1 : 0); }

bool settings_back()
{
    if (!open_page) return false;
    open_page = 0;
    slide.aim(0, .40f * pace, .92f);
    return true;
}

static void go(int page)
{
    open_page = shown_page = page;
    scrolls[page] = Scroll();
    slide.aim(1, .42f * pace, .90f);
}

/* The phone as a slab of glass that stands in the water, with its name. */
static void phone_card(Page &p)
{
    Rect r = { p.x, p.y, p.wide, 168 };
    p.y += 168 + 14;
    if (r.y > H || r.y + r.h < 0) { button(ID(1), r); return; }
    float k = pressed(ID(1));
    Rect q = r.scaled(1 - .025f * k);
    Palette c = palettes[light_now];
    c.height = .078f;                                   /* the sun stands low behind the glass, whatever the time */
    float sea = H * .615f;
    Rect part = { 0, sea - 108, W, 168 };
    scene_in(q, 26, c, part, 1);
    float ph = q.h * .76f, pw = ph * .475f, px = q.x + q.w - pw - 34, py = q.y + (q.h - ph) / 2, map = W / q.w / now.s;
    Light was = light;
    light.palette = c;
    light.zoom = 1;
    light.mist = light.shade = light.drop = 0;
    light.strength = choice.effects ? 1 : .3f;
    memset(light.ripples, 0, sizeof light.ripples);
    Glass g;
    g.radius = 15;
    g.frost = .10f;
    g.map = map;
    g.shift = { part.x, part.y };
    g.origin = { now.ox + q.x * now.s, now.oy + q.y * now.s };
    glass({ px, py, pw, ph }, g);
    light = was;
    text_in(Bold, 21, q.x + 20, q.y + q.h - 42, px - q.x - 34, hex(0xffffff), system_parameter("const.product.name", "Harbor"));
    text_in(Medium, 14, q.x + 20, q.y + q.h - 20, px - q.x - 34, hex(0xffffff, .88f), "Harbor OS 1.0");
    shine(ID(1), q, 26, hex(0xffffff, .7f));
    if (button(ID(1), r)) go(page_about);
}

static const char *percent(float v)
{
    static char t[4][16];
    static int n;
    char *s = t[n++ & 3];
    snprintf(s, 16, "%d%%", (int)(v * 100 + .5f));
    return s;
}

static const char *link_name() { return phone.wifi ? "Wi-Fi" : phone.cell ? "Cellular" : "Offline"; }
static const char *battery_text() { return phone.battery < 0 ? "Unknown" : percent((float)phone.battery / 100); }

static void main_page()
{
    Page p = page_begin(ID(0), scrolls[0], names[0], false, 0);
    phone_card(p);
    static const int groups[3][4] = { { page_network, page_display, page_sound, 0 }, { page_motion, page_battery, page_storage, 0 }, { page_system, page_about, 0, 0 } };
    static const char *const speeds[3] = { "Relaxed", "Standard", "Quick" };
    char count[32];
    snprintf(count, sizeof count, "%d services", nservices);
    for (const auto &group : groups) {
        int n = 0;
        while (n < 4 && group[n]) n++;
        card_begin(p, 58 * (float)n);
        for (int i = 0; i < n; i++) {
            int g = group[i];
            const char *v = g == page_network ? link_name() : g == page_display ? lights[choice.light] : g == page_sound ? percent(phone.volume) : g == page_motion ? speeds[choice.speed]
                : g == page_battery ? battery_text() : g == page_system ? count : nullptr;
            if (row(p, ID(8 + g), signs[g], hex(colors[g]), names[g], v, !i)) go(g);
        }
        card_end(p);
    }
    page_end(p);
    page_top(p, names[0], false);
}

static void heading(Page &p, const char *s) { text(Bold, 16, p.x + 18, p.y + 31, theme.text, s); p.y += 46; }

static void display_page(Page &p)
{
    float w = (p.wide - 32 - 4 * 8) / 5, h = w * 2;
    card_begin(p, 46 + h + 40);
    heading(p, "Light");
    for (int i = 0; i < 5; i++) {
        int c = i == 0 ? 4 : i - 1;                     /* the clock first */
        Rect r = { p.x + 16 + (w + 8) * (float)i, p.y, w, h };
        uint32_t id = ID(30 + i);
        float k = pressed(id);
        Rect q = r.scaled(1 - .05f * k);
        scene_in(q, 13, palettes[light_for(c)], { 0, 0, W, W * 2 }, 1);
        if (choice.light == c) ring(q.inset(-3.5f), 16.5f, 2, theme.accent);
        shine(id, q, 13, hex(0xffffff));
        if (c == 4) symbol(sym_clock, { q.mx(), q.my() - 8 }, 26, hex(0xffffff));
        text(Medium, 12.5f, r.mx(), r.y + h + 21, theme.text, lights[c], Center);
        if (button(id, { r.x, r.y, r.w, r.h + 28 }) && choice.light != c) { choice.light = c; choices_changed(); buzz("light"); }
    }
    p.y += h + 40;
    card_end(p);
    note(p, choice.light == 4 ? "The sun follows your clock: dawn from 5, midday from 9, dusk from 17, night from 21." : "The sun stays there until you choose another time.");
    card_begin(p, 46 + 46 + 18);
    heading(p, "Brightness");
    page_level(p, ID(36), sym_sun, "brightness", phone.brightness);
    p.y += 18;
    card_end(p);
    card_begin(p, 46 + 46 + 18);
    heading(p, "Apps");
    static const char *const looks[3] = { "Automatic", "Light", "Dark" };
    int was = choice.look;
    choice.look = choices({ p.x + 16, p.y, p.wide - 32, 46 }, ID(37), looks, 3, choice.look);
    if (choice.look != was) choices_changed();
    p.y += 64;
    card_end(p);
    card_begin(p, 56 * 3);
    bool a = toggle(p, ID(40), "Light effects", choice.effects, true), b = toggle(p, ID(41), "Light moves with the phone", choice.tilt, false),
         c = toggle(p, ID(42), "Keep the screen on", choice.awake, false);
    if (a || b || c) choices_changed();
    card_end(p);
    note(p, "Light effects bend what is behind the glass at its edges, and send ripples over the water.");
}

static void motion_page(Page &p)
{
    card_begin(p, 46 + 46 + 18);
    heading(p, "Animation speed");
    static const char *const speeds[3] = { "Relaxed", "Standard", "Quick" };
    int was = choice.speed;
    choice.speed = choices({ p.x + 16, p.y, p.wide - 32, 46 }, ID(44), speeds, 3, choice.speed);
    if (choice.speed != was) choices_changed();
    p.y += 64;
    card_end(p);
    card_begin(p, 46 + 58 * 2);
    heading(p, "Navigation buttons");
    for (int i = 0; i < 2; i++) {
        Rect r = { p.x, p.y, p.wide, 58 };
        shine(ID(48 + i), r.inset(4), 18, with(theme.accent, .42f));
        const Symbol keys[3] = { sym_back, sym_home, sym_recents };
        for (int k = 0; k < 3; k++) symbol(keys[i ? 2 - k : k], { r.x + 34 + 56 * (float)k, r.my() }, 22, theme.text);
        bool on = choice.back_right == (i == 1);
        if (on) { box({ r.x + r.w - 42, r.my() - 12, 24, 24 }, 12, theme.accent); symbol(sym_check, { r.x + r.w - 30, r.my() }, 15, theme.on_accent); }
        else ring({ r.x + r.w - 42, r.my() - 12, 24, 24 }, 12, 1.6f, with(theme.text, .28f));
        if (!i) box({ p.x + 18, p.y + 58, p.wide - 36, .6f }, 0, theme.line);
        if (button(ID(48 + i), r) && !on) { choice.back_right = i; choices_changed(); buzz("light"); }
        p.y += 58;
    }
    card_end(p);
}

static void sound_page(Page &p)
{
    card_begin(p, 46 + 46 + 18);
    heading(p, "Volume");
    page_level(p, ID(50), sym_sound, "volume", phone.volume);
    p.y += 18;
    card_end(p);
    card_begin(p, 56);
    if (toggle(p, ID(51), "Vibrate when I press buttons", choice.buzz, true)) choices_changed();
    card_end(p);
}

static void network_page(Page &p)
{
    bool on = phone.wifi || phone.cell;
    card_begin(p, on ? 74 + 50 : 74);
    box({ p.x + 16, p.y + 16, 42, 42 }, 21, hex(on ? colors[page_network] : 0x7d8896));
    symbol(on ? phone.wifi ? sym_wifi : sym_cell : sym_nowifi, { p.x + 37, p.y + 37 }, 25, hex(0xffffff));
    text(Bold, 17, p.x + 74, p.y + 34, theme.text, link_name());
    text(Regular, 14, p.x + 74, p.y + 53, theme.quiet, on ? "Connected" : "Turn on Wi-Fi or cellular in iOS Settings");
    p.y += 74;
    if (on) fact(p, "Address", phone.address[0] ? phone.address : "Unknown", false);
    card_end(p);
    note(p, "Harbor OS uses this iPhone\u2019s connection. Only iOS can switch it on or off.");
}

static void battery_page(Page &p)
{
    card_begin(p, 122 + 50);
    float x = p.x + 18 + text(Large, 46, p.x + 16, p.y + 58, theme.text, phone.battery < 0 ? "0%" : battery_text());
    text(Medium, 15, x + 10, p.y + 57, theme.quiet, phone.battery < 0 ? "Unknown" : phone.charging ? phone.battery >= 100 ? "Charged" : "Charging" : "On battery");
    Rect r = { p.x + 18, p.y + 82, p.wide - 36, 16 };
    box(r, 8, theme.soft);
    if (phone.battery > 0) { r.w = fmaxf(16, r.w * (float)phone.battery / 100); box(r, 8, phone.battery < 20 && !phone.charging ? theme.warn : hex(0x2fb457)); }
    p.y += 122;
    fact(p, "Low Power Mode", phone.low_power ? "On" : "Off", false);
    card_end(p);
    note(p, "OpenHarmony\u2019s services run on this phone\u2019s own processor, so they use some battery while Harbor is open. iOS pauses them when you leave.");
}

static const char *megabytes(long mb)
{
    static char t[4][32];
    static int n;
    char *s = t[n++ & 3];
    if (mb >= 1000) snprintf(s, 32, "%.1f GB", (double)mb / 1000); else snprintf(s, 32, "%ld MB", mb);
    return s;
}

static void storage_page(Page &p)
{
    card_begin(p, 46 + 100);
    heading(p, "Memory");
    fact(p, "In use", megabytes(phone.used), false);
    fact(p, "iOS allows this much more", megabytes(phone.left), false);
    card_end(p);
    card_begin(p, 46 + 100);
    heading(p, "Storage");
    fact(p, "Harbor OS", megabytes(phone.app_mb), false);
    fact(p, "Free on this iPhone", megabytes(phone.free_mb), false);
    card_end(p);
}

static void system_page(Page &p)
{
    char n[24];
    snprintf(n, sizeof n, "%d", nservices);
    card_begin(p, 80 + 100);
    float x = p.x + 18 + text(Large, 46, p.x + 16, p.y + 58, theme.text, n);
    text(Medium, 15, x + 10, p.y + 57, theme.quiet, "services running");
    p.y += 80;
    fact(p, "Version", system_parameter("const.product.software.version", "OpenHarmony 7.0"), false);
    fact(p, "API level", system_parameter("const.ohos.apiversion", "26"), false);
    card_end(p);
    if (wide_button(p, ID(60), "Restart Harbor OS", false)) set_device("power", "restart");
    card_begin(p, 46 + 50 * (float)nservices);
    heading(p, "Running services");
    for (int i = 0; i < nservices; i++) {
        char t[24];
        snprintf(t, sizeof t, services[i].threads == 1 ? "1 thread" : "%d threads", services[i].threads);
        fact(p, services[i].name, t, false);
    }
    card_end(p);
}

static void about_page(Page &p)
{
    card_begin(p, 46 + 250);
    heading(p, "Harbor OS");
    fact(p, "Device name", system_parameter("const.product.name", "Harbor"), false);
    fact(p, "Harbor OS", "1.0", false);
    fact(p, "Powered by", system_parameter("const.product.software.version", "OpenHarmony 7.0"), false);
    fact(p, "API level", system_parameter("const.ohos.apiversion", "26"), false);
    fact(p, "Kind of device", system_parameter("const.product.devicetype", "phone"), false);
    card_end(p);
    card_begin(p, 46 + 100);
    heading(p, "What it runs on");
    fact(p, "Phone", phone.model[0] ? phone.model : "Unknown", false);
    fact(p, "iOS", phone.ios[0] ? phone.ios : "Unknown", false);
    card_end(p);
    note(p, "Harbor OS runs on OpenHarmony, the open-source system. It is not made by Huawei or Apple.");
}

void settings_draw(float bottom)
{
    slide.step(dt);
    float t = slide.value;
    State was = now;
    bool live = was.live;
    if (t < .999f) {
        now.live = live && !open_page;
        enter(-W * .24f * t, 0, 1);
        main_page();
        now = was;
        if (t > .001f) box({ 0, 0, W, H }, 0, { 0, 0, 0, .16f * t });
    }
    if (t > .001f && shown_page) {
        now.live = live && open_page;
        enter(W * (1 - t), 0, 1);
        glow({ 0, H / 2 }, H * .7f, { 0, 0, 0, .10f * t * (1 - t) * 4 });
        Page p = page_begin(ID(3), scrolls[shown_page], names[shown_page], true, bottom);
        switch (shown_page) {
        case page_network: network_page(p); break;
        case page_display: display_page(p); break;
        case page_sound: sound_page(p); break;
        case page_motion: motion_page(p); break;
        case page_battery: battery_page(p); break;
        case page_storage: storage_page(p); break;
        case page_system: system_page(p); break;
        case page_about: about_page(p); break;
        }
        page_end(p);
        page_top(p, names[shown_page], true);
        if (page_back(p)) settings_back();
        now = was;
    }
}

/* ---- the System log ---- */

static Scroll log_scroll;
static char *log_text;
static double log_read = -10, copied = -10;
#ifndef PLACES
#define PLACES ""
#endif

void log_draw(float bottom)
{
    if (clock_now - log_read > 1) {
        if (!log_text) log_text = (char *)malloc(200000);
        if (log_text && !read_file(PLACES "/data/log/harbor/boot.txt", log_text, 200000)) snprintf(log_text, 100, "Nothing has been written down yet.");
        log_read = clock_now;
    }
    Page p = page_begin(ID(70), log_scroll, "System log", false, bottom);
    char n[48];
    snprintf(n, sizeof n, "%d", nservices);
    card_begin(p, 100);
    fact(p, "Services running", n, true);
    fact(p, "System", system_parameter("const.product.software.version", "OpenHarmony 7.0"), false);
    card_end(p);
    bool done = clock_now - copied < 2;
    if (wide_button(p, ID(71), done ? "Copied" : "Copy the log", true)) { set_device("copy", "log"); copied = clock_now; buzz("soft"); }
    /* The end of it, the newest at the bottom. */
    const char *s = log_text ? log_text : "";
    size_t len = strlen(s);
    if (len > 9000) { s += len - 9000; const char *nl = strchr(s, '\n'); if (nl) s = nl + 1; }
    float top = p.y;
    int lines = wrap(Regular, 11.5f, p.x + 16, p.y + 26, p.wide - 32, 16, theme.text, s, false);
    card_begin(p, 32 + 16 * (float)lines);
    /* Only the lines that show are drawn. */
    float y = top + 26;
    while (*s) {
        const char *e = strchr(s, '\n');
        char one[600];
        size_t k = e ? (size_t)(e - s) : strlen(s);
        if (k > 599) k = 599;
        memcpy(one, s, k);
        one[k] = 0;
        bool bad = strstr(one, "[ERROR]") || !strncmp(one, "[E]", 3) || !strncmp(one, "[F]", 3) || strstr(one, "by signal");
        int l = k ? wrap(Regular, 11.5f, 0, 0, p.wide - 32, 16, theme.text, one, false) : 1;
        if (y > -40 - 16 * (float)l && y < H + 20 && k) wrap(Regular, 11.5f, p.x + 16, y, p.wide - 32, 16, bad ? theme.warn : theme.text, one);
        y += 16 * (float)(l ? l : 1);
        if (!e) break;
        s = e + 1;
    }
    p.y += 32 + 16 * (float)lines;
    card_end(p);
    page_end(p);
    page_top(p, "System log", false);
}
