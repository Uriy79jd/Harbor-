/* What is on the round icons. All of it is drawn here; the size is the icon's width. */
#include "apps.h"

const Color white = { 1, 1, 1, 1 };

void icon_draw(int a, Vec m, float s, float o)
{
    if (o < .01f || s < 2) return;
    State was = now;
    enter(m.x, m.y, s / 64);
    now.alpha *= o;
    switch (a) {
    case app_settings:
        ring({ -23, -23, 46, 46 }, 23, 1.6f, hex(0xffffff, .30f));
        symbol(sym_gear, { 0, 1.2f }, 45, hex(0x20262e, .28f));
        symbol(sym_gear, { 0, 0 }, 45, white);
        ring({ -9.5f, -9.5f, 19, 19 }, 9.5f, 1.3f, hex(0x5d6878, .55f));
        break;
    case app_gallery: {
        /* A view: the evening sun over two hills. */
        Rect clip = now.clip;
        float cr = now.clip_radius;
        Rect c = { now.ox - 31.2f * now.s, now.oy - 31.2f * now.s, 62.4f * now.s, 62.4f * now.s };
        now.clip = c;
        now.clip_radius = 31.2f * now.s;
        box({ -32, -32, 64, 64 }, 0, hex(0x5a6bff), hex(0xffa27a));
        glow({ 9, -8 }, 34, hex(0xfff0c0, .75f));
        box({ 0, -17, 18, 18 }, 9, hex(0xfff6da));
        box({ -52, 3, 62, 62 }, 31, hex(0x7b4bd6), hex(0x47249c));
        box({ -8, 9, 64, 64 }, 32, hex(0xff6f8d), hex(0xb02d6e));
        now.clip = clip;
        now.clip_radius = cr;
        break;
    }
    case app_browser:
        /* The globe, lit from above. */
        box({ -19, -19, 38, 38 }, 19, white, hex(0xd4e8ff));
        ring({ -9.2f, -19, 18.4f, 38 }, 9.2f, 1.9f, hex(0x1a72ee));
        box({ -19, -.95f, 38, 1.9f }, 0, hex(0x1a72ee));
        box({ -.95f, -19, 1.9f, 38 }, 0, hex(0x1a72ee));
        box({ -16.6f, -10.2f, 33.2f, 1.7f }, .8f, hex(0x1a72ee, .75f));
        box({ -16.6f, 8.5f, 33.2f, 1.7f }, .8f, hex(0x1a72ee, .75f));
        break;
    case app_notes: {
        box({ -15, -19, 30, 38 }, 6, white, hex(0xf4f1e6));
        box({ -15, -19, 30, 9 }, 5, hex(0xffc83a));
        box({ -15, -14, 30, 4 }, 0, hex(0xffc83a));
        for (int i = 0; i < 4; i++) box({ -10, -4.5f + 5.6f * (float)i, i == 3 ? 11.f : 20.f, 1.7f }, .85f, hex(0x9a9384, .75f));
        line({ 17, 1 }, { 7.5f, 16 }, 5.2f, hex(0xef7c2f));
        line({ 7.5f, 16 }, { 6, 18.6f }, 2.4f, hex(0x4a3524));
        break;
    }
    case app_calculator: {
        box({ -16, -20, 32, 40 }, 7, hex(0x3b4047), hex(0x23262b));
        box({ -12, -16, 24, 9 }, 3, hex(0xbfe9dc));
        for (int y = 0; y < 3; y++) for (int x = 0; x < 3; x++) box({ -12 + 8.6f * (float)x, -3.6f + 7.4f * (float)y, 6.8f, 5.6f }, 2, x == 2 ? hex(0xff9a2e) : hex(0xe8ebef));
        break;
    }
    case app_clock: {
        Clock c = tell_time();
        box({ -24, -24, 48, 48 }, 24, white, hex(0xe6eaf0));
        for (int i = 0; i < 12; i++) { float t = (float)i / 12 * 6.2831853f; line({ 20.4f * sinf(t), -20.4f * cosf(t) }, { (i % 3 ? 19.4f : 17.4f) * sinf(t), -(i % 3 ? 19.4f : 17.4f) * cosf(t) }, i % 3 ? 1.1f : 1.8f, hex(0x20262e, i % 3 ? .45f : 1)); }
        float h = ((float)(c.hour % 12) + (float)c.minute / 60) / 12 * 6.2831853f, n = (float)c.minute / 60 * 6.2831853f;
        line({ 0, 0 }, { 11 * sinf(h), -11 * cosf(h) }, 3, hex(0x20262e));
        line({ 0, 0 }, { 16.5f * sinf(n), -16.5f * cosf(n) }, 2.2f, hex(0x20262e));
        box({ -2.6f, -2.6f, 5.2f, 5.2f }, 2.6f, hex(0xff5a36));
        break;
    }
    case app_calendar: {
        static const char *const days[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        Clock c = tell_time();
        char t[8];
        snprintf(t, sizeof t, "%d", c.day);
        text(Bold, 12, 0, -13, hex(0xf0412e), days[c.weekday], Center);
        text(Large, 34, 0, 16.5f, hex(0x1b2027), t, Center);
        break;
    }
    case app_files:
        box({ -19, -15, 17, 12 }, 4, hex(0xcfe6ff));
        box({ -19, -11, 38, 27 }, 5.5f, hex(0xcfe6ff));
        box({ -19, -6, 38, 22 }, 5.5f, white, hex(0xe3f0ff));
        box({ -6, 8.5f, 12, 2.6f }, 1.3f, hex(0x2b86f0, .55f));
        break;
    case app_terminal:
        line({ -13, -8 }, { -5, 0 }, 3.4f, hex(0x55f0a0));
        line({ -5, 0 }, { -13, 8 }, 3.4f, hex(0x55f0a0));
        box({ 1, 6.6f, 14, 3.4f }, 1.7f, white);
        break;
    case app_camera:
        box({ -20, -13, 40, 29 }, 8, white, hex(0xd9dee5));
        box({ -9, -18, 18, 9 }, 4, white);
        box({ -10.5f, -8.5f, 21, 21 }, 10.5f, hex(0x2a2e35));
        box({ -8, -6, 16, 16 }, 8, hex(0x4c7dff), hex(0x1b2f78));
        box({ -4.5f, -3.5f, 5, 5 }, 2.5f, hex(0xffffff, .75f));
        box({ 12, -8.5f, 4, 4 }, 2, hex(0xffb300));
        break;
    case app_log: symbol(sym_pulse, { 0, 0 }, 44, white); break;
    }
    now = was;
}
