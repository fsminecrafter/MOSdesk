/*
 * symbols.h - finds where a name is defined, for Code's "Go to definition"
 *
 * There is no compiler behind it: it looks at one line at a time and says how
 * much the line looks like the definition of a name. The best line of all
 * files wins. Uses syntax.h's helpers; tests/code_tests.c runs it on a PC.
 */
#ifndef CODE_SYMBOLS_H
#define CODE_SYMBOLS_H

/* the word at i, 0 when it is not `w` as a whole word */
static int sy_word(const char* s, int n, int i, const char* w, int wn) {
    if (i < 0 || i + wn > n || memcmp(s + i, w, (size_t)wn) != 0) return 0;
    if (i > 0 && hs_word((unsigned char)s[i - 1])) return 0;
    return i + wn >= n || !hs_word((unsigned char)s[i + wn]);
}
static int sy_skip(const char* s, int n, int i) { while (i < n && (s[i] == ' ' || s[i] == '\t')) i++; return i; }
/* the next `c` from i on, or n */
static int sy_find(const char* s, int n, int i, char c) { while (i < n && s[i] != c) i++; return i; }
static int sy_is(const char* s, int n, int i, const char* w) { int k = (int)strlen(w); return sy_word(s, n, i, w, k) ? k : 0; }

/* How much line s[0..n) looks like the definition of `w`: 0 not at all ...
 * 100 certainly. *at is the column of the name. */
static int definition_score(int lang, const char* s, int n, const char* w, int wn, int* at) {
    int i, a, p, e, best = 0;
    if (n > 0 && s[n - 1] == '\r') n--;
    a = sy_skip(s, n, 0);
    if (a >= n) return 0;
    for (p = a; p + wn <= n; p++) {
        int sc = 0, prev;
        if (s[p] != w[0] || !sy_word(s, n, p, w, wn)) continue;
        e = sy_skip(s, n, p + wn);
        /* the word before it */
        prev = p; while (prev > 0 && (s[prev - 1] == ' ' || s[prev - 1] == '\t' || s[prev - 1] == '*' || s[prev - 1] == '&')) prev--;
        i = prev; while (i > 0 && hs_word((unsigned char)s[i - 1])) i--;
        if (lang == LANG_PY) {
            if (sy_is(s, n, i, "def") || sy_is(s, n, i, "class")) sc = 100;
            else if (p == a && e < n && s[e] == '=' && !(e + 1 < n && s[e + 1] == '=')) sc = a ? 30 : 60;
        } else if (lang == LANG_LUA || lang == LANG_JS) {
            if (sy_is(s, n, i, "function") || sy_is(s, n, i, "class")) sc = 100;
            else if (sy_is(s, n, i, "local") || sy_is(s, n, i, "const") || sy_is(s, n, i, "let") || sy_is(s, n, i, "var")) sc = 70;
        } else if (lang == LANG_SH) {
            if (sy_is(s, n, i, "function") || (p == a && e + 1 < n && s[e] == '(' && s[e + 1] == ')')) sc = 100;
            else if (p == a && e < n && s[e] == '=') sc = 60;
        } else if (lang == LANG_MAKE) {
            if (p == 0 && e < n && (s[e] == ':' || s[e] == '=' || s[e] == '?')) sc = 90;
        } else if (lang == LANG_JAVA) {
            if (s[a] == '/' || s[a] == '*' || sy_is(s, n, a, "return") || sy_is(s, n, a, "import")) return 0;
            if (sy_is(s, n, i, "class") || sy_is(s, n, i, "interface") || sy_is(s, n, i, "enum") || sy_is(s, n, i, "record")) sc = 100;
            else if (sy_is(s, n, i, "new") || sy_is(s, n, i, "else") || sy_is(s, n, i, "throw") || sy_is(s, n, i, "case")) sc = 0;
            else if (prev > a && (hs_word((unsigned char)s[prev - 1]) || s[prev - 1] == '>' || s[prev - 1] == ']')) {     /* a type before it */
                if (e < n && s[e] == '(') sc = s[n - 1] == ';' && sy_find(s, n, e, '{') == n ? 60 : 95;
                else if (e < n && (s[e] == ';' || (s[e] == '=' && !(e + 1 < n && s[e + 1] == '=')))) sc = a <= 4 ? 80 : 45;
            }
        } else if (lang == LANG_C) {
            int last = n; while (last > 0 && (s[last - 1] == ' ' || s[last - 1] == '\t')) last--;
            if (s[a] == '/' || s[a] == '*') return 0;                          /* a comment */
            if (s[a] == '#') {
                int d = sy_skip(s, n, a + 1);
                if (sy_is(s, n, d, "define") && sy_skip(s, n, d + 6) == p) sc = 95;
            } else if (sy_is(s, n, i, "struct") || sy_is(s, n, i, "union") || sy_is(s, n, i, "enum") ||
                       sy_is(s, n, i, "class") || sy_is(s, n, i, "namespace")) {
                if (e >= n || s[e] == '{' || s[e] == ':') sc = 100;            /* struct name { */
                else if (s[e] == ';') sc = 20;
            } else if (sy_is(s, n, i, "using") && e < n && s[e] == '=') sc = 95;
            else if (sy_is(s, n, a, "typedef") && e < n && s[e] == ';') sc = 95;
            else if (s[a] == '}' && e < n && s[e] == ';') sc = 90;             /* } name; ends a typedef */
            else if (s[a] == '}' && e < n && s[e] == '[') sc = 60;
            else if (sy_is(s, n, a, "return") || sy_is(s, n, a, "else") || sy_is(s, n, a, "goto") || sy_is(s, n, a, "case")) sc = 0;
            else if (e < n && s[e] == '(' && (a == 0 || a <= 4) &&
                     (prev < p ? prev > a && hs_word((unsigned char)s[prev - 1]) : (p >= 2 && s[p - 1] == ':' && s[p - 2] == ':'))) {
                int depth = 0, k = e, lastc = last ? s[last - 1] : 0;
                for (; k < n; k++) { if (s[k] == '(') depth++; else if (s[k] == ')' && --depth == 0) break; }
                if (k < n && lastc == ';' && sy_find(s, n, k, '{') == n) sc = a ? 15 : 40;     /* a declaration */
                else if (k < n && sy_skip(s, n, k + 1) < n && s[sy_skip(s, n, k + 1)] == ',') sc = 0;
                else sc = a ? 50 : 100;
            } else if (e < n && (s[e] == '=' || s[e] == ';' || s[e] == ',' || s[e] == '[') && prev < p && prev > a - 1 && prev > 0 &&
                       (hs_word((unsigned char)s[prev - 1]) || s[prev - 1] == ',')) {
                if (s[e] == '=' && e + 1 < n && s[e + 1] == '=') sc = 0;
                else if (sy_is(s, n, a, "extern")) sc = 35;
                else sc = a ? 45 : 85;                                         /* a variable, or a member of a struct */
            } else if (p == a && a && e < n && (s[e] == ',' || s[e] == '=') && a <= 8) sc = s[e] == ',' ? 42 : 12;     /* an enum's name */
            else if (p == a && a && e >= n && a <= 8) sc = 25;
        }
        if (sc > best) { best = sc; *at = p; }
    }
    return best;
}

/* The best line of a text: its score, *pos is the name's place in it. `skip`
 * is a place whose own line does not count (where the search started), -1 for none. */
static int definition_find(int lang, const char* t, int len, const char* w, int wn, int skip, int* pos) {
    int a = 0, best = 0;
    while (a < len) {
        int e = sy_find(t, len, a, '\n'), at = 0;
        if (!(skip >= a && skip <= e) && e - a >= wn && e - a < 2000) {
            int sc = definition_score(lang, t + a, e - a, w, wn, &at);
            if (sc > best) { best = sc; *pos = a + at; }
        }
        a = e + 1;
    }
    return best;
}

/* Blanks the comments of a C text, so its words are only names. */
static void drop_comments(char* t, int n) {
    int i = 0, k; char q;
    while (i < n) {
        if (t[i] == '"' || t[i] == '\'') { for (q = t[i++]; i < n && t[i] != q && t[i] != '\n'; i++) if (t[i] == '\\') i++; i++; }
        else if (t[i] == '/' && i + 1 < n && (t[i + 1] == '/' || t[i + 1] == '*')) {
            k = t[i + 1] == '*';
            for (t[i] = t[i + 1] = ' ', i += 2; i < n; i++) {
                if (k ? t[i] == '/' && t[i - 1] == '*' : t[i] == '\n') break;
                if (i > 1 && t[i - 1] == '*') t[i - 1] = ' ';
                if (t[i] != '*') t[i] = ' ';
            }
            if (k && i < n) t[i - 1] = t[i] = ' ';
        } else i++;
    }
}

/* An #include line: 1 for "name", 2 for <name>, 0 for none. */
static int include_name(const char* s, int n, char* out, int cap) {
    int i = sy_skip(s, n, 0), o = 0; char end;
    if (i >= n || s[i] != '#') return 0;
    i = sy_skip(s, n, i + 1);
    if (!sy_is(s, n, i, "include")) return 0;
    i = sy_skip(s, n, i + 7);
    if (i >= n || (s[i] != '"' && s[i] != '<')) return 0;
    end = s[i] == '"' ? '"' : '>';
    for (i++; i < n && s[i] != end && o < cap - 1; i++) out[o++] = s[i];
    out[o] = 0;
    return i < n && s[i] == end && o ? (end == '"' ? 1 : 2) : 0;
}

/* Is there a main function in this C or C++ text? */
static int has_main(const char* t, int len) {
    int a = 0, at;
    while (a < len) {
        int e = sy_find(t, len, a, '\n');
        if (e - a >= 6 && hs_alpha((unsigned char)t[a])) {
            if (definition_score(LANG_C, t + a, e - a, "main", 4, &at) >= 100) return 1;
            if (sy_is(t, len, a, "main") && a + 4 < e && t[sy_skip(t, len, a + 4)] == '(') return 1;    /* the type on the line above */
        }
        a = e + 1;
    }
    return 0;
}

/* ---- Java ---- */
/* Is there a main method: "void main(", with or without public static? */
static int java_has_main(const char* t, int len) {
    int i = 0, k;
    while (i < len) {
        if (t[i] == '/' && i + 1 < len && t[i + 1] == '/') { i = sy_find(t, len, i, '\n'); continue; }
        if (t[i] == '/' && i + 1 < len && t[i + 1] == '*') {
            for (i += 2; i + 1 < len && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
            i += 2; continue;
        }
        if (sy_is(t, len, i, "void")) {
            k = sy_skip(t, len, i + 4);
            if (k > i + 4 && sy_is(t, len, k, "main")) {
                k = sy_skip(t, len, k + 4);
                if (k < len && t[k] == '(') return 1;
            }
        }
        i++;
    }
    return 0;
}
/* The name in "package a.b;" as "a.b"; "" without one. Returns how many
 * folders deep it is. */
static int java_package(const char* t, int len, char* out, int cap) {
    int a = 0, e, k, o = 0, deep;
    out[0] = 0;
    while (a < len) {
        e = sy_find(t, len, a, '\n');
        k = sy_skip(t, e, a);
        if (sy_is(t, e, k, "package") && k + 7 < e && (t[k + 7] == ' ' || t[k + 7] == '\t')) {
            for (k += 7; k < e && t[k] != ';' && o < cap - 1; k++)
                if (t[k] == '.' || hs_word((unsigned char)t[k])) out[o++] = t[k];
            out[o] = 0;
            for (deep = o > 0, k = 0; k < o; k++) deep += out[k] == '.';
            return deep;
        }
        if (sy_is(t, e, k, "import") || sy_is(t, e, k, "class") || sy_is(t, e, k, "public")) break;
        a = e + 1;
    }
    return 0;
}
#endif
