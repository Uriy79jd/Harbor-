/* Settings and the System log. */
#include "apps.h"
#include <stdlib.h>

enum { page_main, page_network, page_display, page_sound, page_motion, page_battery, page_storage, page_system, page_about, page_lock, page_keyboard, pages };
static const char *const names[pages] = { "Settings", "Network", "Display and wallpaper", "Sound and touch", "Animations and keys", "Battery", "Storage and memory", "OpenHarmony", "About phone", "Lock screen and passcode", "Keyboard" };
static const Symbol signs[pages] = { sym_gear, sym_wifi, sym_sun, sym_sound, sym_windows, sym_battery, sym_storage, sym_chip, sym_info, sym_lock, sym_pencil };
static const uint32_t colors[pages] = { 0, 0x1b7cf2, 0xf79a1c, 0xe8478b, 0x7a5af0, 0x2fb457, 0x11a3b5, 0x3b4a6b, 0x7d8896, 0x1f9d8a, 0x5b6472 };
static const char *const lights[wallpapers] = { "Dawn", "Tide", "Ember", "Night", "Automatic", "Iris", "Fern", "Photo" };
static int open_page, shown_page;
static Spring slide(0, .42f, .90f, .0008f);
static Scroll scrolls[pages];
static char new_code[8], first_code[8];
static bool setting_code;
static Spring code_shake(0, .3f, .18f);
#define ID(n) (0x1000u + (uint32_t)(n) * 16)

void settings_open(int page) { open_page = page; if (page) shown_page = page; slide.snap(page ? 1 : 0); }

bool settings_back()
{
    if (!open_page) return false;
    if (setting_code) { setting_code = false; return true; }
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
    bool sea_was = light.sea;
    light.sea = true;
    scene_in(q, 26, c, part, 1);
    light.sea = sea_was;
    float ph = q.h * .76f, pw = ph * .475f, px = q.x + q.w - pw - 34, py = q.y + (q.h - ph) / 2, map = W / q.w / now.s;
    Light was = light;
    light.palette = c;
    light.sea = true;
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
    static const int groups[3][5] = { { page_network, page_display, page_sound, page_lock, 0 }, { page_keyboard, page_motion, page_battery, page_storage, 0 }, { page_system, page_about, 0, 0, 0 } };
    static const char *const speeds[3] = { "Relaxed", "Standard", "Quick" };
    char count[32];
    snprintf(count, sizeof count, "%d services", nservices);
    for (const auto &group : groups) {
        int n = 0;
        while (n < 4 && group[n]) n++;
        card_begin(p, 54 * (float)n);
        for (int i = 0; i < n; i++) {
            int g = group[i];
            const char *v = g == page_network ? link_name() : g == page_display ? lights[choice.light] : g == page_sound ? percent(phone.volume) : g == page_motion ? speeds[choice.speed]
                : g == page_battery ? battery_text() : g == page_system ? count : g == page_lock ? choice.pass[0] ? "On" : "No passcode" : nullptr;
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
    static const int shown[8] = { 4, 0, 1, 2, 3, 5, 6, 7 };
    float w = (p.wide - 32 - 3 * 10) / 4, h = w * 1.9f, row_h = h + 32;
    card_begin(p, 46 + row_h * 2 + 4);
    heading(p, "Wallpaper");
    for (int i = 0; i < 8; i++) {
        int c = shown[i];
        Rect r = { p.x + 16 + (w + 10) * (float)(i % 4), p.y + row_h * (float)(i / 4), w, h };
        if (r.y > H || r.y + r.h < 0) continue;
        uint32_t id = ID(30) + (uint32_t)i;
        Rect q = r.scaled(1 - .04f * pressed(id));
        float photo = light.photo;
        light.photo = c == wall_photo;
        scene_in(q, 16, palettes[light_for(c)], { 0, 0, W, W * 1.9f }, 1);
        light.photo = photo;
        if (choice.light == c) ring(q.inset(-3.5f), 19.5f, 2.2f, theme.accent);
        shine(id, q, 16, hex(0xffffff));
        if (c == wall_clock) symbol(sym_clock, { q.mx(), q.my() }, 26, hex(0xffffff));
        if (c == wall_photo) symbol(sym_picture, { q.mx(), q.my() }, 26, hex(0xffffff));
        text(choice.light == c ? Bold : Regular, 12.5f, r.mx(), r.y + h + 19, theme.text, lights[c], Center);
        if (button(id, r)) {
            buzz("light");
            char t[4];
            if (c == wall_photo && !read_file(HOMES "wallpaper.jpg", t, sizeof t)) open_app(app_gallery);
            else if (choice.light != c) { choice.light = c; choices_changed(); }
        }
    }
    p.y += row_h * 2 + 4;
    card_end(p);
    note(p, "Automatic follows your clock: dawn from 5, tide from 9, ember from 17, night from 21. To use a photo, open it in Gallery.");
    card_begin(p, 46 + 46 + 18);
    heading(p, "Brightness");
    page_level(p, ID(36), sym_sun, "brightness", phone.brightness);
    p.y += 18;
    card_end(p);
    card_begin(p, 46 + 46 + 18);
    heading(p, "Size of everything");
    static const char *const sizes[3] = { "Small", "Standard", "Large" };
    int size = choices({ p.x + 16, p.y, p.wide - 32, 44 }, ID(120), sizes, 3, choice.size);
    p.y += 64;
    card_end(p);
    static double size_at;
    static int size_next;
    if (size != choice.size && !size_at) { size_next = size; size_at = clock_now + .02; }
    if (size_at && clock_now > size_at) { size_at = 0; choice.size = size_next; choices_changed(); }
    card_begin(p, 46 + 46 + 18);
    heading(p, "Apps");
    static const char *const looks[3] = { "Automatic", "Light", "Dark" };
    int was = choice.look;
    choice.look = choices({ p.x + 16, p.y, p.wide - 32, 46 }, ID(37), looks, 3, choice.look);
    if (choice.look != was) choices_changed();
    p.y += 64;
    card_end(p);
    card_begin(p, 56 * 3);
    bool a = toggle(p, ID(40), "Light effects", choice.effects, true), b = toggle(p, ID(41), "Wallpaper moves with the phone", choice.tilt, false),
         c = toggle(p, ID(42), "Keep the screen on", choice.awake, false);
    if (a || b || c) choices_changed();
    card_end(p);
    note(p, "Light effects bend what is behind the glass, and let sparks follow your finger.");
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

static void lock_page(Page &p)
{
    card_begin(p, 56);
    bool on = choice.pass[0];
    if (toggle(p, ID(80), "Passcode", on, true)) {
        if (on) { setting_code = true; new_code[0] = first_code[0] = 0; } else pass_set(nullptr);
    }
    card_end(p);
    if (choice.pass[0]) {
        if (wide_button(p, ID(81), "Change passcode", false)) { setting_code = true; new_code[0] = first_code[0] = 0; }
    }
    if (wide_button(p, ID(82), "Lock now", true)) lock_now();
    note(p, "Hold a finger on the lock screen to open Harbor OS. With a passcode, it asks for six digits, also when you come back from iOS. The passcode only locks Harbor OS, not your iPhone.");
}

/* Twice the same six digits. */
static void draw_new_code()
{
    static const char *more;
    static double more_at;
    box({ 0, 0, W, H }, 0, theme.page);
    hot(ID(83), { 0, 0, W, H }, hot_wall);
    code_shake.step(dt);
    if (code_shake.moving()) keep_moving = true;
    int n = (int)strlen(new_code), hit = pass_pad(ID(84), H * .5f - 285, first_code[0] ? "Enter it again" : "Choose a passcode", clock_now - more_at < 4 ? more : first_code[0] ? "To be sure" : "Six digits you will remember", n, code_shake.value, "Cancel", true);
    if (hit == 11) setting_code = false;
    else if (hit == 10) { if (n) new_code[n - 1] = 0; }
    else if (hit >= 0 && n < 6) {
        new_code[n] = (char)('0' + hit);
        new_code[++n] = 0;
        if (n == 6) {
            if (!first_code[0]) strcpy(first_code, new_code);
            else if (!strcmp(first_code, new_code)) { pass_set(new_code); setting_code = false; buzz("soft"); burst(press_at, 26, 260); }
            else { first_code[0] = 0; more = "They were not the same. Start again."; more_at = clock_now; code_shake.value = 1; code_shake.target = 0; code_shake.speed = 900; buzz("soft"); }
            new_code[0] = 0;
        }
    }
}

static char try_text[200];
static Field try_field = { try_text, sizeof try_text, 0, 0 };
static bool trying;
static void keyboard_page(Page &p)
{
    card_begin(p, 56);
    if (toggle(p, ID(90), "Correct words as I type", choice.correct, true)) choices_changed();
    card_end(p);
    Rect r = { p.x, p.y, p.wide, 54 };
    card_begin(p, 54);
    bool tapped;
    field_line(try_field, ID(91), { r.x + 18, r.y, r.w - 36, r.h }, "Try it here", trying, tapped);
    if (tapped) { trying = true; keyboard_show(); }
    if (trying && open_page == page_keyboard) { keyboard_for(&try_field, type_line, "done"); if (keyboard_entered()) trying = false; }
    p.y += 54;
    card_end(p);
    if (wide_button(p, ID(92), "Forget learned words", false)) { keyboard_forget(); remove(HOMES "learned"); remove(HOMES "emoji"); buzz("soft"); }
    note(p, "The keyboard learns the words you write and offers them. What it learns stays on this phone. A word it corrected comes back when you press delete.");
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

void settings_closed() { settings_open(0); setting_code = trying = false; }

void settings_draw()
{
    const float bottom = 0;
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
        case page_lock: lock_page(p); break;
        case page_keyboard: keyboard_page(p); break;
        }
        page_end(p);
        page_top(p, names[shown_page], true);
        if (page_back(p)) settings_back();
        now = was;
    }
    if (setting_code) draw_new_code();
}

/* ---- the System log ---- */

static Scroll log_scroll;
static char *log_text;
static double log_read = -10, copied = -10;

void log_draw()
{
    const float bottom = 0;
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

/* ---- all of them ---- */

void gallery_draw(); bool gallery_back(); void gallery_closed();
void browser_draw(); bool browser_back(); void browser_closed();
void notes_draw(); bool notes_back(); void notes_closed();
void calculator_draw(); void clock_draw(); void calendar_draw(); bool calendar_back();
void files_draw(); bool files_back(); void files_closed();
void terminal_draw(); void terminal_closed();
void camera_draw(); void camera_closed();

const App app[apps] = {
    { "Settings", hex(0x5d6878), settings_draw, settings_back, settings_closed },
    { "Gallery", hex(0xc0609a), gallery_draw, gallery_back, gallery_closed },
    { "Browser", hex(0x1a72ee), browser_draw, browser_back, browser_closed },
    { "Notes", hex(0xf5b417), notes_draw, notes_back, notes_closed },
    { "Calculator", hex(0xd8dde4), calculator_draw, nullptr, nullptr },
    { "Clock", hex(0x23282f), clock_draw, nullptr, nullptr },
    { "Calendar", hex(0xffffff), calendar_draw, calendar_back, nullptr },
    { "Files", hex(0x2b86f0), files_draw, files_back, files_closed },
    { "Terminal", hex(0x14181d), terminal_draw, nullptr, terminal_closed },
    { "System log", hex(0x05999b), log_draw, nullptr, nullptr },
    { "Camera", hex(0x3a3f47), camera_draw, nullptr, camera_closed },
};
