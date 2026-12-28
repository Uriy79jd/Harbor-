/* Browser: fetches pages with OpenHarmony's libcurl and lays them out itself: words, links, lists and pictures. It does not run a page's programs. */
#include "apps.h"
#include <ctype.h>
#include <dlfcn.h>
#include <stdlib.h>

/* ---- fetching ---- */

struct Curl {
    void *(*init)();
    int (*set)(void *, int, ...);
    int (*go)(void *);
    int (*info)(void *, int, ...);
    void (*done)(void *);
    const char *(*why)(int);
    bool ok;
};
static Curl curl;

static bool find_curl()
{
    static bool looked;
    if (looked) return curl.ok;
    looked = true;
    void *l = dlopen("libcurl_shared.z.so", RTLD_NOW);
    if (!l) { say("the network library: %s", dlerror()); l = dlopen("libcurl.so.4", RTLD_NOW); }
    if (!l) return false;
    curl.init = (void *(*)())dlsym(l, "curl_easy_init");
    curl.set = (int (*)(void *, int, ...))dlsym(l, "curl_easy_setopt");
    curl.go = (int (*)(void *))dlsym(l, "curl_easy_perform");
    curl.info = (int (*)(void *, int, ...))dlsym(l, "curl_easy_getinfo");
    curl.done = (void (*)(void *))dlsym(l, "curl_easy_cleanup");
    curl.why = (const char *(*)(int))dlsym(l, "curl_easy_strerror");
    if (auto start = (int (*)(long))dlsym(l, "curl_global_init")) start(3);
    return curl.ok = curl.init && curl.set && curl.go && curl.info && curl.done;
}

struct Body { char *data; size_t n, cap, most; Shared<int> *wanted; int mine; };
static size_t receive(char *p, size_t a, size_t b, void *v)
{
    Body &t = *(Body *)v;
    size_t n = a * b;
    if (t.n + n > t.most || (t.wanted && *t.wanted != t.mine)) return 0;
    if (t.n + n + 1 > t.cap) { t.cap = (t.n + n + 1) * 2; char *q = (char *)realloc(t.data, t.cap); if (!q) return 0; t.data = q; }
    memcpy(t.data + t.n, p, n);
    t.n += n;
    t.data[t.n] = 0;
    return n;
}

/* Gives curl's error, 0 when it went well. */
static int fetch(const char *url, Body &b, char *final, size_t cap, long *code, char *type, size_t type_cap)
{
    void *c = curl.init();
    if (!c) return 2;
    curl.set(c, 10002, url);
    curl.set(c, 20011, receive);
    curl.set(c, 10001, &b);
    curl.set(c, 52, 1L); curl.set(c, 68, 12L);          /* follow, so many times */
    curl.set(c, 10018, "Mozilla/5.0 (Linux; Phone; OpenHarmony 7.0) HarborBrowser/1.0 Mobile");
    curl.set(c, 10102, "");                             /* packed, any way it knows */
    curl.set(c, 10031, "");                             /* cookies, for as long as this lasts */
    curl.set(c, 99, 1L);
    curl.set(c, 78, 12L); curl.set(c, 13, 35L);
    const char *roots = getenv("HB_ROOTS");
    curl.set(c, 10065, roots ? roots : PLACES "/system/etc/harbor/roots.pem");
    curl.set(c, 10211, "1.1.1.1,8.8.8.8,9.9.9.9");      /* where names are looked up, if it can choose */
    curl.set(c, 10318, "http,https"); curl.set(c, 10319, "http,https");
    int e = curl.go(c);
    const char *s = nullptr;
    if (final) { curl.info(c, 0x100001, &s); snprintf(final, cap, "%s", s ? s : url); }
    if (code) { *code = 0; curl.info(c, 0x200002, code); }
    if (type) { s = nullptr; curl.info(c, 0x100012, &s); snprintf(type, type_cap, "%s", s ? s : ""); }
    curl.done(c);
    return e;
}

/* ---- addresses ---- */

static void join(char *out, size_t cap, const char *base, const char *to)
{
    if (!strncasecmp(to, "http://", 7) || !strncasecmp(to, "https://", 8)) { snprintf(out, cap, "%s", to); return; }
    const char *s = strstr(base, "://");
    if (!s) { snprintf(out, cap, "%s", to); return; }
    if (!strncmp(to, "//", 2)) { snprintf(out, cap, "%.*s:%s", (int)(s - base), base, to); return; }
    const char *host = s + 3, *path = host + strcspn(host, "/?#");
    if (*to == '/') { snprintf(out, cap, "%.*s%s", (int)(path - base), base, to); return; }
    const char *end = path + strcspn(path, "?#");
    if (*to == '?' ) { snprintf(out, cap, "%.*s%s", (int)(end - base), base, to); return; }
    if (*to == '#') { snprintf(out, cap, "%.*s%s", (int)(end + strcspn(end, "#") - base), base, to); return; }
    const char *last = end;
    while (last > path && last[-1] != '/') last--;
    char t[2000];
    snprintf(t, sizeof t, "%s", to);
    char *q = t;
    while (!strncmp(q, "./", 2) || !strncmp(q, "../", 3)) { if (q[1] == '/') q += 2; else { q += 3; if (last > path) { last--; while (last > path && last[-1] != '/') last--; } } }
    snprintf(out, cap, "%.*s%s%s", (int)(last - base), base, last == path ? "/" : "", q);
}

static void ask(char *out, size_t cap, const char *words)
{
    size_t n = (size_t)snprintf(out, cap, "https://html.duckduckgo.com/html/?q=");
    for (const char *p = words; *p && n + 4 < cap; p++) if (isalnum((unsigned char)*p) || strchr("-_.~", *p)) out[n++] = *p; else if (*p == ' ') out[n++] = '+'; else n += (size_t)snprintf(out + n, 4, "%%%02X", (unsigned char)*p);
    out[n] = 0;
}

static void host_of(char *out, size_t cap, const char *url)
{
    const char *s = strstr(url, "://");
    s = s ? s + 3 : url;
    if (!strncmp(s, "www.", 4)) s += 4;
    snprintf(out, cap, "%.*s", (int)strcspn(s, "/?#"), s);
}

/* ---- a page ---- */

enum { style_plain, style_bold = 1, style_code = 2, style_quiet = 4 };
struct Bit { int text, link, image; uint8_t style, head, list, quote, before; };        /* a word, or a picture; before: 1 space, 2 line, 3 paragraph */
struct Placed { float x, y, w; };
struct Picture { char *url; Shared<int> state; Pixels got; unsigned image; int w, h; };         /* 0, 1 loading, 2 there, 3 shown, 4 none */
struct Doc {
    char *words; size_t nwords, cwords;
    Bit *bits; int nbits, cbits;
    Placed *at;
    char **links; int nlinks, clinks;
    Picture *pictures; int npictures;
    char title[200], url[2000], error[200];
    int main_from, main_to;                             /* the article itself, if it can be told */
    float tall, laid_for;
    bool laid_main;
};
enum { most_pictures = 60 };

static int word(Doc &d, const char *s, size_t n)
{
    if (d.nwords + n + 1 > d.cwords) { d.cwords = (d.cwords + n + 4096) * 2; d.words = (char *)realloc(d.words, d.cwords); }
    int at = (int)d.nwords;
    memcpy(d.words + at, s, n);
    d.words[at + (int)n] = 0;
    d.nwords += n + 1;
    return at;
}

static size_t letter_out(char *o, uint32_t u)
{
    if (u < 0x80) { o[0] = (char)u; return 1; }
    if (u < 0x800) { o[0] = (char)(0xc0 | u >> 6); o[1] = (char)(0x80 | (u & 63)); return 2; }
    if (u < 0x10000) { o[0] = (char)(0xe0 | u >> 12); o[1] = (char)(0x80 | (u >> 6 & 63)); o[2] = (char)(0x80 | (u & 63)); return 3; }
    o[0] = (char)(0xf0 | u >> 18); o[1] = (char)(0x80 | (u >> 12 & 63)); o[2] = (char)(0x80 | (u >> 6 & 63)); o[3] = (char)(0x80 | (u & 63));
    return 4;
}

/* &amp; and its kin, in place. */
static void plain(char *s)
{
    static const struct { const char *name; uint32_t u; } known[] = { { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "nbsp", ' ' }, { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "hellip", 0x2026 },
        { "rsquo", 0x2019 }, { "lsquo", 0x2018 }, { "rdquo", 0x201d }, { "ldquo", 0x201c }, { "middot", 0xb7 }, { "bull", 0x2022 }, { "copy", 0xa9 }, { "reg", 0xae }, { "times", 0xd7 }, { "eacute", 0xe9 }, { "egrave", 0xe8 }, { "uuml", 0xfc },
        { "ouml", 0xf6 }, { "auml", 0xe4 }, { "deg", 0xb0 }, { "laquo", 0xab }, { "raquo", 0xbb }, { "larr", 0x2039 }, { "rarr", 0x203a }, { "euro", 0x20ac }, { "pound", 0xa3 }, { "cent", 0xa2 }, { "shy", 0 }, { "zwnj", 0 }, { "thinsp", ' ' }, { "ensp", ' ' }, { "emsp", ' ' } };
    char *o = s;
    while (*s) {
        if (*s != '&') { *o++ = *s++; continue; }
        const char *e = s + 1;
        uint32_t u = 0xffffffff;
        if (*e == '#') { u = (uint32_t)(e[1] == 'x' || e[1] == 'X' ? strtoul(e + 2, (char **)&e, 16) : strtoul(e + 1, (char **)&e, 10)); if (u == 0xa0 || u > 0x10ffff) u = ' '; }
        else { size_t k = 0; while (isalnum((unsigned char)e[k])) k++; for (const auto &w : known) if (strlen(w.name) == k && !strncmp(w.name, e, k)) { u = w.u; e += k; break; } }
        if (u == 0xffffffff) { *o++ = *s++; continue; }
        if (*e == ';') e++;
        if (u) o += letter_out(o, u);
        s = (char *)e;
    }
    *o = 0;
}

static bool attribute(const char *t, const char *end, const char *name, char *out, size_t cap)
{
    size_t n = strlen(name);
    for (const char *p = t; p < end;) {
        while (p < end && (isspace((unsigned char)*p) || *p == '/')) p++;
        const char *a = p;
        while (p < end && !isspace((unsigned char)*p) && *p != '=' && *p != '>') p++;
        size_t k = (size_t)(p - a);
        while (p < end && isspace((unsigned char)*p)) p++;
        const char *v = p, *e = p;
        if (p < end && *p == '=') {
            p++;
            while (p < end && isspace((unsigned char)*p)) p++;
            char q = *p == '"' || *p == '\'' ? *p++ : 0;
            v = p;
            while (p < end && (q ? *p != q : !isspace((unsigned char)*p))) p++;
            e = p;
            if (q && p < end) p++;
        }
        if (k == n && !strncasecmp(a, name, n)) { size_t c = (size_t)(e - v) < cap - 1 ? (size_t)(e - v) : cap - 1; if (out) { memcpy(out, v, c); out[c] = 0; plain(out); } return true; }
        if (!k && p == v) p++;
    }
    return false;
}

static const char *find_end(const char *p, const char *name)
{
    size_t n = strlen(name);
    while ((p = strchr(p, '<'))) { if (p[1] == '/' && !strncasecmp(p + 2, name, n)) return p; p++; }
    return nullptr;
}

static void read_page(Doc &d, char *html, const char *type)
{
    d.main_from = d.main_to = -1;
    d.pictures = (Picture *)calloc(most_pictures, sizeof(Picture));
    bool latin = strcasestr(type, "8859-1") || strcasestr(type, "1252");
    if (!latin) { const char *m = strcasestr(html, "charset="); if (m && m - html < 3000 && (!strncasecmp(m + 8, "iso-8859-1", 10) || !strncasecmp(m + 8, "\"iso-8859-1", 11) || !strncasecmp(m + 8, "windows-1252", 12))) latin = true; }
    if (latin) { size_t n = strlen(html); char *t = (char *)malloc(n * 2 + 1), *o = t; for (size_t i = 0; i < n; i++) o += letter_out(o, (uint8_t)html[i]); *o = 0; html = t; }
    int bold = 0, code = 0, quote = 0, link = -1, head = 0, list = 0, quiet = 0, before = 3, item = 0, counts[12] = { 0 }, skip = 0;
    char skip_tag[24] = "";
    bool pre = strstr(type, "text/plain") != nullptr, plain_text = pre;
    auto add = [&](int text, int image) {
        if (d.nbits == d.cbits) { d.cbits = d.cbits * 2 + 1024; d.bits = (Bit *)realloc(d.bits, (size_t)d.cbits * sizeof(Bit)); }
        d.bits[d.nbits++] = { text, link, image, (uint8_t)((bold ? 1 : 0) | (code ? 2 : 0) | (quiet ? 4 : 0)), (uint8_t)head, (uint8_t)list, (uint8_t)quote, (uint8_t)before };
        before = 0;
    };
    auto gap = [&](int n) { if (n > before) before = n; };
    const char *p = html;
    char t[4096];
    while (*p && d.nbits < 60000) {
        if (*p != '<' || plain_text) {
            const char *e = p;
            while (*e && (*e != '<' || plain_text)) {
                /* One word at a time. */
                while (isspace((unsigned char)*e)) { if (pre && *e == '\n') gap(2); else gap(1); e++; }
                const char *w = e;
                while (*e && !isspace((unsigned char)*e) && (*e != '<' || plain_text)) e++;
                if (e == w) continue;
                size_t n = (size_t)(e - w);
                if (n > 1000) n = 1000;
                memcpy(t, w, n);
                t[n] = 0;
                if (!plain_text) plain(t);
                if (skip) continue;
                for (char *q = t; *q;) { char *s = q; while (*q && *q != ' ') q++; bool more = *q; *q = 0; for (size_t n_ = strlen(s); n_;) { size_t k_ = n_ > 32 ? 28 : n_; while (k_ < n_ && (s[k_] & 0xc0) == 0x80) k_++; add(word(d, s, k_), -1); s += k_; n_ -= k_; }       /* an endless word is cut */ if (more) { gap(1); q++; } }
            }
            p = e;
            continue;
        }
        if (!strncmp(p, "<!--", 4)) { const char *e = strstr(p + 4, "-->"); if (!e) break; p = e + 3; continue; }
        bool close = p[1] == '/';
        const char *n0 = p + 1 + close, *n1 = n0;
        while (isalnum((unsigned char)*n1) || *n1 == '-') n1++;
        char tag[24];
        snprintf(tag, sizeof tag, "%.*s", (int)fminf((float)(n1 - n0), 23), n0);
        for (char *q = tag; *q; q++) *q = (char)tolower(*q);
        const char *end = n1;
        for (char q = 0; *end && (q || *end != '>'); end++) if (q) { if (*end == q) q = 0; } else if ((*end == '"' || *end == '\'') && end[-1] == '=') q = *end;
        const char *more = n1;
        const char *after = *end ? end + 1 : end;
        if (!tag[0] && !close) { if (isalpha((unsigned char)p[1]) || p[1] == '!' || p[1] == '?') p = after; else { if (!skip) add(word(d, "<", 1), -1); p++; } continue; }
        p = after;
        #define IS(x) (!strcmp(tag, x))
        if (skip) { if (!strcmp(tag, skip_tag)) { if (close) { if (!--skip) skip_tag[0] = 0; } else if (end[-1] != '/') skip++; } continue; }
        if (!close && (IS("script") || IS("style") || IS("template") || IS("svg") || IS("iframe") || IS("textarea") || IS("math") || IS("video") || IS("audio") || IS("object"))) { const char *e = find_end(p, tag); if (!e) break; p = e; continue; }
        if (!close && IS("title")) { const char *e = find_end(p, "title"); if (!e) break; if (!d.title[0]) { snprintf(t, sizeof t, "%.*s", (int)(e - p), p); plain(t); char *o = d.title; bool space = true; for (char *q = t; *q && o < d.title + sizeof d.title - 1; q++) if (isspace((unsigned char)*q)) { if (!space) *o++ = ' '; space = true; } else { *o++ = *q; space = false; } *o = 0; } p = e; continue; }
        if (!close && !(IS("br") || IS("img") || IS("hr") || IS("input") || IS("meta") || IS("link") || IS("source") || IS("col") || IS("wbr") || IS("area") || IS("base") || IS("body") || IS("html") || IS("main"))) {
            char style[300] = "";
            bool hide = attribute(more, end, "hidden", nullptr, 0) || (attribute(more, end, "aria-hidden", style, sizeof style) && !strcmp(style, "true"));
            if (!hide && attribute(more, end, "style", style, sizeof style)) hide = strstr(style, "display:none") || strstr(style, "display: none");
            if (hide || IS("select") || IS("button") || IS("dialog")) { if (end[-1] != '/') { skip = 1; strcpy(skip_tag, tag); } continue; }
        }
        if (IS("a")) {
            link = -1;
            if (!close && attribute(more, end, "href", t, sizeof t) && t[0] && t[0] != '#' && strncasecmp(t, "javascript:", 11) && strncasecmp(t, "mailto:", 7)) {
                char full[2000];
                join(full, sizeof full, d.url, t);
                /* The search page sends its links through itself. */
                if (const char *u = strstr(full, "duckduckgo.com/l/?uddg=")) { char *o = full; for (const char *q = u + 23; *q && *q != '&'; q++) if (*q == '%' && isxdigit((unsigned char)q[1]) && isxdigit((unsigned char)q[2])) { char x[3] = { q[1], q[2], 0 }; *o++ = (char)strtol(x, nullptr, 16); q += 2; } else *o++ = *q; *o = 0; }
                if (d.nlinks == d.clinks) { d.clinks = d.clinks * 2 + 128; d.links = (char **)realloc(d.links, (size_t)d.clinks * sizeof(char *)); }
                d.links[link = d.nlinks++] = strdup(full);
            }
        } else if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && !tag[2]) { gap(3); head = close ? 0 : tag[1] - '0'; }
        else if (IS("b") || IS("strong") || IS("th") || IS("dt")) { if (IS("th")) gap(1); if (IS("dt")) gap(2); bold += close ? -1 : 1; if (bold < 0) bold = 0; }
        else if (IS("code") || IS("tt") || IS("kbd")) { code += close ? -1 : 1; if (code < 0) code = 0; }
        else if (IS("small") || IS("figcaption") || IS("time")) { if (IS("figcaption")) gap(2); quiet += close ? -1 : 1; if (quiet < 0) quiet = 0; }
        else if (IS("pre")) { gap(3); pre = !close; code += close ? -1 : 1; if (code < 0) code = 0; }
        else if (IS("br")) before = before < 2 ? 2 : before;
        else if (IS("p") || IS("table") || IS("figure") || IS("form")) gap(3);
        else if (IS("article") || IS("main")) {
            gap(3);
            if (!close) { if (d.main_from < 0 || IS("main")) { if (d.main_to < 0 || IS("main")) { d.main_from = d.nbits; d.main_to = -1; } } } else if (d.main_from >= 0 && (d.main_to < 0 || IS("main"))) d.main_to = d.nbits;
        }
        else if (IS("blockquote")) { gap(3); quote += close ? -1 : 1; if (quote < 0) quote = 0; }
        else if (IS("ul") || IS("ol")) { if (!list || close) gap(list > 1 ? 2 : 3); if (close) { if (list) list--; } else if (list < 10) { list++; counts[list] = IS("ol") ? 1 : 0; } }
        else if (IS("li")) { if (!close) { gap(2); item = list ? counts[list] : 0; if (item) { snprintf(t, sizeof t, "%d.", counts[list]++); } else strcpy(t, "\u2022"); int k = link; link = -1; add(word(d, t, strlen(t)), -2); link = k; before = 1; } else gap(2); }
        else if (IS("td")) gap(1);
        else if (IS("hr")) { gap(3); if (!close) add(0, -3); gap(3); }
        else if (IS("div") || IS("section") || IS("tr") || IS("dd") || IS("header") || IS("footer") || IS("nav") || IS("aside") || IS("option") || IS("summary") || IS("details")) gap(2);
        else if (IS("img") && d.npictures < most_pictures) {
            char w[16] = "", h[16] = "";
            attribute(more, end, "width", w, sizeof w);
            attribute(more, end, "height", h, sizeof h);
            bool small = (w[0] && atoi(w) < 48) || (h[0] && atoi(h) < 48);
            bool have = attribute(more, end, "data-src", t, sizeof t) || attribute(more, end, "src", t, sizeof t);
            if (have && !small && strncmp(t, "data:", 5) && !strcasestr(t, ".svg")) {
                char full[2000];
                join(full, sizeof full, d.url, t);
                Picture &q = d.pictures[d.npictures];
                q.url = strdup(full);
                q.w = atoi(w); q.h = atoi(h);
                gap(2);
                add(0, d.npictures++);
                gap(2);
            }
        }
        #undef IS
    }
    if (d.main_from >= 0 && d.main_to < 0) d.main_to = d.nbits;
    if (d.main_to - d.main_from < 80) d.main_from = d.main_to = -1;
    if (latin) free(html);
}

static void drop_page(Doc *d)
{
    if (!d) return;
    for (int i = 0; i < d->npictures; i++) { if (d->pictures[i].state == 1) return; image_free(d->pictures[i].image); free(d->pictures[i].url); free(d->pictures[i].got.data); }       /* still loading: it is left alone */
    for (int i = 0; i < d->nlinks; i++) free(d->links[i]);
    free(d->links); free(d->words); free(d->bits); free(d->at);
    free(d->pictures);
    free(d);
}

/* ---- loading, on a thread of its own ---- */

static Shared<int> wanted, picture_loads;          /* the number of the page that is wanted now */
static Shared<Doc *> arrived;
struct Order { char url[2000]; int mine; };

static void load(void *v)
{
    Order *o = (Order *)v;
    Doc *d = (Doc *)calloc(1, sizeof(Doc));
    Body b = { nullptr, 0, 0, 12u << 20, &wanted, o->mine };
    long code = 0;
    char type[200] = "";
    snprintf(d->url, sizeof d->url, "%s", o->url);
    if (!find_curl()) snprintf(d->error, sizeof d->error, "OpenHarmony\u2019s network library did not start.");
    else {
        int e = fetch(o->url, b, d->url, sizeof d->url, &code, type, sizeof type);
        if (e && !(e == 23 && b.n > 1000)) {
            snprintf(d->error, sizeof d->error, "%s", e == 6 ? "There is no site with this name, or this iPhone is offline." : e == 7 || e == 28 ? "The site does not answer." : e == 60 || e == 35 ? "The connection to this site is not safe, so it was not opened." : curl.why ? curl.why(e) : "It could not be loaded.");
            say("the browser could not load a page: %d %s", e, curl.why ? curl.why(e) : "");
        } else if (!strncmp(type, "image/", 6)) {
            d->pictures = (Picture *)calloc(most_pictures, sizeof(Picture));
            Picture &q = d->pictures[d->npictures++];
            q.url = strdup(d->url);
            d->bits = (Bit *)calloc(1, sizeof(Bit));
            d->nbits = d->cbits = 1;
            d->bits[0].link = -1;
            d->main_from = d->main_to = -1;
        } else if (type[0] && !strstr(type, "text/") && !strstr(type, "html") && !strstr(type, "xml") && !strstr(type, "json")) snprintf(d->error, sizeof d->error, "This is a file, not a page (%.60s).", type);
        else if (b.data) { read_page(*d, b.data, strstr(type, "json") ? "text/plain" : type); if (!d->nbits) snprintf(d->error, sizeof d->error, code >= 400 ? "The site answered with error %ld." : "This page is made by its own programs, which this browser does not run yet.", code); }
        else snprintf(d->error, sizeof d->error, "The site sent nothing back (%ld).", code);
    }
    free(b.data);
    if (o->mine == wanted) { Doc *old = arrived.exchange(d); drop_page(old); } else drop_page(d);
    free(o);
}

static void load_picture(void *v)
{
    Picture *p = (Picture *)v;
    Body b = { nullptr, 0, 0, 10u << 20, nullptr, 0 };
    char type[100] = "";
    if (!fetch(p->url, b, nullptr, 0, nullptr, type, sizeof type) && b.data) p->got = read_picture((const uint8_t *)b.data, b.n, 1200);
    free(b.data);
    p->state = p->got.data ? 2 : 4;
    picture_loads--;
}

/* ---- what is seen ---- */

static Doc *page;
static char past[40][2000], ahead[40][2000];
static int npast, nahead;
static bool loading, typing, whole;
static double load_from;
static char address[1200];
static Field bar = { address, sizeof address, 0, 0 };
static char loading_url[2000];
static Scroll web_scroll;
static Spring progress(0, .8f, 1);

static void go(const char *url)
{
    Order *o = (Order *)malloc(sizeof *o);
    snprintf(o->url, sizeof o->url, "%s", url);
    snprintf(loading_url, sizeof loading_url, "%s", url);
    o->mine = ++wanted;
    loading = true;
    typing = false;
    load_from = clock_now;
    progress.snap(.05f);
    progress.aim(.85f, 3.2f, 1);
    field_set(bar, url);
    work(load, o);
}

static void remember(char list[40][2000], int &n, const char *url) { if (n == 40) { memmove(list[0], list[1], sizeof list[0] * 39); n--; } snprintf(list[n++], 2000, "%s", url); }
static void visit(const char *url) { if (page) remember(past, npast, page->url); nahead = 0; go(url); }

void browser_open(const char *text_)
{
    char t[1200], url[2000];
    snprintf(t, sizeof t, "%s", text_ + strspn(text_, " "));
    for (size_t n = strlen(t); n && t[n - 1] == ' ';) t[--n] = 0;
    if (!t[0]) return;
    if (!strncasecmp(t, "http://", 7) || !strncasecmp(t, "https://", 8)) snprintf(url, sizeof url, "%s", t);
    else if (!strchr(t, ' ') && strchr(t, '.') && t[strlen(t) - 1] != '.' && t[0] != '.') snprintf(url, sizeof url, "https://%s", t);
    else ask(url, sizeof url, t);
    visit(url);
}

static void go_past()
{
    if (!npast) { ++wanted; loading = false; Doc *d = page; page = nullptr; if (d) { remember(ahead, nahead, d->url); drop_page(d); } field_set(bar, ""); return; }
    if (page) remember(ahead, nahead, page->url);
    char u[2000];
    snprintf(u, sizeof u, "%s", past[--npast]);
    go(u);
}

bool browser_back()
{
    if (typing) { typing = false; return true; }
    if (loading && !page) { ++wanted; loading = false; field_set(bar, ""); return true; }
    if (page) { go_past(); return true; }
    return false;
}
void browser_closed() { typing = false; }

static void look_of(const Bit &b, Face &f, float &size, float &lead)
{
    static const float heads[7] = { 17, 27, 23, 20, 18, 17, 17 };
    size = heads[b.head < 7 ? b.head : 0];
    f = b.head || b.style & style_bold ? Bold : Regular;
    if (b.style & style_code && !b.head) { f = Mono; size = 14; }
    if (b.style & style_quiet && !b.head) size = 14;
    lead = b.head ? size * 1.24f : 25.5f;
}

static void set_out(Doc &d, float wide, bool all)
{
    d.laid_for = wide;
    d.laid_main = !all;
    if (!d.at) d.at = (Placed *)malloc((size_t)(d.nbits + 1) * sizeof(Placed));
    int from = !all && d.main_from >= 0 ? d.main_from : 0, to = !all && d.main_from >= 0 ? d.main_to : d.nbits;
    float x = 0, y = 0, tall = 0;
    for (int i = 0; i < d.nbits; i++) {
        Placed &a = d.at[i];
        a = { 0, -1e9f, 0 };
        if (i < from || i >= to) continue;
        const Bit &b = d.bits[i];
        Face f;
        float size, lead, in = (float)(b.list > 6 ? 6 : b.list) * 20 + (float)(b.quote > 3 ? 3 : b.quote) * 16;
        look_of(b, f, size, lead);
        if (b.before >= 2 && i > from) { y += tall + (b.before == 3 ? b.head ? 20.f : 12.f : 2.f); x = 0; tall = 0; }
        if (b.image >= 0) {
            Picture &p = d.pictures[b.image];
            if (p.state == 4) { a.y = -1e9f; continue; }
            float w = wide, h = p.w > 0 && p.h > 0 ? w * (float)p.h / (float)p.w : w * .56f;
            if (p.w > 0 && (float)p.w < wide * .6f) { w = (float)p.w; h = p.h > 0 ? (float)p.h : w; }
            if (h > wide * 1.6f) h = wide * 1.6f;
            a = { 0, y, w };
            y += h + 6;
            tall = 0;
            x = 0;
            continue;
        }
        if (b.image == -3) { a = { 0, y + 6, wide }; tall = 14; continue; }
        const char *s = d.words + b.text;
        float w = width(f, size, s), space = b.before == 1 ? size * .27f : 0;
        if (b.image == -2) { a = { in - 18, y, w }; x = in; tall = fmaxf(tall, lead); continue; }
        if (x < in) { x = in; space = 0; }
        if (x + space + w > wide && x > in) { y += tall; x = in; tall = 0; space = 0; }
        a = { x + space, y, w };
        x += space + w;
        tall = fmaxf(tall, lead);
    }
    d.tall = y + tall;
}

static void round_name(uint32_t id, Rect r, const char *sign, Color c, const char *name, const char *url)
{
    Rect q = glass_button(id, r, r.w / 2, with(c, 1), true);
    text(Bold, 26, q.mx(), q.my() + 9, hex(0xffffff), sign, Center);
    text(Regular, 12.5f, r.mx(), r.y + r.h + 19, theme.text, name, Center);
    if (clicked(id)) { buzz("light"); browser_open(url); }
}

static void start_page()
{
    Page p = page_begin(0x7000, web_scroll, "Browser", false, 0);
    text(Bold, 19, p.x + 6, p.y + 24, theme.text, "Favorites");
    p.y += 42;
    static const struct { const char *sign, *name, *url; uint32_t c; } marks[8] = {
        { "W", "Wikipedia", "https://en.m.wikipedia.org/wiki/Main_Page", 0x4a5568 }, { "N", "NPR", "https://text.npr.org", 0x2b6fd6 }, { "C", "CNN Lite", "https://lite.cnn.com", 0xcc2b2b }, { "Y", "Hacker News", "https://news.ycombinator.com", 0xf07a28 },
        { "O", "OpenHarmony", "https://en.wikipedia.org/wiki/OpenHarmony", 0x1b66f0 }, { "G", "GitHub", "https://github.com/Uriy79jd/Harbor-", 0x24292f }, { "B", "BBC News", "https://www.bbc.com/news", 0x9a1f3a }, { "D", "DuckDuckGo", "https://html.duckduckgo.com/html/", 0xd95a2b } };
    float cell = p.wide / 4, d = 60;
    behind({ 0, p.y - 40, W, 300 });
    for (int i = 0; i < 8; i++) round_name(0x7010 + (uint32_t)i, { p.x + cell * ((float)(i % 4) + .5f) - d / 2, p.y + 100 * (float)(i / 4), d, d }, marks[i].sign, hex(marks[i].c), marks[i].name, marks[i].url);
    p.y += 216;
    note(p, "Pages arrive through OpenHarmony\u2019s own network library. This browser shows words, links and pictures; pages that need their own programs do not work yet.");
    page_end(p);
    page_top(p, "Browser", false);
}

void browser_draw()
{
    if (Doc *d = arrived.exchange(nullptr)) {
        drop_page(page);
        page = d;
        loading = false;
        whole = false;
        web_scroll = Scroll();
        field_set(bar, d->url);
        progress.aim(1, .25f, 1);
    }
    if (loading || progress.step(dt)) keep_moving = true;
    if (loading) progress.step(dt);
    float low = fminf(nav_top, keyboard_top());
    if (!page && !loading) start_page();
    else {
        box({ 0, 0, W, H }, 0, theme.dark ? theme.page : hex(0xffffff));
        float x = (W - fminf(W - 36, 640)) / 2, wide = W - 2 * x, top = safe_top + 14;
        if (page && !page->error[0]) {
            Doc &d = *page;
            if (!d.at || d.laid_for != wide || d.laid_main == whole) set_out(d, wide, whole);
            Rect view = { 0, 0, W, H };
            hot(0x7001, view, hot_scroll, &web_scroll);
            float y0 = top - web_scroll.y;
            int last_link = -1;
            bool can = now.live;
            const char *open = nullptr;
            for (int i = 0; i < d.nbits; i++) {
                const Placed &a = d.at[i];
                float y = y0 + a.y;
                if (y < -900 || y > H + 600) continue;
                const Bit &b = d.bits[i];
                uint32_t id = 0x10000u + (uint32_t)b.link;
                if (b.image >= 0) {
                    Picture &p = d.pictures[b.image];
                    if (p.state == 0 && picture_loads < 3) { p.state = 1; picture_loads++; work(load_picture, &p); }
                    if (p.state == 1) keep_moving = true;
                    if (p.state == 2) { p.image = image_make(p.got.data, p.got.w, p.got.h); p.w = p.got.w; p.h = p.got.h; free(p.got.data); p.got.data = nullptr; p.state = 3; d.laid_for = 0; keep_moving = true; }
                    if (p.state == 4 && d.laid_for) d.laid_for = 0, p.state = 4, p.w = -1;
                    float h = p.w > 0 && p.h > 0 ? a.w * (float)p.h / (float)p.w : a.w * .56f, k = clamp01(b.link >= 0 ? pressed(id) : 0);
                    if (h > wide * 1.6f) h = wide * 1.6f;
                    Rect r = { x + a.x, y, a.w, h };
                    if (p.image) image(p.image, r.scaled(1 - .02f * k), 12, { 0, 0, 1, 1 }); else box(r, 12, theme.soft);
                    if (can && b.link >= 0 && button(id, r)) open = d.links[b.link];
                    continue;
                }
                if (y < -40 || y > H) continue;
                if (b.image == -3) { box({ x, y, wide, .8f }, 0, theme.line); continue; }
                Face f;
                float size, lead;
                look_of(b, f, size, lead);
                if (b.quote) box({ x + 2, y - 1, 3, lead + 2 }, 1.5f, with(theme.accent, .5f));
                bool l = b.link >= 0;
                if (l) {
                    float k = clamp01(pressed(id));
                    /* A link is one thing, even over several words. */
                    float left = x + a.x - (b.link == last_link && b.before == 1 && i && d.at[i - 1].y == a.y ? size * .3f : 0);
                    Rect r = { left, y - 1, x + a.x + a.w - left, lead + 2 };
                    if (k > .01f) box(r.inset(-1.5f), 5, with(theme.accent, .16f * k));
                    if (can) { hot(id, r.inset(-2)); if (clicked(id)) open = d.links[b.link]; }
                    last_link = b.link;
                }
                text(f, size, x + a.x, y + lead * .5f + size * .35f, l ? theme.accent : b.image == -2 || b.style & style_quiet ? theme.quiet : theme.text, d.words + b.text);
            }
            web_scroll.most = fmaxf(0, d.tall + top - low + 110);
            if (open) { buzz("light"); visit(open); }
        } else if (page && !loading) {
            char h[200];
            host_of(h, sizeof h, page->url);
            symbol(sym_globe, { W / 2, H * .34f }, 66, theme.quiet);
            text_in(Bold, 21, W / 2, H * .34f + 72, W - 60, theme.text, h, Center);
            int n = wrap(Regular, 16, 0, 0, 290, 22, theme.quiet, page->error, false);
            (void)n;
            wrap(Regular, 16, W / 2 - 145, H * .34f + 104, 290, 22, theme.quiet, page->error);
        }
        Color sheet = theme.dark ? theme.page : hex(0xffffff);
        box({ 0, 0, W, safe_top + 2 }, 0, sheet);
        box({ 0, safe_top + 2, W, 16 }, 0, sheet, with(sheet, 0));
        box({ 0, nav_top - 84, W, 84 }, 0, with(sheet, 0), with(sheet, .96f));
        box({ 0, nav_top, W, H - nav_top }, 0, with(sheet, .96f), sheet);
    }
    /* The bar at the bottom, where a thumb reaches it. */
    float y = low - 62, side = 14, room = W - 2 * side, h = 48;
    static Spring wide_bar(0, .34f, .88f);
    wide_bar.aim(typing ? 1 : 0);
    if (wide_bar.step(dt)) keep_moving = true;
    float k = clamp01(wide_bar.value), step = 56;
    behind({ 0, y - 34, W, h + 70 });
    if (k < .98f) {
        State s = now;
        now.alpha *= 1 - k;
        if (typing) now.live = false;
        Rect a = glass_button(0x7002, { side, y, h, h }, h / 2, control(24, 0).tint, true), b = glass_button(0x7003, { W - side - h, y, h, h }, h / 2, control(24, 0).tint, true);
        symbol(sym_back, { a.mx() - 1, a.my() }, 22, with(theme.text, page || loading ? 1 : .3f));
        symbol(loading ? sym_cross : sym_reload, { b.mx(), b.my() }, 21, with(theme.text, page || loading ? 1 : .3f));
        if (clicked(0x7002)) { buzz("light"); if (loading) { ++wanted; loading = false; if (page) field_set(bar, page->url); else field_set(bar, ""); } else if (page) go_past(); }
        if (clicked(0x7003)) { buzz("light"); if (loading) { ++wanted; loading = false; } else if (page) { char u[2000]; snprintf(u, sizeof u, "%s", page->url); go(u); } }
        now = s;
    }
    Rect f = { side + step * (1 - k), y, room - 2 * step * (1 - k), h };
    if (typing) {
        Lens g = control(h / 2, 0);
        lens(f, g);
        symbol(sym_search, { f.x + 24, f.my() }, 18, theme.quiet);
        bool tapped;
        field_line(bar, 0x7004, { f.x + 42, f.y, f.w - 84, f.h }, "Search or type an address", true, tapped);
        if (tapped) keyboard_show();
        symbol(sym_cross, { f.x + f.w - 23, f.my() }, 17, theme.quiet);
        if (button(0x7005, { f.x + f.w - 44, f.y, 44, f.h })) { if (bar.len) field_set(bar, ""); else typing = false; }
        keyboard_for(&bar, type_plain, "go");
        if (keyboard_entered()) { char t[1200]; snprintf(t, sizeof t, "%s", address); typing = false; browser_open(t); }
    } else {
        Rect q = glass_button(0x7006, f, h / 2, control(24, 0).tint, true);
        char t[200] = "Search or type an address";
        const char *u = loading ? loading_url : page ? page->url : nullptr;
        if (u) host_of(t, sizeof t, u);
        bool safe = u && !strncmp(u, "https:", 6), article = page && !loading && page->main_from >= 0 && !page->error[0];
        float tw = fminf(width(Medium, 16, t), q.w - 90);
        if (safe) symbol(sym_lock, { q.mx() - tw / 2 - 12, q.my() - .5f }, 14, theme.quiet);
        text_in(u ? Medium : Regular, 16, q.mx() + (safe ? 4 : 0), q.my() + 5.6f, q.w - 90, u ? theme.text : theme.quiet, t, Center);
        if (progress.value < .995f && loading) box({ q.x + 22, q.y + q.h - 6, (q.w - 44) * progress.value, 2.4f }, 1.2f, theme.accent);
        if (article) {
            symbol(sym_lines, { q.x + q.w - 24, q.my() }, 18, whole ? theme.quiet : theme.accent);
            hot(0x7007, { q.x + q.w - 46, q.y, 46, q.h });
            if (clicked(0x7007)) { whole = !whole; web_scroll = Scroll(); buzz("light"); }
        }
        if (clicked(0x7006)) { typing = true; if (!page) field_set(bar, ""); else bar.caret = bar.len; if (page && !loading) field_set(bar, ""); keyboard_show(); }
    }
}
