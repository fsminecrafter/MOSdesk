/*
 * problems.h - reads the messages of gcc, g++ and ld for Code
 *
 * Only text in, numbers out: no window, no files, so tests/code_tests.c runs
 * it on a PC. The lines it knows:
 *
 *     /w/a.c:5:3: error: expected ';'           a problem with line and column
 *     /w/a.c:5:(.text+0x16): undefined ...      a problem the linker found
 *     a.c:(.text+0x16): undefined ...           the same without a line
 *     /gcc/bin/ld: cannot find -lfoo: ...       a problem in no file
 *                      from /w/a.c:3:           only a place (to click on)
 */
#ifndef CODE_PROBLEMS_H
#define CODE_PROBLEMS_H

enum { MSG_NONE = 0, MSG_PLACE, MSG_NOTE, MSG_WARNING, MSG_ERROR };

typedef struct {
    int kind;                      /* MSG_* */
    int path, pathLen;             /* the file's name in the line (pathLen 0: no file) */
    int line, col;                 /* counted from 1; 0: not said */
    int msg;                       /* where the text of the message starts */
} Message;

static int pm_digit(int c) { return c >= '0' && c <= '9'; }
static int pm_starts(const char* s, int n, int i, const char* w) {
    for (; *w; w++, i++) if (i >= n || s[i] != *w) return 0;
    return 1;
}
static int pm_find(const char* s, int n, int i, const char* w) {
    for (; i < n; i++) if (pm_starts(s, n, i, w)) return i;
    return -1;
}
static int pm_number(const char* s, int n, int* i) {
    int v = 0;
    while (*i < n && pm_digit(s[*i])) { if (v < 100000000) v = v * 10 + (s[*i] - '0'); (*i)++; }
    return v;
}
/* "error: ", "warning: " ... at i: the kind, and *i moves past it */
static int pm_word(const char* s, int n, int* i) {
    static const struct { const char* w; int len, kind; } k[] = {
        { "fatal error: ", 13, MSG_ERROR }, { "error: ", 7, MSG_ERROR }, { "Error: ", 7, MSG_ERROR },
        { "internal compiler error: ", 25, MSG_ERROR }, { "sorry, unimplemented: ", 22, MSG_ERROR },
        { "warning: ", 9, MSG_WARNING }, { "Warning: ", 9, MSG_WARNING }, { "note: ", 6, MSG_NOTE },
    };
    int j;
    for (j = 0; j < (int)(sizeof k / sizeof k[0]); j++)
        if (pm_starts(s, n, *i, k[j].w)) { *i += k[j].len; return k[j].kind; }
    return MSG_NONE;
}

static Message message_read(const char* s, int n) {
    Message m = { MSG_NONE, 0, 0, 0, 0, 0 };
    int a = 0, i, j, kind;
    while (a < n && s[a] == ' ') a++;
    if (pm_starts(s, n, a, "In file included from ")) a += 22;
    else if (pm_starts(s, n, a, "from ")) a += 5;
    else if (a) return m;                                  /* source lines shown under a message */
    /* the file: up to ":<digits>" (a drive's "0:/" is not that) */
    for (i = a; i + 1 < n; i++) if (s[i] == ':' && i > a && pm_digit(s[i + 1])) {
        j = i + 1;
        m.line = pm_number(s, n, &j);
        if (j < n && (s[j] == ':' || s[j] == ',')) {
            m.path = a; m.pathLen = i - a;
            if (s[j] == ':' && j + 1 < n && pm_digit(s[j + 1])) {
                int e = j + 1, c = pm_number(s, n, &e);
                if (e < n && (s[e] == ':' || s[e] == ',')) { m.col = c; j = e; }
            }
            j++;
            while (j < n && s[j] == ' ') j++;
            m.msg = j;
            kind = pm_word(s, n, &m.msg);
            if (!kind && pm_starts(s, n, j, "(.")) {       /* the linker: "(.text+0x16): undefined ..." */
                int e = pm_find(s, n, j, "): ");
                if (e >= 0) { m.msg = e + 3; kind = pm_starts(s, n, m.msg, "warning: ") ? pm_word(s, n, &m.msg) : MSG_ERROR; }
            }
            m.kind = kind ? kind : MSG_PLACE;
            return m;
        }
        m.line = 0;
    }
    if ((i = pm_find(s, n, 0, ":(.")) > 0 && (j = pm_find(s, n, i, "): ")) > 0) {
        int b = i;
        while (b > 0 && !(s[b - 1] == ' ' && s[b - 2 < 0 ? 0 : b - 2] == ':')) b--;
        m.path = b; m.pathLen = i - b; m.msg = j + 3;
        m.kind = pm_starts(s, n, m.msg, "warning: ") ? pm_word(s, n, &m.msg) : MSG_ERROR;
        return m;
    }
    if ((i = pm_find(s, n, 0, "ld: cannot find ")) >= 0) { m.kind = MSG_ERROR; m.msg = i + 4; return m; }
    /* "gcc: error: ...", "cc1: fatal error: ..."; "collect2: error: ld returned ..." only repeats the ones above */
    if ((i = pm_find(s, n, 0, ": ")) > 0 && i < 24 && pm_find(s, i, 0, " ") < 0 && !pm_starts(s, n, 0, "collect2")) {
        i += 2;
        kind = pm_word(s, n, &i);
        if (kind == MSG_ERROR || kind == MSG_WARNING) { m.kind = kind; m.msg = i; }
    }
    return m;
}

/* Where line `at` is after an edit in line `l0` that took `r` line breaks out
 * and put `k` in (`whole`: the edit began at the start of l0). Lines count
 * from 0. *touched is set when the edit changed the line itself. */
static int line_after_edit(int at, int l0, int r, int k, int whole, int* touched) {
    if (at < l0) return at;
    if (at == l0) {
        if (whole && k && !r) return at + k;               /* new lines above it */
        *touched = 1;
        return at;
    }
    if (at <= l0 + r) { *touched = 1; return l0 + k; }
    return at + k - r;
}

/* gcc writes "/w/a.c" for 0:/w/a.c and "/2:/w/a.c" for 2:/w/a.c. */
static void path_to_unix(const char* p, char* out, int cap) {
    int o = 0;
    if (pm_digit(p[0]) && p[1] == ':') { if (p[0] == '0') p += 2; else if (o < cap - 1) out[o++] = '/'; }
    while (*p && o < cap - 1) out[o++] = *p++;
    out[o] = 0;
}
static void path_from_unix(const char* p, int n, char* out, int cap) {
    int o = 0, i = 0;
    if (n > 2 && p[0] == '/' && pm_digit(p[1]) && p[2] == ':') i = 1;
    else if (n && p[0] == '/' && cap > 3) { out[o++] = '0'; out[o++] = ':'; }
    while (i < n && o < cap - 1) out[o++] = p[i++];
    out[o] = 0;
}
#endif
