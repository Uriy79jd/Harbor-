/* Notes: a list, and a page to write on. Each note is a file in /data/harbor/notes. */
#include "apps.h"
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FOLDER HOMES "notes"
static const Color gold = hex(0xe0a100);
struct Note { long id; time_t when; char title[80], more[100]; };
static Note notes[200];
static int nnotes = -1;
static Scroll list_scroll, page_scroll;
static char *paper;
enum { paper_cap = 60000 };
static Field body;
static long open_id;                                    /* 0: the list */
static bool writing, asking_delete, fresh;
static double saved_at;
static int saved_len;
static unsigned saved_mark;
static Spring turn(0, .42f, .92f, .0008f);
static char find_text[60];
static Field find = { find_text, sizeof find_text, 0, 0 };
static bool finding;

static unsigned mark_of(const char *s) { unsigned h = 2166136261u; for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return h; }
static void path_of(char out[128], long id) { snprintf(out, 128, FOLDER "/%ld.txt", id); }
static int newer(const void *a, const void *b) { const Note *x = (const Note *)a, *y = (const Note *)b; return x->when < y->when ? 1 : x->when > y->when ? -1 : x->id < y->id ? 1 : -1; }

static void look()
{
    nnotes = 0;
    mkdir(HOMES, 0700);
    mkdir(FOLDER, 0700);
    DIR *d = opendir(FOLDER);
    if (!d) return;
    static char t[4000];
    for (dirent *e; (e = readdir(d)) && nnotes < 200;) {
        long id = atol(e->d_name);
        if (id <= 0) continue;
        char path[128];
        path_of(path, id);
        struct stat s;
        if (stat(path, &s) || !read_file(path, t, sizeof t)) continue;
        if (find.len && !strcasestr(t, find_text)) continue;
        Note &n = notes[nnotes++];
        n = Note();
        n.id = id;
        n.when = s.st_mtime;
        const char *p = t + strspn(t, "\n ");
        size_t k = strcspn(p, "\n");
        snprintf(n.title, sizeof n.title, "%.*s", (int)fminf((float)k, 76), p);
        p += k;
        p += strspn(p, "\n ");
        snprintf(n.more, sizeof n.more, "%.*s", (int)fminf((float)strcspn(p, "\n"), 96), p);
    }
    closedir(d);
    qsort(notes, (size_t)nnotes, sizeof *notes, newer);
}

static void keep(bool now_)
{
    if (!open_id || !paper) return;
    if (!now_ && clock_now - saved_at < 1.2) return;
    saved_at = clock_now;
    unsigned m = mark_of(paper);
    if (m == saved_mark && saved_len == body.len) return;
    char path[128];
    path_of(path, open_id);
    if (strspn(paper, " \n") == strlen(paper)) unlink(path); else write_file(path, paper, (size_t)body.len);
    saved_mark = m;
    saved_len = body.len;
}

static void open_note(long id)
{
    if (!paper) { paper = (char *)calloc(1, paper_cap); body = { paper, paper_cap, 0, 0 }; }
    paper[0] = 0;
    char path[128];
    path_of(path, id);
    read_file(path, paper, paper_cap);
    body.len = body.caret = (int)strlen(paper);
    saved_mark = mark_of(paper);
    saved_len = body.len;
    open_id = id;
    page_scroll = Scroll();
    asking_delete = finding = false;
    turn.aim(1, .42f * pace, .92f);
}

void notes_new() { keep(true); open_note((long)time(nullptr)); writing = fresh = true; keyboard_show(); }

static void leave() { keep(true); writing = asking_delete = false; open_id = 0; turn.aim(0, .40f * pace, .94f); look(); }

bool notes_back()
{
    if (asking_delete) { asking_delete = false; return true; }
    if (open_id) { leave(); return true; }
    if (finding) { finding = false; if (find.len) { field_set(find, ""); look(); } return true; }
    return false;
}

void notes_closed() { keep(true); writing = finding = false; open_id = 0; turn.snap(0); }

void erase_everything()
{
    open_id = 0;
    writing = false;
    look();
    for (int i = 0; i < nnotes; i++) { char path[128]; path_of(path, notes[i].id); unlink(path); }
    unlink(HOMES "learned");
    unlink(HOMES "emoji");
    unlink(HOMES "events");
    nnotes = -1;
}

static void when_words(char *out, size_t cap, time_t w)
{
    long off = 0;
    char t[64];
    if (device("clock", t, sizeof t)) off = atol(t);
    time_t n = time(nullptr) + off;
    w += off;
    tm a, b;
    gmtime_r(&n, &a);
    gmtime_r(&w, &b);
    static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    long past = (long)(n / 86400 - w / 86400);
    Clock c = tell_time();
    if (past <= 0) { if (c.is24) snprintf(out, cap, "%02d:%02d", b.tm_hour, b.tm_min); else snprintf(out, cap, "%d:%02d %s", (b.tm_hour + 11) % 12 + 1, b.tm_min, b.tm_hour < 12 ? "AM" : "PM"); }
    else if (past == 1) snprintf(out, cap, "Yesterday");
    else if (past < 7) snprintf(out, cap, "%s", days[b.tm_wday]);
    else snprintf(out, cap, "%d/%d/%02d", b.tm_mon + 1, b.tm_mday, b.tm_year % 100);
}

static void draw_list()
{
    if (nnotes < 0) look();
    Page p = page_begin(0x5000, list_scroll, "Notes", false, 0);
    Rect f = { p.x, p.y, p.wide, 42 };
    box(f, 21, theme.soft);
    symbol(sym_search, { f.x + 22, f.my() }, 18, theme.quiet);
    bool tapped;
    int had = find.len;
    unsigned old = mark_of(find_text);
    field_line(find, 0x5004, { f.x + 40, f.y, f.w - 56, f.h }, "Search", finding, tapped);
    if (tapped) { finding = true; keyboard_show(); }
    if (finding) { keyboard_for(&find, type_line, "search"); if (keyboard_entered()) finding = false; }
    static unsigned seen;
    if (old != seen || had != find.len) { seen = old; look(); }
    p.y += 42 + 18;
    /* By age, as one remembers them. */
    long off = 0;
    char t[128];
    if (device("clock", t, sizeof t)) off = atol(t);
    long today = (long)((time(nullptr) + off) / 86400);
    static const char *const ages[4] = { "Today", "Yesterday", "Previous 7 days", "Earlier" };
    for (int age = 0, i = 0; age < 4; age++) {
        int from = i;
        while (i < nnotes) { long past = today - (long)((notes[i].when + off) / 86400); int a = past <= 0 ? 0 : past == 1 ? 1 : past < 8 ? 2 : 3; if (a != age) break; i++; }
        if (i == from) continue;
        text(Bold, 19, p.x + 6, p.y + 20, theme.text, ages[age]);
        p.y += 34;
        card_begin(p, 68 * (float)(i - from));
        for (int k = from; k < i; k++) {
            const Note &n = notes[k];
            Rect r = { p.x, p.y, p.wide, 68 };
            uint32_t id = 0x5100 + (uint32_t)k;
            if (r.y < H && r.y + r.h > 0) {
                shine(id, r.inset(4), 18, with(gold, .45f));
                if (k > from) box({ r.x + 18, r.y, r.w - 18, .6f }, 0, theme.line);
                text_in(Bold, 16.5f, r.x + 18, r.y + 29, r.w - 36, theme.text, n.title[0] ? n.title : "New note");
                when_words(t, sizeof t, n.when);
                float w = text(Regular, 14.5f, r.x + 18, r.y + 51, theme.text, t);
                text_in(Regular, 14.5f, r.x + 28 + w, r.y + 51, r.w - 46 - w, theme.quiet, n.more[0] ? n.more : "No more text");
            }
            if (button(id, r)) { open_note(n.id); writing = fresh = false; }
            p.y += 68;
        }
        card_end(p);
        p.y += 8;
    }
    if (!nnotes) {
        icon_draw(app_notes, { W / 2, H * .42f }, 96, .9f);
        text(Bold, 20, W / 2, H * .42f + 84, theme.text, find.len ? "No matching notes" : "No notes yet", Center);
        if (!find.len) text(Regular, 15.5f, W / 2, H * .42f + 108, theme.quiet, "Write the first one with the button below.", Center);
    }
    p.y += 70;
    page_end(p);
    page_top(p, "Notes", false);
    if (!finding) {
        Rect b = { W - p.x - 60, nav_top - 74, 60, 60 };
        behind(b.inset(-34));
        Rect q = glass_button(0x5005, b, 30, control(30, 0).tint, true);
        symbol(sym_compose, { q.mx() + .5f, q.my() - .5f }, 27, gold);
        if (clicked(0x5005)) { buzz("light"); notes_new(); }
        if (nnotes) { snprintf(t, sizeof t, nnotes == 1 ? "1 note" : "%d notes", nnotes); text(Regular, 13, W / 2, b.my() + 5, theme.quiet, t, Center); }
    }
}

static void draw_page()
{
    static int starts[4000], nlines, nhead;
    static unsigned laid;
    static int laid_len = -1;
    static float laid_w;
    const float x = (W - fminf(W - 44, 600)) / 2, wide = W - 2 * x, big = 27, small = 17.5f, lead_big = 35, lead = 25.5f;
    box({ 0, 0, W, H }, 0, theme.dark ? theme.page : hex(0xffffff));
    unsigned m = mark_of(paper);
    if (m != laid || laid_len != body.len || laid_w != wide) {
        /* The first line is the title: it is set large. */
        laid = m; laid_len = body.len; laid_w = wide;
        char *nl = strchr(paper, '\n'), save = nl ? *nl : 0;
        if (nl) *nl = 0;
        nhead = nlines = lay_out(Bold, big, wide, paper, starts, 200);
        if (nl) {
            *nl = save;
            int first = (int)(nl - paper) + 1, n = lay_out(Regular, small, wide, nl + 1, starts + nlines, 4000 - nlines);
            for (int i = 0; i < n; i++) starts[nlines + i] += first;
            nlines += n;
        }
    }
    float top = safe_top + 62, low = fminf(nav_top, keyboard_top());
    hot(0x5003, { 0, top, W, H - top }, hot_scroll, &page_scroll);
    hot(0x5006, { 0, top, W, low - top }, hot_button);
    char t[64];
    when_words(t, sizeof t, open_id > 1000000 ? (time_t)open_id : time(nullptr));
    float y = top + 14 - page_scroll.y, caret_y = 0, caret_h = 0;
    text(Regular, 12.5f, W / 2, y, theme.quiet, t, Center);
    y += 14;
    bool tap = clicked(0x5006);
    float ty = (press_at.y - now.oy) / now.s, tx = (press_at.x - now.ox) / now.s - x;
    int put = -1;
    for (int i = 0; i < nlines; i++) {
        bool head = i < nhead;
        Face f = head ? Bold : Regular;
        float size = head ? big : small, tall = head ? lead_big : lead;
        int from = starts[i], to = i + 1 < nlines ? starts[i + 1] : body.len;
        const char *a = paper + from, *b = paper + to;
        while (b > a && b[-1] == '\n') b--;
        bool here = body.caret >= from && (body.caret < to || i == nlines - 1);
        if (y > -40 && y < H) {
            static char l[2000];
            size_t k = (size_t)(b - a) < sizeof l - 1 ? (size_t)(b - a) : sizeof l - 1;
            memcpy(l, a, k);
            l[k] = 0;
            text(f, size, x, y + tall * .74f, theme.text, l);
            if (here && writing) {
                keep_moving = true;
                float cx = width_to(f, size, a, paper + body.caret);
                if (fmod(clock_now, 1.06) < .62) box({ x + cx - 1, y + tall * .10f, 2.2f, tall * .80f }, 1.1f, gold);
            }
        }
        if (here) { caret_y = y; caret_h = tall; }
        if (tap && ty >= y && (ty < y + tall || i == nlines - 1)) {
            put = from;
            for (const char *q = a; q < b;) { const char *n = q; next(n); if ((width_to(f, size, a, q) + width_to(f, size, a, n)) / 2 > tx) break; put = (int)(n - paper); q = n; }
        }
        y += tall;
        if (head && i == nhead - 1) y += 6;
    }
    if (!body.len) text(Bold, big, x + 1, top + 28 + lead_big * .74f - page_scroll.y, with(theme.text, .28f), "Title");
    if (tap) { if (put >= 0) body.caret = put; writing = true; asking_delete = false; keyboard_show(); }
    page_scroll.most = fmaxf(0, y + page_scroll.y - low + 60);
    /* What is written stays in view. */
    static int followed;
    if (writing && !page_scroll.held && (followed != body.caret || keyboard_top() > nav_top - 200)) {
        if (caret_y + caret_h > low - 14) page_scroll.y += (caret_y + caret_h - low + 14) * fminf(1, dt * 14), keep_moving = true;
        else if (caret_y < top + 4 && page_scroll.y > 0) page_scroll.y = fmaxf(0, page_scroll.y - (top + 4 - caret_y) * fminf(1, dt * 14)), keep_moving = true;
        else followed = body.caret;
        page_scroll.v = 0;
    }
    if (writing) keyboard_for(&body, type_text, "return");
    keep(false);
    /* The bar. */
    Color sheet = theme.dark ? theme.page : hex(0xffffff);
    box({ 0, 0, W, safe_top + 14 }, 0, sheet);
    box({ 0, safe_top + 14, W, 52 }, 0, sheet, with(sheet, 0));
    behind({ 0, safe_top - 20, W, 110 });
    bool back, done = false, gone;
    top_button(0x5007, 38, sym_back, back);
    float right = -38;
    if (writing) { Rect q = glass_button(0x5008, { W + right - 22, safe_top + 9, 44, 44 }, 22, with(gold, .92f), true); symbol(sym_check, { q.mx(), q.my() }, 22, hex(0xffffff)); done = clicked(0x5008); right -= 54; }
    top_button(0x5009, right, sym_trash, gone);
    if (done) { writing = false; keep(true); buzz("light"); }
    if (gone) { asking_delete = true; writing = false; buzz("light"); }
    static Spring sheet_up(0, .36f, .86f);
    sheet_up.aim(asking_delete);
    sheet_up.step(dt);
    if (sheet_up.moving()) keep_moving = true;
    if (sheet_up.value > .01f) {
        float k = clamp01(sheet_up.value), w = fminf(W - 40, 360);
        box({ 0, 0, W, H }, 0, hex(0, .22f * k));
        Rect r = { (W - w) / 2, nav_top - 176 + (1 - sheet_up.value) * 240, w, 164 };
        behind(r.inset(-34));
        Lens g = control(34, 0);
        g.blur = 14;
        g.tint.a = .70f;
        lens(r, g);
        text(Bold, 17.5f, r.mx(), r.y + 38, theme.text, "Delete this note?", Center);
        text(Regular, 14.5f, r.mx(), r.y + 60, theme.quiet, "It cannot be brought back.", Center);
        float bw = (r.w - 44) / 2;
        behind(r);
        Rect a = glass_button(0x500a, { r.x + 16, r.y + 96, bw, 50 }, 25, with(theme.soft, theme.dark ? .3f : .12f), true), b = glass_button(0x500b, { r.x + 28 + bw, r.y + 96, bw, 50 }, 25, hex(0xe5372c, .92f), true);
        text(Bold, 16.5f, a.mx(), a.my() + 6, theme.text, "Keep", Center);
        text(Bold, 16.5f, b.mx(), b.my() + 6, hex(0xffffff), "Delete", Center);
        if (clicked(0x500a)) asking_delete = false;
        if (clicked(0x500b)) { char path[128]; path_of(path, open_id); unlink(path); paper[0] = 0; body.len = body.caret = 0; saved_len = 0; saved_mark = mark_of(""); buzz("soft"); leave(); }
    }
    if (back) leave();
}

void notes_draw()
{
    if (turn.step(dt)) keep_moving = true;
    float t = turn.value;
    State was = now;
    bool live = was.live;
    if (t < .999f) { now.live = live && !open_id; enter(-W * .24f * t, 0, 1); draw_list(); now = was; if (t > .001f) box({ 0, 0, W, H }, 0, hex(0, .16f * t)); }
    if (t > .001f && paper) { now.live = live && open_id; enter(W * (1 - t), 0, 1); glow({ 0, H / 2 }, H * .7f, hex(0, .4f * t * (1 - t))); draw_page(); now = was; }
}
