/* The keyboard: letters, numbers, emoji, and words it guesses, corrects and learns. */
#include "apps.h"
#include <ctype.h>
#include <stdlib.h>
#include <strings.h>

static Field *field;
static int kind, asked_kind;
static Field *asked;
static const char *enter_word = "return", *asked_enter;
static Spring up(0, .36f, .94f);
static bool entered, hidden;
static int layer, shifted;                              /* letters, 123, #+=, emoji; shift: no, once, always */
static double shift_at;
#define KEY(n) (0x3000u + (uint32_t)(n))
enum { key_shift = 60, key_erase, key_layer, key_emoji, key_space, key_enter, key_more, key_word = 70, key_group = 80, key_face = 100 };

/* ---- words ---- */

static char *word_text;
static const char *words[15000];
static int nwords;
struct Known { char a[24], b[24]; int n; };             /* b alone: a word of the person's own; both: words that follow each other */
static Known known[1600];
static int nknown;
static bool known_changed;
static double known_at;
#define LEARNED HOMES "learned"

/* What often comes after a word, before the keyboard has learned how this person writes. */
static const char follows[] =
    "|. I The I'm |i am have don't |i'm not going so |i'll be do see |i've been got never |you are can have |we are can have |they are were have |he is was has |she is was has |it is was will |it's a not so "
    "|the best first same |a lot good few |to be the get |of the my course |and I the then |in the a my |on the my it |for the a you |with the you my |at the home work |is a the not |are you we the |was a the so "
    "|how are is do |what are is do |where are is do |when I you the |why are is do |who is are was |that is was I |this is was one |my name favorite friend |your name own phone |not sure going a |can you I we "
    "|do you not it |don't know want have |want to a the |need to a the |going to on out |have a to been |has been a to |will be not have |would be like you |could be you have |should be I we |let me us you "
    "|let's go do see |thank you |thanks for so again |good morning night job |see you the it |love you it the |miss you it |on my the way |my way |right now |of course |i think |so much good I |very much good nice "
    "|please let help make |be a able there |been a so there |if you I it |but I it the |because I it of |just a got want |about the it you |from the my a |get a the it |go to back home |make sure it a |like a that it "
    "|happy birthday to |new year one app |next week time to |last night week time |this morning week weekend |look at like forward |looking forward for at |talk to about later |call me you |tell me you them |know what how that "
    "|sounds good like great |no problem one way |all the of my |one of more day |some of more time |more than of and |out of the there |up to with and |i was |did you not |didn't know want have |hope you it to |work on with today |open the it a "
    "|as well soon a |there is are was |here is are and |time to for is |day of and to |they're not going all |we're going not all |you're welcome not the |that's a good what |what's up the going |";

static const char faces[] =
    "|love \u2764|heart \u2764|happy \U0001f60a|smile \U0001f604|lol \U0001f602|haha \U0001f602|funny \U0001f923|sad \U0001f622|cry \U0001f62d|angry \U0001f621|mad \U0001f620|cool \U0001f60e|fire \U0001f525|hot \U0001f975|cold \U0001f976|party \U0001f389|congratulations \U0001f389|birthday \U0001f382|cake \U0001f370"
    "|yes \U0001f44d|ok \U0001f44c|okay \U0001f44c|good \U0001f44d|great \U0001f44f|thanks \U0001f64f|please \U0001f64f|hi \U0001f44b|hello \U0001f44b|bye \U0001f44b|wow \U0001f62e|tired \U0001f634|sleep \U0001f634|night \U0001f319|sun \u2600|star \u2b50|rain \U0001f327|snow \u2744|music \U0001f3b5|song \U0001f3b6|movie \U0001f3ac"
    "|game \U0001f3ae|games \U0001f3ae|phone \U0001f4f1|computer \U0001f4bb|photo \U0001f4f7|car \U0001f697|bus \U0001f68c|plane \u2708|rocket \U0001f680|home \U0001f3e0|house \U0001f3e0|school \U0001f4da|book \U0001f4d6|money \U0001f4b0|coffee \u2615|tea \U0001f375|beer \U0001f37a|pizza \U0001f355|burger \U0001f354|food \U0001f354|apple \U0001f34e"
    "|banana \U0001f34c|dog \U0001f436|cat \U0001f431|fish \U0001f41f|bird \U0001f426|flower \U0001f338|tree \U0001f333|water \U0001f4a7|boat \u26f5|ship \U0001f6a2|harbor \u2693|beach \U0001f3d6|gift \U0001f381|christmas \U0001f384|king \U0001f451|win \U0001f3c6|football \U0001f3c8|basketball \U0001f3c0|soccer \u26bd|idea \U0001f4a1|time \u23f0|work \U0001f4bc|baby \U0001f476|kiss \U0001f618|think \U0001f914|sick \U0001f912|strong \U0001f4aa|eyes \U0001f440|";

static void load_words()
{
    if (word_text) return;
    word_text = whole_file(PLACES "/system/etc/harbor/words", nullptr, 1 << 20);
    if (!word_text) { word_text = (char *)calloc(1, 1); return; }
    for (char *save, *w = strtok_r(word_text, "\n", &save); w && nwords < 15000; w = strtok_r(nullptr, "\n", &save)) words[nwords++] = w;
    if (char *t = whole_file(LEARNED, nullptr, 1 << 18)) {
        for (char *save, *l = strtok_r(t, "\n", &save); l && nknown < 1600; l = strtok_r(nullptr, "\n", &save)) {
            Known &k = known[nknown];
            k = Known();
            char *tab = strchr(l, '\t'), *two = tab ? strchr(tab + 1, '\t') : nullptr;
            if (!two) continue;
            *tab = *two = 0;
            snprintf(k.a, sizeof k.a, "%s", l);
            snprintf(k.b, sizeof k.b, "%s", tab + 1);
            k.n = atoi(two + 1);
            nknown++;
        }
        free(t);
    }
}

static void save_learned()
{
    if (!known_changed || clock_now - known_at < 4) return;
    known_changed = false;
    FILE *f = fopen(LEARNED, "w");
    if (!f) return;
    for (int i = 0; i < nknown; i++) fprintf(f, "%s\t%s\t%d\n", known[i].a, known[i].b, known[i].n);
    fclose(f);
}

static int rank_of(const char *w) { for (int i = 0; i < nwords; i++) if (!strcasecmp(words[i], w)) return i; return -1; }
static Known *learned(const char *a, const char *b) { for (int i = 0; i < nknown; i++) if (!strcasecmp(known[i].b, b) && !strcasecmp(known[i].a, a)) return &known[i]; return nullptr; }

static void learn(const char *a, const char *b)
{
    if (strlen(b) > 22 || strlen(a) > 22 || !*b) return;
    Known *k = learned(a, b);
    if (!k) {
        if (nknown == 1600) { int least = 0; for (int i = 1; i < nknown; i++) if (known[i].n < known[least].n) least = i; k = &known[least]; } else k = &known[nknown++];
        *k = Known();
        snprintf(k->a, sizeof k->a, "%s", a);
        snprintf(k->b, sizeof k->b, "%s", b);
    }
    k->n++;
    known_changed = true;
    known_at = clock_now;
}

/* How likely a finger hits one key when it means another. */
static float slip(char a, char b)
{
    static const char *const rows[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
    float x[2] = { 0, 0 }, y[2] = { 0, 0 };
    char c[2] = { a, b };
    for (int i = 0; i < 2; i++) { bool found = false; for (int r = 0; r < 3 && !found; r++) if (const char *p = strchr(rows[r], c[i])) if (*p) { x[i] = (float)(p - rows[r]) + (r == 1 ? .4f : r == 2 ? 1.4f : 0); y[i] = (float)r; found = true; } if (!found) return 1; }
    float d = hypotf(x[0] - x[1], y[0] - y[1]);
    return d < 1.5f ? .55f : 1.15f;
}

static float differs(const char *typed, int n, const char *w, int m, float most)
{
    float row[3][26];
    if (n > 24 || m > 24) return 99;
    for (int j = 0; j <= m; j++) row[0][j] = (float)j * .95f;
    for (int i = 1; i <= n; i++) {
        float *a = row[(i - 1) % 3], *b = row[i % 3], *z = row[(i + 1) % 3], least = 99;
        b[0] = (float)i * .95f;
        char t = (char)tolower(typed[i - 1]);
        for (int j = 1; j <= m; j++) {
            char c = (char)tolower(w[j - 1]);
            float v = a[j - 1] + (t == c ? 0 : slip(t, c));
            v = fminf(v, b[j - 1] + (c == '\'' ? .12f : strchr("aeiou", c) ? .48f : j > 1 && c == tolower(w[j - 2]) ? .5f : .90f));       /* a letter left out */
            v = fminf(v, a[j] + (i > 1 && t == tolower(typed[i - 2]) ? .5f : .90f));                            /* one too many */
            if (i > 1 && j > 1 && t == tolower(w[j - 2]) && tolower(typed[i - 2]) == c) v = fminf(v, z[j - 2] + .5f);     /* two in the wrong order */
            b[j] = v;
            least = fminf(least, v);
        }
        if (least > most) return 99;
    }
    return row[n % 3][m];
}

/* The three words offered, and whether the middle one will take the place of what was typed. */
static char offer[3][40];
static bool will_correct;
static char undone[24];                                 /* a correction the person took back */
static char last_word[24], last_before[24];

static bool part_of_word(char c) { return isalpha((unsigned char)c) || c == '\''; }

static void find_word(char *out, char *before)
{
    out[0] = before[0] = 0;
    if (!field) return;
    int e = field->caret, s = e;
    while (s && part_of_word(field->text[s - 1])) s--;
    if (e - s < 24) { memcpy(out, field->text + s, (size_t)(e - s)); out[e - s] = 0; }
    int q = s;
    while (q && field->text[q - 1] == ' ') q--;
    if (!q || strchr(".!?\n", field->text[q - 1])) { strcpy(before, "."); return; }
    int p = q;
    while (p && part_of_word(field->text[p - 1])) p--;
    if (q - p < 24) { memcpy(before, field->text + p, (size_t)(q - p)); before[q - p] = 0; }
}

static void as_typed(char *w, const char *typed, bool start)
{
    bool all = typed[0] && typed[1];
    for (const char *p = typed; *p; p++) if (islower((unsigned char)*p)) all = false;
    if (all && strlen(typed) > 1) for (; *w; w++) *w = (char)toupper(*w);
    else if (isupper((unsigned char)typed[0]) || start) w[0] = (char)toupper(w[0]);
}

static void guess(const char *w, const char *before)
{
    for (auto &o : offer) o[0] = 0;
    will_correct = false;
    if (!field || kind == type_plain || kind == type_command) return;
    int n = (int)strlen(w), got = 0;
    char found[3][40] = { "", "", "" };
    auto take = [&](const char *c) {
        for (int i = 0; i < got; i++) if (!strcasecmp(found[i], c)) return;
        if (got < 3) snprintf(found[got++], 40, "%s", c);
    };
    bool start = !strcmp(before, ".");
    if (!n) {
        /* The next word: what this person wrote before comes first. */
        for (int turn = 0; turn < 3; turn++) {
            const Known *best = nullptr;
            for (int i = 0; i < nknown; i++) if (known[i].a[0] && !strcasecmp(known[i].a, before) && known[i].n > 1 && (!best || known[i].n > best->n)) {
                bool had = false;
                for (int j = 0; j < got; j++) had |= !strcasecmp(found[j], known[i].b);
                if (!had) best = &known[i];
            }
            if (best) take(best->b);
        }
        char key[32];
        snprintf(key, sizeof key, "|%s ", before);
        for (char *p = key; *p; p++) *p = (char)tolower(*p);
        if (const char *p = strstr(follows, key)) {
            p += strlen(key);
            while (*p && *p != '|') { char c[24]; int k = 0; while (*p && *p != ' ' && *p != '|') { if (k < 23) c[k++] = *p; p++; } c[k] = 0; if (k) take(c); if (*p == ' ') p++; }
        }
        static const char *const usual[] = { "the", "and", "to", "I", "is" };
        for (const char *u : usual) take(u);
        for (int i = 0; i < 3; i++) { snprintf(offer[i], 40, "%s", found[i]); if (start) offer[i][0] = (char)toupper(offer[i][0]); }
        return;
    }
    int exact = rank_of(w);
    Known *own = learned("", w);
    bool is_word = exact >= 0 || (own && own->n >= 2);
    /* Words that begin like this, the usual ones first; those that often follow the last word are lifted. */
    float best[3] = { 1e9f, 1e9f, 1e9f };
    const char *pick[3] = { nullptr, nullptr, nullptr };
    auto rate = [&](const char *c, float score) {
        for (int i = 0; i < 3; i++) if (pick[i] && !strcasecmp(pick[i], c)) return;
        for (int i = 0; i < 3; i++) if (score < best[i]) { for (int j = 2; j > i; j--) { best[j] = best[j - 1]; pick[j] = pick[j - 1]; } best[i] = score; pick[i] = c; return; }
    };
    for (int i = 0; i < nknown; i++) if (!strncasecmp(known[i].b, w, (size_t)n) && strlen(known[i].b) > (size_t)n && known[i].n > 1 && (!known[i].a[0] || !strcasecmp(known[i].a, before))) rate(known[i].b, -10.f * (float)known[i].n - (known[i].a[0] ? 40.f : 0.f));
    for (int i = 0, seen = 0; i < nwords && seen < 6; i++) if (!strncasecmp(words[i], w, (size_t)n) && words[i][n]) { rate(words[i], (float)i); seen++; }
    /* What was meant, if this is no word. */
    const char *meant = nullptr;
    if (!is_word && n >= 2 && strcasecmp(w, undone)) {
        float least = n <= 3 ? .75f : n <= 5 ? 1.25f : 1.9f;
        least += .9f;
        for (int i = 0; i < nwords; i++) {
            int m = (int)strlen(words[i]);
            if (m < n - 2 || m > n + 2) continue;
            float d = differs(w, n, words[i], m, least);
            if (d > (n <= 3 ? .75f : n <= 5 ? 1.25f : 1.9f)) continue;
            if (tolower(words[i][0]) != tolower(w[0])) d += .35f;
            d += log2f((float)i + 8) * .062f;
            if (d < least) { least = d; meant = words[i]; }
        }
        /* Unfinished, it may still become a longer word: then nothing is forced. */
    }
    if (!strcasecmp(w, "i")) { snprintf(offer[1], 40, "I"); will_correct = w[0] == 'i'; }
    else if (meant) { snprintf(offer[1], 40, "%s", meant); as_typed(offer[1], w, false); will_correct = choice.correct; }
    else if (exact >= 0 && isupper((unsigned char)words[exact][0]) && islower((unsigned char)w[0])) { snprintf(offer[1], 40, "%s", words[exact]); will_correct = choice.correct; }
    int at = 0;
    if (offer[1][0]) { snprintf(offer[0], 40, "%s", w); if (pick[0] && strcasecmp(pick[0], offer[1])) snprintf(offer[2], 40, "%s", pick[0]); else if (pick[1]) snprintf(offer[2], 40, "%s", pick[1]); as_typed(offer[2], w, false); }
    else {
        static const int order[3] = { 1, 0, 2 };
        for (int i = 0; i < 3 && at < 3; i++) if (pick[i]) { snprintf(offer[order[at]], 40, "%s", pick[i]); as_typed(offer[order[at++]], w, false); }
    }
    char key[32];
    snprintf(key, sizeof key, "|%s ", will_correct ? offer[1] : w);
    for (char *p = key; *p; p++) *p = (char)tolower(*p);
    if (const char *p = strstr(faces, key)) { p += strlen(key); int k = 0; while (p[k] && p[k] != '|' && k < 12) k++; memcpy(offer[2], p, (size_t)k); offer[2][k] = 0; }
}

/* ---- writing ---- */

void field_set(Field &f, const char *s) { snprintf(f.text, (size_t)f.cap, "%s", s); f.len = f.caret = (int)strlen(f.text); }

void field_insert(Field &f, const char *s)
{
    int n = (int)strlen(s);
    if (f.len + n >= f.cap) return;
    memmove(f.text + f.caret + n, f.text + f.caret, (size_t)(f.len - f.caret + 1));
    memcpy(f.text + f.caret, s, (size_t)n);
    f.len += n;
    f.caret += n;
}

static void erase(Field &f)
{
    if (!f.caret) return;
    int s = f.caret;
    do s--; while (s && ((f.text[s] & 0xc0) == 0x80 || !memcmp(f.text + s, "\xef\xb8\x8f", 3)));
    memmove(f.text + s, f.text + f.caret, (size_t)(f.len - f.caret + 1));
    f.len -= f.caret - s;
    f.caret = s;
}

static void replace_word(const char *with)
{
    while (field->caret && part_of_word(field->text[field->caret - 1])) erase(*field);
    field_insert(*field, with);
}

static void finish_word()
{
    char w[24], before[24];
    find_word(w, before);
    last_word[0] = 0;
    if (!w[0] || kind == type_plain || kind == type_command) return;
    guess(w, before);
    if (will_correct && offer[1][0] && strcmp(offer[1], w)) {
        snprintf(last_before, sizeof last_before, "%s", w);
        snprintf(last_word, sizeof last_word, "%.23s", offer[1]);
        replace_word(offer[1]);
        find_word(w, before);
    }
    if (rank_of(w) < 0) learn("", w);
    if (rank_of(w) >= 0 || learned("", w)) learn(before, w);
}

static void after_change()
{
    if (!field || layer) return;
    if (shifted == 2) return;
    int c = field->caret;
    while (c && field->text[c - 1] == ' ') c--;
    bool start = kind != type_plain && kind != type_command && (!c || field->text[c - 1] == '\n' || (strchr(".!?", field->text[c - 1]) && c < field->caret));
    shifted = start;
}

static void type(const char *s)
{
    if (!field) return;
    if (kind != type_plain && kind != type_command && !part_of_word(s[0]) && strlen(s) == 1) finish_word();
    /* Two spaces end a sentence. */
    if (s[0] == ' ' && field->caret > 1 && field->text[field->caret - 1] == ' ' && isalnum((unsigned char)field->text[field->caret - 2]) && kind == type_text) { erase(*field); field_insert(*field, ". "); }
    else if (strchr(".,!?", s[0]) && !s[1] && kind == type_text && field->caret > 1 && field->text[field->caret - 1] == ' ' && isalpha((unsigned char)field->text[field->caret - 2]) && last_word[0] == 1) { erase(*field); field_insert(*field, s); }
    else field_insert(*field, s);
    if (layer == 0 && shifted == 1) shifted = 0;
    if (layer == 1 && (s[0] == ' ' || s[0] == '\'')) layer = 0;
    after_change();
}

static void rub_out()
{
    if (!field) return;
    /* Right after a correction, the first step back brings back what was typed. */
    if (last_word[0] > 1 && field->caret > 1 && field->text[field->caret - 1] == ' ') {
        int n = (int)strlen(last_word);
        if (field->caret > n && !memcmp(field->text + field->caret - 1 - n, last_word, (size_t)n)) {
            erase(*field);
            replace_word(last_before);
            snprintf(undone, sizeof undone, "%s", last_before);
            last_word[0] = 0;
            after_change();
            return;
        }
    }
    last_word[0] = 0;
    erase(*field);
    after_change();
}

/* ---- emoji ---- */

static Scroll face_scroll;
static char recent[24][8];
static int nrecent = -1;

static void load_recent()
{
    if (nrecent >= 0) return;
    nrecent = 0;
    char t[400];
    if (read_file(HOMES "emoji", t, sizeof t)) for (char *save, *w = strtok_r(t, " \n", &save); w && nrecent < 24; w = strtok_r(nullptr, " \n", &save)) snprintf(recent[nrecent++], 8, "%s", w);
}

static void use_face(const char *s)
{
    int i = 0;
    while (i < nrecent && strcmp(recent[i], s)) i++;
    if (i == nrecent && nrecent < 24) nrecent++;
    if (i > 23) i = 23;
    for (; i > 0; i--) memcpy(recent[i], recent[i - 1], 8);
    snprintf(recent[0], 8, "%s", s);
    char t[400] = "";
    for (i = 0; i < nrecent; i++) { strcat(t, recent[i]); strcat(t, " "); }
    write_file(HOMES "emoji", t, strlen(t));
}

/* ---- the keys ---- */

struct Look { Color board, key, dim, text, quiet; };

static bool key(int n, Rect r, const char *label, Symbol s, const Look &l, bool dim, bool strong = false, float size = 24)
{
    float k = clamp01(pressed(KEY(n)));
    hot(KEY(n), r.inset(-3), hot_key);
    Rect q = stretch(KEY(n), r);
    Color c = strong ? theme.accent : dim ? l.dim : l.key;
    if (k > .01f) glow({ q.mx(), q.my() + 3 }, fminf(q.w * .6f, 40) + 20, with(theme.accent, .16f * k));
    if (!theme.dark) box({ r.x, r.y + 1.2f, r.w, r.h }, 9, hex(0x5a6070, .32f));
    box(q, 9, mix(c, hex(0xffffff), theme.dark ? .05f : 0), c);
    if (k > .01f) shine(KEY(n), q, 9, with(theme.accent, .55f));
    Color t = strong ? hex(0xffffff) : l.text;
    if (label) text(Regular, size, q.mx(), q.my() + size * .335f, t, label, Center); else symbol(s, { q.mx(), q.my() }, 24, t);
    return clicked(KEY(n));
}

/* The letter under the finger, in a drop of glass above it. */
static void drop(Rect r, const char *label, float k)
{
    if (k < .02f) return;
    float w = lerp(r.w, 58, k), h = lerp(r.h, 60, k), x = fmaxf(4, fminf(W - w - 4, r.mx() - w / 2)), y = r.y - 14 * k - h * .82f;
    behind({ x - 20, y - 20, w + 40, h + 40 });
    Lens g;
    g.radius = 18;
    g.blur = 7;
    g.opacity = clamp01(k * 1.6f);
    g.tint = theme.dark ? hex(0x5a5f68, .62f) : hex(0xffffff, .74f);
    lens({ x, y, w, h }, g);
    text(Regular, 34 * k, x + w / 2, y + h / 2 + 12 * k, with(theme.text, k), label, Center);
}

void keyboard_for(Field *f, int k, const char *enter) { asked = f; asked_kind = k; asked_enter = enter; }
bool keyboard_entered() { bool e = entered; entered = false; return e; }
float keyboard_top() { return H - up.value * (H - nav_top + 270); }
bool keyboard_hide() { if (!asked && !field) return false; hidden = true; return up.target > .5f; }
void keyboard_show() { hidden = false; }
void keyboard_forget() { nknown = 0; known_changed = false; nrecent = 0; undone[0] = 0; }

static void letters_layer(float y, float wide, float left, const Look &l)
{
    static const char *const rows[3][3] = { { "qwertyuiop", "asdfghjkl", "zxcvbnm" }, { "1234567890", "-/:;()$&@\"", ".,?!'" }, { "[]{}#%^*+=", "_\\|~<>`@&\"", ".,?!'" } };
    float gap = 6, one = (wide - gap * 9) / 10, tall = 43, step = 54;
    static char label[40][2];
    int id = 0, down = -1;
    Rect at[40];
    for (int row = 0; row < 3; row++) {
        const char *s = rows[layer][row];
        int n = (int)strlen(s);
        float w = one, x;
        if (row < 2) x = left + (wide - (w * (float)n + gap * (float)(n - 1))) / 2;
        else { if (layer) w = (wide - 2 * (one * 1.35f + 14) - gap * (float)(n - 1)) / (float)n; x = left + (wide - (w * (float)n + gap * (float)(n - 1))) / 2; }
        for (int i = 0; i < n; i++, id++) {
            label[id][0] = layer || !shifted ? s[i] : (char)toupper(s[i]);
            label[id][1] = 0;
            at[id] = { x + (w + gap) * (float)i, y + step * (float)row, w, tall };
            if (key(id, at[id], label[id], sym_dot, l, false)) type(label[id]);
            if (pressed(KEY(id)) > .02f && held(KEY(id)) > 0) down = id;
        }
    }
    float side = one * 1.35f, y2 = y + step * 2;
    if (!layer) {
        if (key(key_shift, { left, y2, side, tall }, nullptr, shifted ? sym_shift_on : sym_shift, l, true)) {
            if (clock_now - shift_at < .35) shifted = 2; else shifted = shifted ? 0 : 1;
            shift_at = clock_now;
        }
        if (shifted == 2) box({ left + side / 2 - 7, y2 + tall - 9, 14, 2 }, 1, l.text);
    } else if (key(key_more, { left, y2, side, tall }, layer == 1 ? "#+=" : "123", sym_dot, l, true, false, 15)) layer = 3 - layer;
    static double next_rub;
    double h = held(KEY(key_erase));
    if (h > .42 && clock_now > next_rub) { rub_out(); if (h > 1.8) for (int i = 0; i < 4; i++) rub_out(); next_rub = clock_now + .075; }
    if (key(key_erase, { left + wide - side, y2, side, tall }, nullptr, sym_erase, l, true) && next_rub < clock_now - .2) { rub_out(); buzz("light"); }
    if (down >= 0) drop(at[down], label[down], clamp01(pressed(KEY(down))));
}

static void faces_layer(float y, float wide, float left, const Look &l)
{
    load_recent();
    float tall = 54 * 3, cell = wide / 8;
    Rect view = { 0, y - 4, W, tall };
    State was = now;
    now.clip = { now.ox + view.x, now.oy + view.y, view.w, view.h };
    now.clip_radius = 0;
    hot(KEY(99), view, hot_scroll, &face_scroll);
    float cy = y - face_scroll.y, group_y[13];
    const char *p = emoji_all;
    int id = 0, chosen = 0;
    char hit[8] = "";
    for (int g = -1; g < emoji_ngroups; g++) {
        int n = g < 0 ? nrecent : emoji_groups[g];
        group_y[g + 1] = cy + face_scroll.y - y;
        if (cy - y <= 6) chosen = g + 1;
        for (int i = 0; i < n; i++) {
            char one[8] = "";
            if (g < 0) memcpy(one, recent[i], 8); else { const char *q = p; next(q); memcpy(one, p, (size_t)(q - p)); one[q - p] = 0; p = q; }
            Rect r = { left + cell * (float)(i % 8), cy + 46 * (float)(i / 8), cell, 46 };
            id++;
            if (r.y + r.h < view.y || r.y > view.y + view.h) continue;
            uint32_t k = KEY(key_face + id);
            float d = clamp01(pressed(k));
            text(Regular, 29 * (1 + .25f * d), r.mx() - 18 * (1 + .25f * d), r.my() + 10, l.text, one);
            if (button(k, r)) memcpy(hit, one, 8);
        }
        cy += 46 * ceilf((float)n / 8) + (n ? 10 : 0);
    }
    face_scroll.most = fmaxf(0, cy + face_scroll.y - y - tall);
    now = was;
    if (hit[0]) { field_insert(*field, hit); use_face(hit); buzz("light"); }
    /* The groups, each by its first face. */
    float y3 = y + 54 * 2 + 58, w = (wide - 2 * 52 - 12) / (float)(emoji_ngroups + 1);
    p = emoji_all;
    for (int g = 0; g <= emoji_ngroups; g++) {
        float x = left + 58 + w * (float)g;
        if (g == chosen) box({ x + w / 2 - 16, y3 + 5, 32, 32 }, 16, l.dim);
        if (!g) symbol(sym_clock, { x + w / 2, y3 + 21 }, 20, l.quiet);
        else { char one[8]; const char *q = p; next(q); memcpy(one, p, (size_t)(q - p)); one[q - p] = 0; text(Regular, 18, x + w / 2 - 11, y3 + 27, with(l.text, g == chosen ? 1 : .62f), one); for (int i = 0; i < emoji_groups[g - 1]; i++) next(p); }
        if (button(KEY(key_group + g), { x, y3, w, 43 })) { face_scroll.y = fminf(group_y[g], face_scroll.most); face_scroll.v = 0; }
    }
    if (key(key_layer, { left, y3, 52, 43 }, "abc", sym_dot, l, true, false, 16)) { layer = 0; after_change(); }
    if (key(key_erase, { left + wide - 52, y3, 52, 43 }, nullptr, sym_erase, l, true)) { rub_out(); buzz("light"); }
}

bool keyboard_draw()
{
    if (asked != field && asked) { field = asked; kind = asked_kind; enter_word = asked_enter; layer = 0; shifted = 0; last_word[0] = 0; hidden = false; load_words(); after_change(); }
    if (!asked) hidden = false;
    if (asked) { kind = asked_kind; enter_word = asked_enter; }
    up.aim(asked && !hidden ? 1 : 0);
    if (!asked && up.value < .001f) field = nullptr;
    asked = nullptr;
    up.step(dt);
    touch_many = up.target > .5f;
    save_learned();
    if (up.value < .002f || !field) return up.moving();
    struct Kept { Theme t; ~Kept() { theme = t; } } kept = { theme };
    if (page_dark) theme = theme_for(true);
    static const Look lights = { hex(0xd3d7de), hex(0xffffff), hex(0xb6bcc8), hex(0x14181e), hex(0x4a5160) }, darks = { hex(0x1f2023), hex(0x46484d), hex(0x34363b), hex(0xffffff), hex(0xa8acb4) };
    const Look &l = theme.dark ? darks : lights;
    State was = now;
    now.live = up.target > .5f;
    float top = keyboard_top(), wide = fminf(W - 13, 560), left = (W - wide) / 2, y = top + 50;
    hot(KEY(98), { 0, top, W, H - top }, hot_key);       /* nothing behind it is touched */
    behind({ 0, top - 30, W, 120 });
    Lens g;
    g.radius = 30;
    g.blur = 16;
    g.tint = with(l.board, .90f);
    g.shadow = .7f;
    lens({ -1, top, W + 2, H - top + 40 }, g);
    box({ 0, top + 60, W, H - top }, 0, l.board);
    char w[24], before[24];
    find_word(w, before);
    static char seen_w[24] = "\1", seen_b[24];
    static int seen_len = -1;
    if (strcmp(w, seen_w) || strcmp(before, seen_b) || seen_len != field->len) { strcpy(seen_w, w); strcpy(seen_b, before); seen_len = field->len; guess(w, before); }
    /* The words it offers. */
    if (kind == type_text || kind == type_line) for (int i = 0; i < 3; i++) {
        float cw = (wide - 8) / 3;
        Rect r = { left + 4 + cw * (float)i, top + 5, cw, 40 };
        uint32_t id = KEY(key_word + i);
        bool strong = i == 1 && will_correct;
        if (i) box({ r.x - .4f, r.y + 9, .8f, 22 }, 0, with(l.text, .14f));
        if (!offer[i][0]) continue;
        if (strong) box(r.inset(3), 12, with(l.text, theme.dark ? .14f : .60f), with(theme.dark ? l.text : hex(0xffffff), theme.dark ? .14f : .60f));
        float k = clamp01(pressed(id));
        if (k > .01f) { shine(id, r.inset(3), 12, with(theme.accent, .7f)); }
        char t[48];
        bool literal = i == 0 && offer[1][0] && will_correct;
        snprintf(t, sizeof t, literal ? "\u201c%s\u201d" : "%s", offer[i]);
        text_in(Regular, 17, r.mx(), r.my() + 6, r.w - 14, strong ? l.text : l.quiet, t, Center);
        if (button(id, r)) {
            bool face = (unsigned char)offer[i][0] >= 0x80;
            char put[48];
            snprintf(put, sizeof put, "%s ", offer[i]);
            if (literal) { snprintf(undone, sizeof undone, "%.23s", offer[0]); learn("", offer[0]); learn("", offer[0]); }
            if (face) { if (field->caret && field->text[field->caret - 1] != ' ') field_insert(*field, " "); field_insert(*field, put); use_face(offer[i]); }
            else { replace_word(put); char nw[24]; snprintf(nw, sizeof nw, "%.23s", offer[i]); learn(before, nw); }
            last_word[0] = 0;
            if (shifted == 1) shifted = 0;
            after_change();
            buzz("light");
        }
    }
    if (layer == 3) faces_layer(y, wide, left, l);
    else {
        letters_layer(y, wide, left, l);
        float y3 = y + 54 * 3, a = 46, gap = 6, e = 92;
        if (key(key_layer, { left, y3, a, 43 }, layer ? "abc" : "123", sym_dot, l, true, false, 16)) { layer = layer ? 0 : 1; after_change(); }
        if (key(key_emoji, { left + a + gap, y3, a, 43 }, nullptr, sym_smile, l, true)) { layer = 3; face_scroll = Scroll(); }
        if (key(key_space, { left + 2 * (a + gap), y3, wide - 2 * (a + gap) - e - gap, 43 }, "space", sym_dot, l, false, false, 16)) type(" ");
        bool lines = kind == type_text;
        if (key(key_enter, { left + wide - e, y3, e, 43 }, lines ? nullptr : enter_word, sym_enter, l, true, !lines, 16)) { if (lines) type("\n"); else { if (kind == type_line) finish_word(); entered = true; } buzz("light"); }
    }
    now = was;
    return true;
}
