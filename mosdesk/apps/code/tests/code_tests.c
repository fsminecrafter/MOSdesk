/* Tests for problems.h and symbols.h, on a PC:
 *     gcc -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o /tmp/ct code_tests.c && /tmp/ct */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../syntax.h"
#include "../problems.h"
#include "../symbols.h"

static int failed, done;
#define CHECK(c, ...) do { done++; if (!(c)) { failed++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* exact copy without a 0 at the end, so reading too far is noticed */
static char* cut(const char* s, int* n) { char* p; *n = (int)strlen(s); p = malloc((size_t)*n + !*n); memcpy(p, s, (size_t)*n); return p; }

static void msg(const char* s, int kind, const char* path, int line, int col, const char* text) {
    int n; char* p = cut(s, &n); Message m = message_read(p, n);
    CHECK(m.kind == kind, "%s: kind %d", s, m.kind);
    if (kind && m.kind == kind) {
        CHECK(m.pathLen == (int)strlen(path) && !memcmp(p + m.path, path, strlen(path)), "%s: path '%.*s'", s, m.pathLen, p + m.path);
        CHECK(m.line == line && m.col == col, "%s: at %d:%d", s, m.line, m.col);
        if (text) CHECK(n - m.msg == (int)strlen(text) && !memcmp(p + m.msg, text, strlen(text)), "%s: text '%.*s'", s, n - m.msg, p + m.msg);
    }
    free(p);
}
static void def(int lang, const char* s, const char* w, int lo, int hi, int col) {
    int n, at = -1; char* p = cut(s, &n); int sc = definition_score(lang, p, n, w, (int)strlen(w), &at);
    CHECK(sc >= lo && sc <= hi, "'%s' for %s: %d", s, w, sc);
    if (sc && col >= 0) CHECK(at == col, "'%s' for %s: column %d", s, w, at);
    free(p);
}
static void edit(int at, int l0, int r, int k, int whole, int want, int touched) {
    int t = 0, got = line_after_edit(at, l0, r, k, whole, &t);
    CHECK(got == want && t == touched, "edit at %d l0 %d r %d k %d: %d, touched %d", at, l0, r, k, got, t);
}
static void paths(const char* mos, const char* ux) {
    char b[64];
    path_to_unix(mos, b, sizeof b); CHECK(!strcmp(b, ux), "to unix %s: %s", mos, b);
    path_from_unix(ux, (int)strlen(ux), b, sizeof b); CHECK(!strcmp(b, mos), "from unix %s: %s", ux, b);
}

int main(void) {
    char b[32]; int n, i;
    msg("/w/a.c:5:3: error: 'x' undeclared", MSG_ERROR, "/w/a.c", 5, 3, "'x' undeclared");
    msg("/2:/w/a b.c:15:30: warning: unused variable 'p' [-Wunused-variable]", MSG_WARNING, "/2:/w/a b.c", 15, 30, "unused variable 'p' [-Wunused-variable]");
    msg("0:/w/a.c:5:3: fatal error: q.h: No such file or directory", MSG_ERROR, "0:/w/a.c", 5, 3, "q.h: No such file or directory");
    msg("/w/a.c:5:3: note: each", MSG_NOTE, "/w/a.c", 5, 3, "each");
    msg("/w/a.c:7: error: unterminated", MSG_ERROR, "/w/a.c", 7, 0, "unterminated");
    msg("In file included from /w/a.c:1:", MSG_PLACE, "/w/a.c", 1, 0, NULL);
    msg("In file included from /c++/stl_algo.h:71,", MSG_PLACE, "/c++/stl_algo.h", 71, 0, NULL);
    msg("                 from /w/c.cpp:2:", MSG_PLACE, "/w/c.cpp", 2, 0, NULL);
    msg("/w/s.h:18:25:   required from 'void f()'", MSG_PLACE, "/w/s.h", 18, 25, NULL);
    msg("/w/b.c:5:(.text+0x16): undefined reference to `foo'", MSG_ERROR, "/w/b.c", 5, 0, "undefined reference to `foo'");
    msg("b.c:(.text+0x16): undefined reference to `foo'", MSG_ERROR, "b.c", 0, 0, "undefined reference to `foo'");
    msg("/gcc/bin/ld: /tmp/x.o: in function `main':", MSG_NONE, "", 0, 0, NULL);
    msg("/gcc/bin/ld: cannot find -lfoo: No such file or directory", MSG_ERROR, "", 0, 0, "cannot find -lfoo: No such file or directory");
    msg("cc1: fatal error: nofile.c: No such file or directory", MSG_ERROR, "", 0, 0, "nofile.c: No such file or directory");
    msg("collect2: error: ld returned 1 exit status", MSG_NONE, "", 0, 0, NULL);
    msg("compilation terminated.", MSG_NONE, "", 0, 0, NULL);
    msg("/w/a.c: In function 'main':", MSG_NONE, "", 0, 0, NULL);
    msg("    5 |   x = 3; // a.c:5:3: error: no", MSG_NONE, "", 0, 0, NULL);
    msg("time 12:30:55 done", MSG_PLACE, "time 12", 30, 0, NULL);      /* harmless: no such file */
    msg("", MSG_NONE, "", 0, 0, NULL); msg(":", MSG_NONE, "", 0, 0, NULL); msg(":5:", MSG_NONE, "", 0, 0, NULL);
    msg(":(.x): y", MSG_NONE, "", 0, 0, NULL); msg("a:5", MSG_NONE, "", 0, 0, NULL); msg("a:99999999999999999999:", MSG_PLACE, "a", 999999999, 0, NULL);

    edit(3, 5, 0, 1, 0, 3, 0); edit(5, 5, 0, 0, 0, 5, 1); edit(5, 5, 0, 1, 1, 6, 0); edit(5, 5, 0, 1, 0, 5, 1);
    edit(9, 5, 0, 2, 0, 11, 0); edit(9, 5, 3, 0, 0, 6, 0); edit(7, 5, 3, 1, 0, 6, 1);
    paths("0:/w/a.c", "/w/a.c"); paths("2:/w/a.c", "/2:/w/a.c");
    path_from_unix("a.c", 3, b, sizeof b); CHECK(!strcmp(b, "a.c"), "relative: %s", b);
    path_from_unix("/a/very/long/path/that/does/not/fit/in/here", 43, b, sizeof b); CHECK(strlen(b) == 31, "cut: %s", b);

    def(LANG_C, "static int count(int a) {", "count", 100, 100, 11);
    def(LANG_C, "int count(int a);", "count", 30, 50, 4);
    def(LANG_C, "    count(3);", "count", 0, 0, -1);
    def(LANG_C, "    return count(3);", "count", 0, 0, -1);
    def(LANG_C, "    x = count(3);", "count", 0, 0, -1);
    def(LANG_C, "#define COUNT 4", "COUNT", 95, 95, 8);
    def(LANG_C, "#define OTHER COUNT", "COUNT", 0, 0, -1);
    def(LANG_C, "struct node {", "node", 100, 100, 7);
    def(LANG_C, "struct node* make(void) {", "node", 0, 0, -1);
    def(LANG_C, "struct node* make(void) {", "make", 100, 100, 13);
    def(LANG_C, "} Doc;", "Doc", 90, 90, 2);
    def(LANG_C, "typedef unsigned int uint;", "uint", 95, 95, 21);
    def(LANG_C, "static int clicks;", "clicks", 85, 85, 11);
    def(LANG_C, "static int label, clicks;", "clicks", 85, 85, 18);
    def(LANG_C, "extern int clicks;", "clicks", 30, 40, 11);
    def(LANG_C, "void Shape::draw() {", "draw", 90, 100, 12);
    def(LANG_C, "/* int count(int a) { */", "count", 0, 0, -1);
    def(LANG_C, "    if (count == 3) x();", "count", 0, 0, -1);
    def(LANG_PY, "    def go(self):", "go", 100, 100, 8);
    def(LANG_PY, "go(1)", "go", 0, 0, -1);
    def(LANG_LUA, "local function go(a)", "go", 100, 100, 15);
    def(LANG_SH, "build() {", "build", 100, 100, 0);
    def(LANG_MAKE, "clean:", "clean", 90, 90, 0);
    def(LANG_C, "x", "count", 0, 0, -1); def(LANG_C, "", "x", 0, 0, -1);

    { const char* t = "int go(void);\nint a;\nint go(void)\n{\n}\n"; int pos = -1;
      CHECK(definition_find(LANG_C, t, (int)strlen(t), "go", 2, -1, &pos) == 100 && pos == 25, "find: %d", pos); }
#define INC(s, k, w) do { n = include_name(s, (int)strlen(s), b, sizeof b); CHECK(n == k && (!k || !strcmp(b, w)), "%s: %d %s", s, n, b); } while (0)
    INC("#include \"a.h\"", 1, "a.h"); INC("  # include <sys/x.h> // y", 2, "sys/x.h"); INC("#include X", 0, ""); INC("#include \"", 0, ""); INC("#", 0, "");
#define MAIN(s, w) CHECK(has_main(s, (int)strlen(s)) == w, "main in: %s", s)
    MAIN("int main(void)\n{\n}\n", 1); MAIN("#include <a>\nint main() { }", 1); MAIN("void\nmain (void)\n{", 1);
    MAIN("int domain(void)\n{\n}\n", 0); MAIN("// int main(void)\nint x;\n", 0); MAIN("", 0);

#define JMAIN(s, w) CHECK(java_has_main(s, (int)strlen(s)) == w, "java main in: %s", s)
    JMAIN("class A {\n  public static void main(String[] a) {}\n}", 1); JMAIN("void main() {\n}", 1); JMAIN("static void  main (String... a)", 1);
    JMAIN("// void main()\nclass A {}", 0); JMAIN("/* void main() */", 0); JMAIN("void domain() {}", 0); JMAIN("avoid main()", 0); JMAIN("void main", 0); JMAIN("/*", 0); JMAIN("", 0);
#define PKG(s, d, w) do { n = java_package(s, (int)strlen(s), b, sizeof b); CHECK(n == d && !strcmp(b, w), "package of %s: %d '%s'", s, n, b); } while (0)
    PKG("package a.b.c;\nclass A {}", 3, "a.b.c"); PKG("// x\n\n  package one ;", 1, "one"); PKG("class A {}\npackage b;", 0, ""); PKG("packages a;", 0, ""); PKG("", 0, "");
    def(LANG_JAVA, "    public static int count(int a) {", "count", 90, 100, 22);
    def(LANG_JAVA, "public class Shape extends Base {", "Shape", 90, 100, 13);
    def(LANG_JAVA, "    private final List<String> names = new ArrayList<>();", "names", 70, 90, 31);
    def(LANG_JAVA, "        Shape s = new Shape(3);", "Shape", 0, 0, -1);
    def(LANG_JAVA, "        count(3);", "count", 0, 0, -1);

#define DROP(s, w) do { char* p = cut(s, &n); drop_comments(p, n); CHECK(n == (int)strlen(w) && !memcmp(p, w, strlen(w)), "comments of %s: '%.*s'", s, n, p); free(p); } while (0)
    DROP("a /* b * c **/ d", "a              d"); DROP("a // b\nc", "a     \nc"); DROP("x \"/* no */\" /**/y", "x \"/* no */\"     y");
    DROP("/*/ a */b", "        b"); DROP("'\\'' // q", "'\\''     "); DROP("a /* open", "a        "); DROP("/", "/"); DROP("\"\\", "\"\\");

    /* anything at all: must not read outside the line */
    srand(1);
    for (i = 0; i < 300000; i++) {
        static const char al[] = ":::  (.)/09a5+ldtext;{}#\"<>=*,main"; int k, at; char* p;
        n = rand() % 24; p = malloc((size_t)n + !n);
        for (k = 0; k < n; k++) p[k] = al[(size_t)rand() % (sizeof al - 1)];
        Message m = message_read(p, n);
        if (m.path < 0 || m.pathLen < 0 || m.path + m.pathLen > n || m.msg > n) CHECK(0, "outside: %.*s", n, p);
        definition_score(LANG_C, p, n, "main", 4, &at); has_main(p, n); java_has_main(p, n); java_package(p, n, b, sizeof b); drop_comments(p, n); include_name(p, n, b, sizeof b);
        free(p);
    }
    printf("%d checks, %d failed\n", done, failed);
    return failed != 0;
}
