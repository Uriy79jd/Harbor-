/* Files, Terminal, Gallery and the System log. */
#include "apps.h"
#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- Files ---- */

struct Entry { char name[120]; bool folder; long size; };
static Entry *entries;
static int nentries, more_entries;
static char where[600], reading[600];
static char *shown;                                     /* the text of the open file */
static size_t shown_size;
static Scroll file_scroll, text_scroll;
static int *line_at, nlines;

static int by_name(const void *a, const void *b) { const Entry *x = (const Entry *)a, *y = (const Entry *)b; return x->folder != y->folder ? (x->folder ? -1 : 1) : strcasecmp(x->name, y->name); }

static void size_words(char *out, size_t cap, long n)
{
    if (n < 1000) snprintf(out, cap, "%ld bytes", n); else if (n < 1000000) snprintf(out, cap, "%.1f KB", (double)n / 1e3); else if (n < 1000000000) snprintf(out, cap, "%.1f MB", (double)n / 1e6); else snprintf(out, cap, "%.1f GB", (double)n / 1e9);
}

static void enter_folder(const char *path)
{
    snprintf(where, sizeof where, "%s", path);
    file_scroll = Scroll();
    nentries = more_entries = 0;
    if (!*path) return;
    if (!entries) entries = (Entry *)malloc(800 * sizeof *entries);
    char full[800];
    snprintf(full, sizeof full, PLACES "%s", path);
    DIR *d = opendir(full);
    if (!d) return;
    for (dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (nentries == 800) { more_entries++; continue; }
        Entry &n = entries[nentries++];
        snprintf(n.name, sizeof n.name, "%s", e->d_name);
        struct stat s;
        char one[1000];
        snprintf(one, sizeof one, "%s/%s", full, e->d_name);
        bool ok = !stat(one, &s);
        n.folder = ok && S_ISDIR(s.st_mode);
        n.size = ok && S_ISREG(s.st_mode) ? (long)s.st_size : -1;
    }
    closedir(d);
    qsort(entries, (size_t)nentries, sizeof *entries, by_name);
}

void text_open(const char *path)
{
    char full[800];
    snprintf(full, sizeof full, PLACES "%s", path);
    free(shown);
    shown = whole_file(full, &shown_size, 400000);
    snprintf(reading, sizeof reading, "%s", path);
    text_scroll = Scroll();
    nlines = 0;
}

static bool is_text(const char *t, size_t n) { size_t odd = 0, k = n < 2000 ? n : 2000; for (size_t i = 0; i < k; i++) if (!t[i]) return false; else if ((unsigned char)t[i] < 9) odd++; return odd < 3; }

static void up_one() { char *s = strrchr(where, '/'); char t[600]; if (!s) return; if (s == where) { enter_folder(where[1] ? "/" : ""); return; } snprintf(t, sizeof t, "%.*s", (int)(s - where), where); enter_folder(strcmp(t, "/data") ? t : t); }

bool files_back()
{
    if (reading[0]) { reading[0] = 0; free(shown); shown = nullptr; return true; }
    if (where[0]) { static const char *const starts[] = { "/data/harbor", "/data/log", "/system", "/" }; for (const char *s : starts) if (!strcmp(where, s)) { enter_folder(""); return true; } up_one(); return true; }
    return false;
}
void files_closed() { reading[0] = where[0] = 0; free(shown); shown = nullptr; }

static void draw_text_file()
{
    const char *name = strrchr(reading, '/');
    Page p = page_begin(0x6000, text_scroll, "", true, 0);
    char t[80];
    if (!shown || !is_text(shown, shown_size)) {
        size_words(t, sizeof t, (long)shown_size);
        symbol(sym_page, { W / 2, H * .40f }, 74, theme.quiet);
        text(Bold, 18, W / 2, H * .40f + 66, theme.text, shown ? "This is not a text file" : "This file cannot be read", Center);
    } else {
        if (!nlines) { if (!line_at) line_at = (int *)malloc(20000 * sizeof(int)); nlines = lay_out(Regular, 13.5f, p.wide - 28, shown, line_at, 20000); }
        card_begin(p, 24 + 18.5f * (float)nlines);
        for (int i = (int)fmaxf(0, -p.y / 18.5f - 2); i < nlines; i++) {
            float y = p.y + 12 + 18.5f * (float)i;
            if (y > H) break;
            char l[500];
            int a = line_at[i], b = i + 1 < nlines ? line_at[i + 1] : (int)strlen(shown), n = b - a;
            if (n > 499) n = 499;
            memcpy(l, shown + a, (size_t)n);
            while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) n--;
            l[n] = 0;
            for (char *q = l; *q; q++) if (*q == '\t') *q = ' ';
            text(Regular, 13.5f, p.x + 14, y + 13.5f, theme.text, l);
        }
        p.y += 24 + 18.5f * (float)nlines;
        card_end(p);
    }
    page_end(p);
    page_top(p, name ? name + 1 : reading, true);
    if (page_back(p)) files_back();
}

void files_draw()
{
    if (reading[0]) { draw_text_file(); return; }
    const char *title = !where[0] ? "Files" : !where[1] ? "Everything" : strrchr(where, '/') + 1;
    Page p = page_begin(0x6010, file_scroll, title, where[0], 0);
    if (!where[0]) {
        static const struct { const char *name, *path, *what; Symbol s; uint32_t c; } starts[4] = {
            { "Harbor", "/data/harbor", "Notes, photos, settings", sym_folder_full, 0x2b86f0 }, { "Logs", "/data/log", "What the system wrote down", sym_lines, 0x05999b },
            { "OpenHarmony", "/system", "The system itself", sym_chip, 0x3b4a6b }, { "Everything", "/", "From the very top", sym_storage, 0x7d8896 } };
        card_begin(p, 54 * 4);
        for (int i = 0; i < 4; i++) if (row(p, 0x6030 + (uint32_t)i, starts[i].s, hex(starts[i].c), starts[i].name, nullptr, !i)) enter_folder(starts[i].path);
        card_end(p);
        note(p, "These are the real files that OpenHarmony runs from on this phone.");
        page_end(p);
        page_top(p, title, false);
        return;
    }
    char t[64], open[800] = "";
    snprintf(t, sizeof t, nentries == 1 ? "1 item" : "%d items", nentries + more_entries);
    text_in(Regular, 13, p.x + 18, p.y + 8, p.wide * .62f, theme.quiet, where);
    text(Regular, 13, p.x + p.wide - 18, p.y + 8, theme.quiet, t, Right);
    p.y += 22;
    if (nentries) card_begin(p, 50 * (float)nentries);
    for (int i = 0; i < nentries; i++) {
        const Entry &e = entries[i];
        Rect r = { p.x, p.y, p.wide, 50 };
        p.y += 50;
        if (r.y > H || r.y + 50 < 0) continue;
        uint32_t id = 0x6400 + (uint32_t)i;
        shine(id, r.inset(3), 18, with(theme.accent, .45f));
        if (i) box({ r.x + 56, r.y, r.w - 56, .6f }, 0, theme.line);
        symbol(e.folder ? sym_folder_full : sym_page, { r.x + 30, r.my() }, 25, e.folder ? hex(0x4a9df5) : theme.quiet);
        text_in(Regular, 16, r.x + 56, r.y + 30.5f, r.w - 56 - 100, theme.text, e.name);
        if (e.folder) symbol(sym_chevron, { r.x + r.w - 20, r.my() }, 15, with(theme.text, .28f));
        else if (e.size >= 0) { size_words(t, sizeof t, e.size); text(Regular, 13.5f, r.x + r.w - 16, r.y + 30, theme.quiet, t, Right); }
        if (button(id, r)) snprintf(open, sizeof open, "%c%s/%s", e.folder ? 'd' : 'f', where[1] ? where : "", e.name);
    }
    if (nentries) card_end(p); else text(Regular, 16, W / 2, H * .42f, theme.quiet, "This folder is empty", Center);
    page_end(p);
    page_top(p, title, true);
    if (page_back(p)) files_back();
    if (open[0] == 'd') enter_folder(open + 1);
    else if (open[0]) {
        const char *dot = strrchr(open, '.');
        if (dot && (!strcasecmp(dot, ".png") || !strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") || !strcasecmp(dot, ".gif"))) { gallery_open(open + 1); open_app(app_gallery); } else text_open(open + 1);
    }
}

/* ---- Terminal: OpenHarmony's own shell ---- */

static char *screen;                                    /* all it has said */
enum { screen_cap = 60000 };
static Shared<int> screen_len;
static Shared<bool> running;
static char at_dir[400] = "/", command[400], past[20][400];
static int npast;
static Field prompt = { command, sizeof command, 0, 0 };
static bool term_typing = true;
static Scroll term_scroll;
static Shared<int> child;

static void put_out(const char *s, int n)
{
    int have = screen_len;
    if (n > 8000) { s += n - 8000; n = 8000; }
    if (have + n >= screen_cap) { int cut = have / 2; memmove(screen, screen + cut, (size_t)(have - cut)); have -= cut; }
    memcpy(screen + have, s, (size_t)n);
    screen[have + n] = 0;
    screen_len = have + n;
}

static void run_command(void *what)
{
    char *full = (char *)what;
    int p[2];
    if (pipe(p)) { running = false; free(full); return; }
    posix_spawn_file_actions_t a;
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_addopen(&a, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&a, p[1], 1);
    posix_spawn_file_actions_adddup2(&a, p[1], 2);
    posix_spawn_file_actions_addclose(&a, p[0]);
    const char *argv[] = { "sh", "-c", full, nullptr }, *env[] = { "PATH=" HOMES "bin:/system/bin:/vendor/bin:/bin:/usr/bin", "HOME=/data/harbor", "TERM=dumb", "LD_LIBRARY_PATH=/system/lib64:/system/lib64/chipset-sdk:/system/lib64/platformsdk:/system/lib64/chipset-sdk-sp", nullptr };
    pid_t pid = 0;
    const char *shell = access("/system/bin/sh", X_OK) ? "/bin/sh" : "/system/bin/sh";
    int e = posix_spawn(&pid, shell, &a, nullptr, (char *const *)argv, (char *const *)env);
    posix_spawn_file_actions_destroy(&a);
    close(p[1]);
    if (e) { char t[80]; put_out(t, snprintf(t, sizeof t, "The shell did not start (%d)\n", e)); }
    else {
        child = pid;
        char b[2048];
        for (ssize_t n; (n = read(p[0], b, sizeof b)) > 0;) {
            /* The last line says where the shell ended up. */
            for (ssize_t i = 0; i < n; i++) if (b[i] == 1) { char d[400]; size_t k = 0; for (ssize_t j = i + 1; j < n && b[j] != '\n' && k < sizeof d - 1; j++) d[k++] = b[j]; d[k] = 0; if (d[0] == '/') memcpy(at_dir, d, k + 1); n = i; break; }
            if (n > 0) put_out(b, (int)n);
        }
        int s;
        waitpid(pid, &s, 0);
        child = 0;
    }
    close(p[0]);
    if (screen_len && screen[screen_len - 1] != '\n') put_out("\n", 1);
    free(full);
    running = false;
}

static void ready_shell()
{
    if (screen) return;
    screen = (char *)calloc(1, screen_cap + 1);
    /* OpenHarmony keeps its small commands in one program, toybox; these are their names. */
    mkdir(HOMES "bin", 0755);
    static const char names[] = "cat ls cp mv rm mkdir rmdir touch grep sed find head tail wc sort uniq cut tr date ps top kill df du free uptime id whoami env printenv echo seq sleep chmod stat file md5sum sha256sum base64 xxd hexdump nproc which dirname basename readlink realpath cal clear tee diff cmp dmesg ping nc wget gzip gunzip zcat tac rev nl factor yes true false test expr ln";
    char n[24];
    for (const char *p = names; *p;) { int k = 0; while (*p && *p != ' ') n[k++] = *p++; n[k] = 0; if (*p) p++; char path[80]; snprintf(path, sizeof path, HOMES "bin/%s", n); if (symlink("/system/bin/toybox", path)) { } }
    const char hello[] = "OpenHarmony shell. Try: ls /system, ps, uname -a\n";
    put_out(hello, sizeof hello - 1);
}

void terminal_run(const char *s)
{
    ready_shell();
    if (running) return;
    char t[900];
    put_out(t, snprintf(t, sizeof t, "%s $ %s\n", at_dir, s));
    if (!strcmp(s, "clear")) { screen_len = 0; screen[0] = 0; return; }
    if (npast == 20) { memmove(past[0], past[1], sizeof past[0] * 19); npast--; }
    if (*s) snprintf(past[npast++], sizeof past[0], "%s", s);
    size_t cap = strlen(s) + strlen(at_dir) + 80;
    char *full = (char *)malloc(cap);
    snprintf(full, cap, "cd '%s'\n%s\nprintf '\\001%%s\\n' \"$PWD\"", at_dir, s);
    running = true;
    work(run_command, full);
}

void terminal_draw()
{
    ready_shell();
    page_dark = true;
    const Color back = hex(0x0b0e12), ink = hex(0xdfe7ee), green = hex(0x55f0a0);
    box({ 0, 0, W, H }, 0, back);
    float low = fminf(nav_top, keyboard_top()) - 58, x = 14, wide = W - 28, size = 12.6f, lead = 17.5f, top = safe_top + 60;
    static int starts[6000], n, seen = -1;
    static float seen_w;
    if (seen != screen_len || seen_w != wide) { bool stick = term_scroll.y > term_scroll.most - 30; n = lay_out(Mono, size, wide, screen, starts, 6000); seen = screen_len; seen_w = wide; term_scroll.most = fmaxf(0, lead * (float)n - (low - top)); if (stick || running) term_scroll.y = term_scroll.most; }
    float was = term_scroll.most;
    term_scroll.most = fmaxf(0, lead * (float)n - (low - top));
    if (was != term_scroll.most && !term_scroll.held) term_scroll.y = fmaxf(0, term_scroll.y + term_scroll.most - was);
    hot(0x6100, { 0, top, W, low - top }, hot_scroll, &term_scroll);
    if (button(0x6101, { 0, top, W, low - top })) { term_typing = true; keyboard_show(); }
    int end = screen_len;
    for (int i = 0; i < n; i++) {
        float y = top + lead * (float)i - term_scroll.y;
        if (y < safe_top - 20 || y > low) continue;
        int a = starts[i], b = i + 1 < n ? starts[i + 1] : end, k = b - a;
        char l[300];
        if (k > 299) k = 299;
        if (k < 0) k = 0;
        memcpy(l, screen + a, (size_t)k);
        while (k && l[k - 1] == '\n') k--;
        l[k] = 0;
        for (char *q = l; *q; q++) if (*q == '\t') *q = ' ';
        text(Mono, size, x, y + 13, strstr(l, " $ ") && l[0] == '/' ? green : ink, l);
    }
    box({ 0, 0, W, safe_top + 6 }, 0, back);
    box({ 0, safe_top + 6, W, 54 }, 0, back, with(back, 0));
    text(Bold, 18, 20, safe_top + 34, hex(0xffffff), "Terminal");
    text_in(Mono, 12, W - 20, safe_top + 33, W * .55f, hex(0xffffff, .55f), at_dir, Right);
    Rect f = { 12, low + 6, W - 24, 46 };
    behind(f.inset(-30));
    Lens g;
    g.radius = 23;
    g.tint = hex(0x3a4048, .50f);
    lens(f, g);
    text(Mono, 17, f.x + 18, f.my() + 6, running ? hex(0xffffff, .4f) : green, "$");
    Theme kept = theme;
    theme = theme_for(true);
    bool tapped;
    field_line(prompt, 0x6102, { f.x + 38, f.y, f.w - 96, f.h }, running ? "Running\u2026" : "Type a command", term_typing, tapped);
    if (tapped) { term_typing = true; keyboard_show(); }
    Rect q = { f.x + f.w - 46, f.y, 46, 46 };
    if (running) { keep_moving = true; symbol(sym_stop, { q.mx(), q.my() }, 22, hex(0xff7a6a)); if (button(0x6103, q) && child) kill(child, 9); }
    else if (npast) { symbol(sym_up, { q.mx(), q.my() }, 21, hex(0xffffff, .7f)); static int back_by; if (button(0x6103, q)) { back_by = back_by < npast && prompt.len ? back_by + 1 : 1; field_set(prompt, past[npast - back_by]); term_typing = true; keyboard_show(); } }
    theme = kept;
    if (term_typing) { keyboard_for(&prompt, type_command, "run"); if (keyboard_entered() && !running) { char c[400]; memcpy(c, command, sizeof c); field_set(prompt, ""); terminal_run(c); } }
}
void terminal_closed() { if (child) kill(child, 9); }

/* ---- Gallery: the phone's own photos ---- */

#define PHOTOS HOMES "photos/"
struct Thumb { Shared<int> state; unsigned image; Pixels got; int w, h; double seen; };      /* 0 nothing, 1 asked for, 2 read, 3 shown, 4 failed */
enum { most_photos = 400 };
static Thumb thumbs[most_photos];
static int nphotos, photo_state;                        /* 0 not asked, 1 asking, 2 there, 3 refused */
static double photos_at;
static Shared<int> loads;
static Scroll grid_scroll;
static int viewing = -1;
static char single[800];
static Spring view_up(0, .40f, .90f, .001f), view_x(0, .36f, 1, .3f), view_y(0, .36f, .8f, .3f);
static Rect view_from;
static unsigned big;
static int big_w, big_h, big_of = -1;
static Shared<int> big_state;                      /* 0, 1 reading, 2 read */
static Pixels big_got;
static char big_path[800];
static double told_at = -9;

static void read_thumb(void *v)
{
    int i = (int)(intptr_t)v;
    char path[200];
    snprintf(path, sizeof path, PHOTOS "%d.jpg", i);
    thumbs[i].got = read_picture_file(path, 300);
    thumbs[i].state = thumbs[i].got.data ? 2 : 4;
    loads--;
}

static void look_for_photos()
{
    char t[64] = "";
    if (clock_now - photos_at < .4) return;
    photos_at = clock_now;
    if (!device("photos", t, sizeof t)) return;
    int n = 0;
    if (!strncmp(t, "ready", 5)) { photo_state = 2; n = atoi(t + 5); if (n > most_photos) n = most_photos; if (n < nphotos) for (auto &b : thumbs) if (b.state == 3) { image_free(b.image); b.state = 0; } nphotos = n; }
    else photo_state = !strncmp(t, "asking", 6) ? 1 : !strncmp(t, "refused", 7) ? 3 : 0;
}

static unsigned thumb(int i)
{
    Thumb &b = thumbs[i];
    b.seen = clock_now;
    if (b.state == 0 && loads < 3) {
        b.state = 1;
        loads++;
        work(read_thumb, (void *)(intptr_t)i);
    }
    static double made;
    if (b.state == 2 && made != clock_now) {              /* one in each frame, so that nothing stutters */
        made = clock_now;
        int have = 0, old = -1;
        for (int k = 0; k < most_photos; k++) if (thumbs[k].state == 3) { have++; if (old < 0 || thumbs[k].seen < thumbs[old].seen) old = k; }
        if (have > 130 && old >= 0 && thumbs[old].seen < clock_now) { image_free(thumbs[old].image); thumbs[old].state = 0; }
        b.image = image_make(b.got.data, b.w = b.got.w, b.h = b.got.h);
        free(b.got.data);
        b.got.data = nullptr;
        b.state = 3;
    }
    if (b.state && b.state < 3) keep_moving = true;
    return b.state == 3 ? b.image : 0;
}

static void read_big(void *) { big_got = read_picture_file(big_path, 2048); big_state = 2; }

static void show_photo(int i, Rect from)
{
    viewing = i;
    view_from = from;
    view_x.snap(0);
    view_y.snap(0);
    if (i < 999) { char t[16]; snprintf(t, sizeof t, "%d", i); set_device("photo", t); }
}

void gallery_open(const char *path)
{
    snprintf(single, sizeof single, PLACES "%s", path);
    show_photo(999, { W / 2 - 60, H / 2 - 60, 120, 120 });
    big_of = -1;
    view_up.snap(1);
}

bool gallery_back() { if (viewing < 0) return false; view_up.aim(0, .36f * pace, .92f); return true; }
void gallery_closed() { viewing = -1; view_up.snap(0); }

static void draw_viewer()
{
    view_up.step(dt); view_x.step(dt); view_y.step(dt);
    float t = clamp01(view_up.value);
    if (view_up.moving() || view_x.moving() || view_y.moving()) keep_moving = true;
    if (view_up.target == 0 && view_up.value < .002f) { viewing = -1; return; }
    /* The large picture comes from the phone when it is asked for. */
    if (big_of != viewing && big_state == 0) {
        char s[40] = "";
        bool there = viewing == 999;
        if (!there && device("photo", s, sizeof s)) { int k = -1; char w[12] = ""; there = sscanf(s, "%d %11s", &k, w) == 2 && k == viewing && !strcmp(w, "ready"); }
        if (there) { snprintf(big_path, sizeof big_path, "%s", viewing == 999 ? single : PHOTOS "large.jpg"); big_state = 1; big_of = viewing; work(read_big, nullptr); }
        keep_moving = true;
    }
    static int big_shows = -1;
    if (big_state) keep_moving = true;
    if (big_state == 2) { image_free(big); big = big_got.data ? image_make(big_got.data, big_w = big_got.w, big_h = big_got.h) : 0; free(big_got.data); big_got.data = nullptr; big_state = 0; big_shows = big_of; }
    float drag = view_y.value / H;
    if (t > .5f) page_dark = true;
    box({ 0, 0, W, H }, 0, hex(0, t * (1 - clamp01(fabsf(drag) * 1.8f))));
    unsigned img = big_shows == viewing && big ? big : viewing < nphotos ? thumb(viewing) : 0;
    float iw = 1, ih = 1;
    if (big_shows == viewing && big) { iw = (float)big_w; ih = (float)big_h; } else if (viewing < nphotos && thumbs[viewing].state == 3) { iw = (float)thumbs[viewing].w; ih = (float)thumbs[viewing].h; }
    float k = fminf(W / iw, (nav_top - safe_top) / ih), fw = iw * k * (1 - fabsf(drag) * .5f), fh = ih * k * (1 - fabsf(drag) * .5f), cy = (safe_top + nav_top) / 2;
    Rect full = { W / 2 - fw / 2 + view_x.value, cy - fh / 2 + view_y.value, fw, fh }, r = { lerp(view_from.x, full.x, t), lerp(view_from.y, full.y, t), lerp(view_from.w, full.w, t), lerp(view_from.h, full.h, t) };
    /* In the grid it is cut square; it opens to its own shape. */
    float a = r.w / r.h, b = iw / ih;
    Rect part = a > b ? Rect{ 0, .5f - .5f * b / a, 1, b / a } : Rect{ .5f - .5f * a / b, 0, a / b, 1 };
    if (img) image(img, r, 6 * (1 - t), part); else if (t > .5f) text(Medium, 16, W / 2, cy, hex(0xffffff, .6f), big_shows == viewing ? "This picture cannot be shown" : "Loading\u2026", Center);
    /* Sideways to the next one, down to put it away. */
    static Vec start;
    static bool was_held;
    static float last_x, last_y;
    hot(0x6200, { 0, 0, W, H }, hot_glass);
    bool h = held(0x6200) > 0;
    if (h && !was_held) start = press_at;
    if (h) { last_x = press_at.x - start.x; last_y = press_at.y - start.y; if (fabsf(last_x) > fabsf(last_y)) { view_x.snap(viewing == 999 ? rubber(fabsf(last_x), 60) * (last_x < 0 ? -1 : 1) : last_x); view_y.snap(0); } else { view_y.snap(fmaxf(-20, last_y)); view_x.snap(0); } keep_moving = true; }
    if (!h && was_held) {
        int to = last_x < -60 ? viewing + 1 : last_x > 60 ? viewing - 1 : viewing;
        if (fabsf(last_y) > fabsf(last_x) && last_y > 90) gallery_back();
        else if (viewing != 999 && to != viewing && to >= 0 && to < nphotos) { float x = last_x < 0 ? W + last_x : -W + last_x; show_photo(to, view_from); view_x.value = x; view_x.aim(0); }
        else { view_x.aim(0); view_y.aim(0); }
    }
    was_held = h;
    if (t > .6f && fabsf(drag) < .02f) {
        State s = now;
        now.alpha *= smooth(t, .6f, 1);
        Theme kept = theme;
        theme = theme_for(true);
        behind({ 0, nav_top - 110, W, 110 });
        bool done = clock_now - told_at < 2;
        Rect q = glass_button(0x6201, { W / 2 - 98, nav_top - 72, 196, 50 }, 25, hex(0x3a4048, .45f), true);
        text(Bold, 16, q.mx(), q.my() + 5.5f, hex(0xffffff), done ? "It is your wallpaper" : "Use as wallpaper", Center);
        if (done) keep_moving = true;
        if (clicked(0x6201) && big && big_shows == viewing) {
            size_t n = 0;
            char *d = whole_file(viewing == 999 ? single : PHOTOS "large.jpg", &n, 40u << 20);
            if (d && write_file(HOMES "wallpaper.jpg", d, n)) { Pixels p = read_picture((const uint8_t *)d, n, 2048); if (p.data) { photo_wallpaper(image_make(p.data, p.w, p.h)); free(p.data); choice.light = wall_photo; choices_changed(); told_at = clock_now; buzz("soft"); } }
            free(d);
        }
        behind({ 0, safe_top - 10, 100, 80 });
        bool back;
        top_button(0x6202, 38, sym_back, back);
        if (back) { gallery_back(); if (viewing == 999) { view_from = { W / 2 - 40, H / 2 - 40, 80, 80 }; } }
        theme = kept;
        now = s;
    }
}

void gallery_draw()
{
    look_for_photos();
    Page p = page_begin(0x6210, grid_scroll, "Gallery", false, 0);
    if (photo_state == 2 && nphotos) {
        float gap = 2.5f, cell = (W - gap * 2) / 3;
        int across = 3;
        if (W > 600) { across = 5; cell = (W - gap * 4) / 5; }
        bool can = now.live && viewing < 0;
        for (int i = 0; i < nphotos; i++) {
            Rect r = { (cell + gap) * (float)(i % across), p.y + (cell + gap) * (float)(i / across), cell, cell };
            if (r.y > H + cell || r.y + r.h < -cell) continue;
            uint32_t id = 0x6800 + (uint32_t)i;
            box(r, 0, theme.soft);
            unsigned m = thumb(i);
            if (i == viewing && view_up.value > .01f) { view_from = r; continue; }
            float k = clamp01(pressed(id)), a = m ? (float)thumbs[i].w / (float)thumbs[i].h : 1;
            if (m) image(m, r.scaled(1 - .05f * k), 6 * k, a > 1 ? Rect{ .5f - .5f / a, 0, 1 / a, 1 } : Rect{ 0, .5f - .5f * a, 1, a });
            shine(id, r, 0, hex(0xffffff, .8f));
            if (can && button(id, r)) { show_photo(i, r); view_up.snap(0); view_up.aim(1, .42f * pace, .88f); }
        }
        p.y += (cell + gap) * ceilf((float)nphotos / (float)across) + 20;
    } else {
        icon_draw(app_gallery, { W / 2, H * .34f }, 104, 1);
        text(Bold, 22, W / 2, H * .34f + 98, theme.text, photo_state == 2 ? "No photos" : "Your photos, in here", Center);
        wrap(Regular, 16, W / 2 - 140, H * .34f + 128, 280, 22, theme.quiet, photo_state == 3 ? "iOS does not let Harbor see your photos. You can change that in iOS Settings, under Harbor, Photos." : photo_state == 2 ? "This iPhone has no photos that Harbor may see." : "Harbor shows the photos of this iPhone. They stay on this phone; iOS will ask you first.");
        if (photo_state == 0 || photo_state == 1) {
            p.y = H * .34f + 214;
            if (wide_button(p, 0x6211, photo_state ? "Waiting for iOS\u2026" : "Show my photos", true) && !photo_state) set_device("photos", "ask");
            if (photo_state) keep_moving = true;
        }
        p.y = 0;
        grid_scroll.y = 0;
    }
    page_end(p);
    page_top(p, "Gallery", false);
    static double asked_at = -99;
    if (photo_state == 2 && clock_now - asked_at > 20) set_device("photos", "look");       /* are there new ones? */
    asked_at = clock_now;
    if (viewing >= 0) draw_viewer();
}
