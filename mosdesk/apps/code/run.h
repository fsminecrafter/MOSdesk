/*
 * run.h - building and running from Code (included by main.c)
 *
 *   - the panel under the text: Output, Problems, Search
 *   - building with gcc, g++, msdk or javac, and running what was built, with its
 *     output shown and what you type handed to it
 *   - problems: the compiler's messages, in the text and as a list
 *   - find in files, go to definition and back, words from included headers
 *   - the New project window and the menu next to Run
 */
#ifndef CODE_RUN_H
#define CODE_RUN_H

#define GCC_BIN   "0:/gcc/bin/"
#define JAVA_BIN  "0:/java/bin/"
#define SDK_INC   "0:/sdk/include"
#define GCC_INC   "0:/gcc/include"
#define PH_HDR    30                   /* the panel's header */

static int is_file(const char* p) { return mos_exists(p) == 1 && mos_is_dir(p) != 1; }
static int ends(const char* s, const char* e) {
    int n = (int)strlen(s), m = (int)strlen(e);
    return n >= m && lang_ext_eq(s + n - m, e);
}
static int is_cxx_file(const char* p) { return ends(p, ".cpp") || ends(p, ".cc") || ends(p, ".cxx"); }
static int is_source_file(const char* p) { return ends(p, ".c") || is_cxx_file(p); }
static int is_java_file(const char* p) { return ends(p, ".java"); }
static void join(char* out, int cap, const char* dir, const char* name) {
    strlcpy_safe(out, dir, (size_t)cap);
    if (out[0] && out[strlen(out) - 1] != '/') cat(out, cap, "/");
    cat(out, cap, name);
}
static int is_drive_root(const char* p) { return strlen(p) <= 3; }

/* A whole file, with a 0 after it; NULL when it cannot be read, or is larger than `max`. */
static char* read_whole(const char* path, long max, int* len) {
    long fd = mos_open(path, SYS_O_RDONLY), size, got = 0, n; char* t;
    if (fd <= 0) return 0;
    size = mos_size(fd);
    if (size < 0 || size > max || !(t = (char*)malloc((size_t)size + 1))) { mos_close(fd); return 0; }
    while (got < size && (n = mos_read(fd, t + got, (size_t)(size - got))) > 0) got += n;
    mos_close(fd);
    t[got] = 0; *len = (int)got;
    return t;
}
static int write_whole(const char* path, const char* text) {
    long fd, n, len = (long)strlen(text), at = 0;
    if (mos_create(path, "text", "txt") < 0) return 0;
    fd = mos_open(path, SYS_O_RDWR);
    if (fd <= 0) return 0;
    while (at < len && (n = mos_fwrite(fd, text + at, (size_t)(len - at))) > 0) at += n;
    mos_close(fd);
    return at == len;
}

/* Every file under a folder; stops when `each` returns 0. */
static int walk(const char* dir, int depth, int (*each)(const char* path)) {
    syscall_dirent_t* e; long n, i; int go = 1;
    if (depth > 8 || !(e = (syscall_dirent_t*)malloc(sizeof(syscall_dirent_t) * DIR_MAX))) return 1;
    n = mos_listdir(dir, e, DIR_MAX);
    if (n > DIR_MAX) n = DIR_MAX;
    for (i = 0; i < n && go; i++) {
        char p[PATH_MAX_];
        if (e[i].hidden || !e[i].name[0]) continue;
        e[i].name[SYSCALL_DIRENT_NAME_SIZE - 1] = 0;
        join(p, sizeof p, dir, e[i].name);
        go = e[i].type == SYSCALL_DIRENT_TYPE_DIR ? walk(p, depth + 1, each) : each(p);
    }
    free(e);
    return go;
}

/* ===========================================================================
 *  Places: go somewhere, and back
 * =========================================================================== */
typedef struct { char path[PATH_MAX_]; int pos; } Place;
static Place back[32]; static int nback;

static void place_push(void) {
    if (D->untitled) return;
    if (nback && back[nback - 1].pos == D->caret && !strcmp(back[nback - 1].path, D->path)) return;
    if (nback == 32) { memmove(back, back + 1, sizeof back - sizeof back[0]); nback--; }
    strlcpy_safe(back[nback].path, D->path, PATH_MAX_); back[nback++].pos = D->caret;
}
static void caret_to(int pos, int sel) {
    int y;
    D->caret = iclamp(pos + sel, 0, D->len); D->anchor = iclamp(pos, 0, D->len);
    D->merge = 0; compOpen = 0;
    calc_layout(); y = line_of(D, D->caret) * LH;
    if (y < D->scrollY + LH || y + 2 * LH > D->scrollY + L.tvh) D->scrollY = y - L.tvh / 3;     /* out of sight: well into view */
    clamp_scroll(); set_want(); reveal();
    focus = F_EDITOR;
}
static void go_back(void) {
    Place p;
    if (!nback) { set_msg("Nothing to go back to", 0); return; }
    p = back[--nback];
    if (open_file(p.path)) caret_to(p.pos, 0);
}
/* line and col count from 1 (0: the start) */
static int go_to(const char* path, int line, int col, int sel) {
    if (tab_find(path) < 0 && !is_file(path)) { set_msg2("Not there any more: ", path, 1); return 0; }
    place_push();
    if (!open_file(path)) return 0;
    line = iclamp(line - 1, 0, D->nl - 1);
    col = col > 0 ? iclamp(col - 1, 0, line_end_(D, line) - D->ls[line]) : first_nonspace(D, line) - D->ls[line];
    caret_to(D->ls[line] + col, sel);
    return 1;
}

/* ===========================================================================
 *  Problems
 * =========================================================================== */
#define PROB_MAX 300
typedef struct { char path[PATH_MAX_]; int line, col; unsigned char kind, touched; char msg[200]; } Problem;
static Problem* probs; static int nprobs, nerrors, nwarnings;

static void probs_clear(void) { nprobs = nerrors = nwarnings = 0; panelSel[PT_PROBLEMS] = panelTop[PT_PROBLEMS] = 0; }
static void prob_add(const Message* m, const char* s, int n, const char* cwd) {
    Problem* p; char name[PATH_MAX_]; int i, k;
    if (!probs && !(probs = (Problem*)malloc(sizeof(Problem) * PROB_MAX))) return;
    if (nprobs >= PROB_MAX) return;
    p = &probs[nprobs]; memset(p, 0, sizeof *p);
    if (m->pathLen) {
        path_from_unix(s + m->path, m->pathLen, name, sizeof name);
        if (path_is_abs(name)) path_resolve(name, p->path, sizeof p->path); else join(p->path, sizeof p->path, cwd, name);
    }
    p->line = m->line; p->col = m->col; p->kind = (unsigned char)m->kind;
    for (i = m->msg, k = 0; i < n && k < (int)sizeof p->msg - 1; i++) p->msg[k++] = s[i];
    for (i = 0; i < nprobs; i++)
        if (probs[i].line == p->line && probs[i].col == p->col && !strcmp(probs[i].msg, p->msg) && !strcmp(probs[i].path, p->path)) return;
    nprobs++;
    if (m->kind == MSG_ERROR) nerrors++; else nwarnings++;
}
/* Called for every edit: problems stay with their lines. */
static void prob_shift(Doc* d, int l0, int r, int k, int whole) {
    int i, t;
    for (i = 0; i < nprobs; i++) {
        if (!probs[i].line || strcmp(probs[i].path, d->path) != 0) continue;
        t = 0;
        probs[i].line = line_after_edit(probs[i].line - 1, l0, r, k, whole, &t) + 1;
        if (t) probs[i].touched = 1;
    }
}
/* the worst problem in a line of the shown document that was not edited since, or NULL */
static const Problem* prob_at(int line) {
    int i; const Problem* best = 0;
    if (D->untitled) return 0;
    for (i = 0; i < nprobs; i++)
        if (probs[i].line == line + 1 && !probs[i].touched && !strcmp(probs[i].path, D->path) && (!best || probs[i].kind > best->kind)) best = &probs[i];
    return best;
}
static uint32_t kind_color(int kind) { return kind == MSG_ERROR ? C_DANGER : kind == MSG_WARNING ? 0xFFE5B95Cu : C_MUTED; }

/* a wavy line under the problem and what it says after the end of its line */
static void draw_line_problems(int line, int y, int x0) {
    int i, x, x1, x2, e = line_end_(D, line), a = D->ls[line]; const Problem* w = prob_at(line);
    if (!w) return;
    for (i = 0; i < nprobs; i++) {
        const Problem* p = &probs[i]; int s, z;
        if (p->line != line + 1 || p->touched || strcmp(p->path, D->path) != 0) continue;
        s = p->col > 0 ? imin(a + p->col - 1, e) : first_nonspace(D, line);
        z = p->col > 0 ? imax(word_end(D, s), s + 1) : e;
        x1 = x0 + cell_of(D, line, s - a) * CW; x2 = imax(x0 + cell_of(D, line, imin(z, e) - a) * CW, x1 + CW);
        for (x = x1; x < x2; x += 2) R(x, y + LH - 4 + ((x - x1) / 2 % 2) * 2, 2, 2, kind_color(p->kind));
    }
    x = x0 + (cell_of(D, line, e - a) + 3) * CW;
    code_text(x, y + text_off(), w->msg, with_alpha(kind_color(w->kind), 0xB0));
}
static void prob_open(int i) {
    Problem* p = &probs[i];
    panelSel[PT_PROBLEMS] = i;
    if (!p->path[0]) { panelTab = PT_OUTPUT; return; }
    go_to(p->path, imax(p->line, 1), p->col, 0);
}
static void prob_step(int dir) {
    int i, k = panelSel[PT_PROBLEMS];
    if (!nprobs) { set_msg("No problems", 0); return; }
    if (!probStepped) { k = dir > 0 ? -1 : 0; probStepped = 1; }
    for (i = 0; i < nprobs; i++) { k = (k + dir + nprobs) % nprobs; if (probs[k].path[0]) break; }
    prob_open(k);
    set_msg(probs[k].msg, probs[k].kind == MSG_ERROR);
}

/* ===========================================================================
 *  The output: text cut into rows as wide as the panel
 * =========================================================================== */
#define OUT_MAX   (256 * 1024)
#define ROWS_MAX  60000
enum { OUT_DIM = 1, OUT_BAD = 2, OUT_GOOD = 3 };                  /* the first byte of a line of Code's own */
static char* ob; static int on, obLine;                          /* the text; where its last line starts */
static int* rows; static int nrows, outCols = 80, outEsc;
static int outFollow = 1;

static void rows_push(int off) { if (nrows < ROWS_MAX) rows[nrows++] = off; }
static void rows_char(void) {                                    /* after ob[on - 1] was added */
    int start = rows[nrows - 1];
    if (ob[on - 1] == '\n') { rows_push(on); return; }
    if (on - start - ((unsigned char)ob[start] < 4) > outCols) rows_push(on - 1);
}
static void rows_all(void) {
    int n = on;
    nrows = 0; rows_push(0);
    for (on = 1; on <= n; on++) rows_char();
    on = n;
}
static int out_ready(void) {
    if (!ob) ob = (char*)malloc(OUT_MAX);
    if (!rows) { rows = (int*)malloc(sizeof(int) * ROWS_MAX); if (rows) { nrows = 1; rows[0] = 0; } }
    return ob && rows;
}
static void out_clear(void) { on = obLine = outEsc = 0; nrows = 0; if (out_ready()) rows_push(0); outFollow = 1; panelTop[PT_OUTPUT] = 0; }
static void build_line(const char* s, int n);
static void out_char(char c) {
    if (on >= OUT_MAX || nrows >= ROWS_MAX - 2) {                 /* full: the first half goes */
        int cut = on / 2; while (cut < on && ob[cut - 1] != '\n') cut++;
        memmove(ob, ob + cut, (size_t)(on - cut)); on -= cut; obLine = imax(0, obLine - cut);
        rows_all();
        if (on >= OUT_MAX) out_clear();
    }
    ob[on++] = c; rows_char();
    if (c == '\n') { build_line(ob + obLine, on - 1 - obLine); obLine = on; }
}
/* what a program printed: colours and cursor movement are left out */
static void out_put(const char* s, long n) {
    static int cr; long i;
    if (!out_ready()) return;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (outEsc == 1) { outEsc = c == '[' ? 2 : 0; continue; }
        if (outEsc == 2) { if (c >= 0x40 && c <= 0x7E) outEsc = 0; continue; }
        if (c == 27) { outEsc = 1; continue; }
        if (c == '\r') { cr = 1; continue; }
        if (cr && c != '\n') { on = obLine; while (nrows > 1 && rows[nrows - 1] > on) nrows--; }     /* starts the line over */
        cr = 0;
        if (c == '\t') { int k = 8 - (on - obLine) % 8; while (k--) out_char(' '); }
        else if (c == 8) { if (on > obLine) { on--; while (nrows > 1 && rows[nrows - 1] > on) nrows--; } }
        else if (c == '\n' || c >= 32) out_char((char)c);
    }
}
static void out_say(int style, const char* a, const char* b, const char* c) {       /* a line of Code's own */
    char m[2] = { (char)style, 0 };
    if (!out_ready()) return;
    if (on > obLine) out_char('\n');
    out_char(m[0]);
    for (; *a; a++) out_char(*a);
    for (; *b; b++) out_char(*b);
    for (; *c; c++) out_char(*c);
    out_char('\n');
}

/* ===========================================================================
 *  Building and running
 * =========================================================================== */
enum { JOB_NONE, JOB_BUILD, JOB_RUN };
static int job, jobRun, jobMsdk, jobJava, jobStopping, jobTimer, jobBusyDots;
static long jobPid, jobStart;
static char jobDir[PATH_MAX_], jobOut[PATH_MAX_], jobName[64];
static char jobClasses[PATH_MAX_], jobMain[200];                 /* Java: where its classes go, and the one to start */
static Doc* jobDoc; static int jobCaret, jobVer;                  /* where the caret was: a failed build only moves it when you waited */
static uint32_t builtHash, jobHash; static char builtOut[PATH_MAX_];
static char inBuf[400]; static int inLen, inEnded;                /* the line being typed for the program */
static char typed[4096]; static int typedLen;

static int have_sdk(void) { return is_file(GCC_BIN "msdk") && is_file(SDK_INC "/minimalos.h"); }
static void panel_show(int tab) { panelOpen = 1; panelTab = tab; calc_layout(); }

static void build_line(const char* s, int n) {
    Message m;
    if (job != JOB_BUILD || (n && (unsigned char)s[0] < 4)) return;
    m = message_read(s, n);
    if (m.kind >= MSG_WARNING) prob_add(&m, s, n, jobDir);
}
static void cat_secs(char* t, int cap, long ms) {
    cat_num(t, cap, (int)(ms / 1000)); cat(t, cap, "."); cat_num(t, cap, (int)(ms / 100 % 10)); cat(t, cap, " s");
}
static void cat_count(char* t, int cap, int n, const char* what) {
    cat_num(t, cap, n); cat(t, cap, " "); cat(t, cap, what); if (n != 1) cat(t, cap, "s");
}

/* a number for everything a program is built from: the same number, the same program */
static uint32_t srcHash; static long srcBytes; static int srcFiles;
static void hash_bytes(const char* s, int n) { while (n-- > 0) srcHash = (srcHash ^ (unsigned char)*s++) * 16777619u; }
static int hash_file(const char* p) {
    int n; char* t;
    if (ends(p, ".run") || ends(p, ".part") || ends(p, ".class")) return 1;
    if (++srcFiles > 600 || srcBytes > (16 << 20)) return 0;
    if (!(t = read_whole(p, 8 << 20, &n))) return 0;
    hash_bytes(p, (int)strlen(p) + 1); hash_bytes(t, n); srcBytes += n;
    free(t);
    return 1;
}

static const char** srcList; static int nsrc;
static int add_source(const char* p) {
    char u[PATH_MAX_ + 2]; char* c; size_t n;
    if (!is_source_file(p) || strstr(p, "/tests/") || strstr(p, "/examples/") || strstr(p, "/Resources/")) return 1;
    if (nsrc >= 500) return 0;
    path_to_unix(p, u, sizeof u); n = strlen(u) + 1;
    if (!(c = (char*)malloc(n))) return 0;
    memcpy(c, u, n); srcList[nsrc++] = c;
    return 1;
}

/* The Java file to start: the open one when it has a main method, or the
 * Main.java at or above it. */
static int find_java(char* file) {
    char dir[PATH_MAX_], p[PATH_MAX_]; int up, java = !D->untitled && is_java_file(D->path);
    if (java && java_has_main(D->text, D->len)) { strlcpy_safe(file, D->path, PATH_MAX_); return 1; }
    if (!java && !D->untitled && is_source_file(D->path)) return 0;
    if (D->untitled) strlcpy_safe(dir, treeRoot, PATH_MAX_); else dir_of(D->path, dir, PATH_MAX_);
    for (up = 0; up < 8 && !is_drive_root(dir); up++) {
        join(file, PATH_MAX_, dir, "Main.java"); if (is_file(file)) return 1;
        if (!strcmp(dir, treeRoot)) break;
        strlcpy_safe(p, dir, sizeof p); dir_of(p, dir, PATH_MAX_);
    }
    if (java) { strlcpy_safe(file, D->path, PATH_MAX_); return 1; }
    return 0;
}

/* What to build: a folder with a main.c or main.cpp at or above the open
 * file, or the file alone when it has its own main(). */
static int find_target(char* dir, char* file, int onlyFile) {
    char p[PATH_MAX_]; int up, src = !D->untitled && is_source_file(D->path);
    file[0] = 0;
    if (D->untitled) strlcpy_safe(dir, treeRoot, PATH_MAX_); else dir_of(D->path, dir, PATH_MAX_);
    if (src && (onlyFile || (!lang_ext_eq(D->name, "main.c") && !lang_ext_eq(D->name, "main.cpp") && has_main(D->text, D->len)))) {
        strlcpy_safe(file, D->path, PATH_MAX_); return 1;
    }
    if (onlyFile) return 0;
    for (up = 0; up < 8 && !is_drive_root(dir); up++) {
        join(p, sizeof p, dir, "main.c"); if (is_file(p)) return 1;
        join(p, sizeof p, dir, "main.cpp"); if (is_file(p)) return 1;
        if (!strcmp(dir, treeRoot)) break;
        strlcpy_safe(p, dir, sizeof p); dir_of(p, dir, PATH_MAX_);
    }
    if (src) { dir_of(D->path, dir, PATH_MAX_); strlcpy_safe(file, D->path, PATH_MAX_); return 1; }
    strlcpy_safe(dir, treeRoot, PATH_MAX_);
    if (is_drive_root(dir)) return 0;
    join(p, sizeof p, dir, "main.c"); if (is_file(p)) return 1;
    join(p, sizeof p, dir, "main.cpp"); return is_file(p);
}

static void job_poll(int t);
static int job_spawn(int kind, const char* const* argv, const char* cwd) {
    mos_spawn_opts_t o = { argv[0], argv, NULL, cwd, NULL, NULL, 0 };
    long pid = mos_spawn_flags(&o, SYS_SPAWN_PIPE | SYS_SPAWN_STDIN);
    if (pid <= 0) { out_say(OUT_BAD, "Could not start ", argv[0], ""); return 0; }
    job = kind; jobPid = pid; jobStart = mos_uptime(); jobStopping = 0; outEsc = 0;
    inLen = inEnded = typedLen = 0; inBuf[0] = 0;
    if (kind == JOB_BUILD) mos_spawn_write_end(pid);
    jobTimer = easyui.settimer(20, job_poll);
    return 1;
}

static void run_built(void) {
    static char words[sizeof runArgs]; const char* a[38]; int n = 0, i = 0, o = 0; char q;
    if (jobJava) {
        static char cp[PATH_MAX_ + 2];
        path_to_unix(jobClasses, cp, sizeof cp);
        a[n++] = JAVA_BIN "java"; a[n++] = "-cp"; a[n++] = cp; a[n++] = jobMain;
    } else a[n++] = jobOut;
    while (runArgs[i] && n < 32) {                                /* words, "several words" */
        while (runArgs[i] == ' ') i++;
        if (!runArgs[i]) break;
        a[n++] = words + o; q = 0;
        for (; runArgs[i] && (q || runArgs[i] != ' '); i++) { if (runArgs[i] == '"') q = !q; else words[o++] = runArgs[i]; }
        words[o++] = 0;
    }
    a[n] = NULL;
    out_say(OUT_DIM, "Running ", base_name(jobOut), runArgs[0] ? " with arguments" : "");
    panel_show(PT_OUTPUT);
    if (job_spawn(JOB_RUN, a, jobDir)) focus = F_PANEL;
}

static int save_changed(void) {
    int i;
    for (i = 0; i < ntabs; i++)
        if (tabs[i]->modified && !tabs[i]->untitled && !do_save_to(tabs[i], tabs[i]->path)) return 0;
    return 1;
}
static void building(const char* what, const char* more) {
    out_clear(); probs_clear(); probStepped = 0;
    if (!panelOpen || panelTab == PT_SEARCH) panel_show(PT_OUTPUT); else panelTab = PT_OUTPUT;
    out_say(OUT_DIM, "Building ", what, more);
    jobDoc = D; jobCaret = D->caret; jobVer = D->ver;
    builtHash = 0;
}
/* Java: javac compiles the file and the ones it uses; the classes go to
 * "classes", next to the folder of the outermost package. */
static void java_start(const char* file, int run) {
    static char root[PATH_MAX_], rootU[PATH_MAX_ + 2], outU[PATH_MAX_ + 2], fileU[PATH_MAX_ + 2];
    const char* a[12]; char p[PATH_MAX_], pkg[120]; char* t; char* dot; int n = 0, len = 0, deep = 0;
    if (!is_file(JAVA_BIN "javac")) {
        out_clear(); panel_show(PT_OUTPUT);
        out_say(OUT_BAD, "Java is not on this drive (0:/java).", "", "");
        out_say(OUT_DIM, "Tick \"Java 25\" in build.sh to get an ISO that has it.", "", "");
        return;
    }
    if (!save_changed()) return;
    pkg[0] = 0;
    if ((t = read_whole(file, 8 << 20, &len))) { deep = java_package(t, len, pkg, sizeof pkg); free(t); }
    for (dir_of(file, root, PATH_MAX_); deep > 0 && !is_drive_root(root); deep--) { strlcpy_safe(p, root, sizeof p); dir_of(p, root, PATH_MAX_); }
    strlcpy_safe(jobDir, root, sizeof jobDir);
    strlcpy_safe(jobName, base_name(file), sizeof jobName);
    if ((dot = strrchr(jobName, '.'))) *dot = 0;
    strlcpy_safe(jobMain, pkg, sizeof jobMain); if (pkg[0]) cat(jobMain, sizeof jobMain, "."); cat(jobMain, sizeof jobMain, jobName);
    join(jobClasses, sizeof jobClasses, root, "classes");
    strlcpy_safe(p, jobMain, sizeof p);
    for (n = 0; p[n]; n++) if (p[n] == '.') p[n] = '/';
    join(jobOut, sizeof jobOut, jobClasses, p); cat(jobOut, sizeof jobOut, ".class");
    jobJava = 1; jobMsdk = 0; jobRun = run;

    srcHash = 2166136261u + (uint32_t)noWarnings; srcBytes = 0; srcFiles = 0;
    jobHash = walk(root, 0, hash_file) ? srcHash : 0;
    if (jobHash && jobHash == builtHash && !strcmp(builtOut, jobOut) && is_file(jobOut)) {
        if (run) { out_clear(); run_built(); }
        else set_msg("Nothing changed since the last build", 0);
        return;
    }
    path_to_unix(root, rootU, sizeof rootU); path_to_unix(jobClasses, outU, sizeof outU); path_to_unix(file, fileU, sizeof fileU);
    n = 0;
    a[n++] = JAVA_BIN "javac"; a[n++] = noWarnings ? "-nowarn" : "-Xlint"; a[n++] = "-g";
    a[n++] = "-sourcepath"; a[n++] = rootU; a[n++] = "-d"; a[n++] = outU; a[n++] = fileU; a[n] = NULL;
    building(base_name(file), "");
    job_spawn(JOB_BUILD, a, root);
}

static int saveThenBuild;                                        /* what to do after Save As: 1 build, 2 build and run */
static void build_start(int run, int onlyFile) {
    static const char* a[560]; static char dirU[PATH_MAX_ + 2], outU[PATH_MAX_ + 2], fileU[PATH_MAX_ + 2], incA[PATH_MAX_ + 16], incB[PATH_MAX_ + 16];
    char dir[PATH_MAX_], file[PATH_MAX_]; int n = 0, i, cxx, msdk, ok;
    if (job) { set_msg(job == JOB_BUILD ? "Still building" : "Still running. Stop it first: Shift+F5", 0); return; }
    if (D->untitled && D->len) { saveThenBuild = run + 1; set_msg("Save it first, with a name such as hello.c", 0); start_save_as(D); return; }
    if (find_java(file)) { java_start(onlyFile && !D->untitled && is_java_file(D->path) ? D->path : file, run); return; }
    if (!find_target(dir, file, onlyFile)) {
        set_msg("Open a C, C++ or Java file first, or make a new project (Ctrl+Shift+N)", 1); return;
    }
    if (!is_file(GCC_BIN "gcc")) {
        out_clear(); panel_show(PT_OUTPUT);
        out_say(OUT_BAD, "The compiler is not on this drive (0:/gcc).", "", "");
        out_say(OUT_DIM, "An ISO made by build.sh has it, unless it was left out there. Start that ISO, or install from it.", "", "");
        return;
    }
    if (!save_changed()) return;
    jobJava = 0;

    strlcpy_safe(jobDir, dir, sizeof jobDir);
    strlcpy_safe(jobName, base_name(file[0] ? file : dir), sizeof jobName);
    if (file[0]) { char* dot = strrchr(jobName, '.'); if (dot) *dot = 0; }
    if ((int)strlen(jobName) > 58) jobName[58] = 0;
    join(jobOut, sizeof jobOut, dir, jobName); cat(jobOut, sizeof jobOut, ".run");
    msdk = jobMsdk = !file[0] && have_sdk();

    /* built already? */
    srcHash = 2166136261u + (uint32_t)(noWarnings + 2 * fullSpeed); srcBytes = 0; srcFiles = 0;
    ok = file[0] ? walk(dir, 8, hash_file) : walk(dir, 0, hash_file);        /* a single file: what lies next to it */
    if (file[0]) hash_bytes(file, (int)strlen(file));
    jobHash = ok ? srcHash : 0;
    jobRun = run;
    if (jobHash && jobHash == builtHash && !strcmp(builtOut, jobOut) && is_file(jobOut)) {
        if (run) { out_clear(); run_built(); }
        else set_msg("Nothing changed since the last build", 0);
        return;
    }

    path_to_unix(dir, dirU, sizeof dirU); path_to_unix(jobOut, outU, sizeof outU);
    if (file[0]) {
        cxx = is_cxx_file(file);
        a[n++] = cxx ? GCC_BIN "g++" : GCC_BIN "gcc";
    } else {
        cxx = 0;
        a[n++] = msdk ? GCC_BIN "msdk" : GCC_BIN "gcc";
    }
    if (!noWarnings) a[n++] = "-Wall";
    a[n++] = "-g1"; a[n++] = "-fdiagnostics-color=never"; a[n++] = "-fdiagnostics-column-unit=byte";
    a[n++] = fullSpeed ? "-O2" : "-Og";                            /* -Og builds three times as fast */
    if (!msdk) a[n++] = "-s";
    a[n++] = "-o"; a[n++] = outU;
    if (file[0]) { path_to_unix(file, fileU, sizeof fileU); a[n++] = fileU; }
    else if (msdk) a[n++] = dirU;
    else {                                                        /* a folder without the SDK: gcc takes all sources */
        strlcpy_safe(incA, "-I", sizeof incA); cat(incA, sizeof incA, dirU); cat(incA, sizeof incA, "/src");
        strlcpy_safe(incB, "-I", sizeof incB); cat(incB, sizeof incB, dirU); cat(incB, sizeof incB, "/include");
        a[n++] = incA; a[n++] = incB;
        srcList = a + n; nsrc = 0; walk(dir, 0, add_source);
        for (i = 0; i < nsrc; i++) cxx |= is_cxx_file(srcList[i]);
        n += nsrc;
        if (cxx) a[n++] = "-lstdc++";
    }
    a[n] = NULL;

    building(file[0] ? base_name(file) : jobName, file[0] ? "" : " (the whole folder)");
    job_spawn(JOB_BUILD, a, dir);
    if (!file[0] && !msdk) for (i = 0; i < nsrc; i++) free((void*)srcList[i]);
}

static const char* crash_text(unsigned v) {
    return v == 14 ? "it used memory that is not its own" : v == 0 ? "it divided by zero" : v == 6 ? "invalid instruction" : v == 13 ? "it used a bad address" : "CPU exception";
}
static void job_ended(const mos_wait_result_t* r) {
    char t[120]; long ms = mos_uptime() - jobStart; int kind = job, stopped = jobStopping;
    easyui.stoptimer(jobTimer); jobTimer = 0;
    if (on > obLine) out_char('\n');
    job = JOB_NONE; jobPid = 0; jobStopping = 0;
    if (kind == JOB_BUILD) {
        t[0] = 0;
        if (stopped) { out_say(OUT_DIM, "Stopped", "", ""); return; }
        if (!r->crashed && !r->killed && r->exit_code == 0) {
            cat(t, sizeof t, " in "); cat_secs(t, sizeof t, ms);
            if (nwarnings) { cat(t, sizeof t, ", "); cat_count(t, sizeof t, nwarnings, "warning"); }
            if (jobMsdk) out_say(OUT_GOOD, "Done", t, "");            /* msdk said what it built */
            else out_say(OUT_GOOD, "Built ", base_name(jobOut), t);
            set_msg2("Built ", base_name(jobOut), 0);
            builtHash = jobHash; strlcpy_safe(builtOut, jobOut, sizeof builtOut);
            tree_refresh();
            if (jobRun) run_built();
            return;
        }
        if (nerrors) { cat(t, sizeof t, ": "); cat_count(t, sizeof t, nerrors, "error"); }
        if (nwarnings) { cat(t, sizeof t, nerrors ? ", " : ": "); cat_count(t, sizeof t, nwarnings, "warning"); }
        out_say(OUT_BAD, "Not built", t, "");
        { char m[140] = "Not built"; cat(m, sizeof m, t); set_msg(m, 1); }
        if (nerrors) {
            int i = 0; while (i < nprobs && (probs[i].kind != MSG_ERROR || !probs[i].path[0])) i++;
            if (i < nprobs) {
                panelTab = PT_PROBLEMS; panelSel[PT_PROBLEMS] = i; probStepped = 1;
                if (D == jobDoc && D->caret == jobCaret && D->ver == jobVer) prob_open(i);
            }
        }
        return;
    }
    if (focus == F_PANEL) focus = F_EDITOR;
    strlcpy_safe(t, " after ", sizeof t); cat_secs(t, sizeof t, ms);
    if (stopped) out_say(OUT_DIM, "Stopped", t, "");
    else if (r->crashed) out_say(OUT_BAD, base_name(jobOut), " crashed: ", crash_text(r->crash_vector));
    else if (r->killed) out_say(OUT_DIM, base_name(jobOut), " was ended", t);
    else {
        if (r->exit_code) { cat(t, sizeof t, ", with exit code "); cat_num(t, sizeof t, r->exit_code); }
        out_say(r->exit_code ? OUT_BAD : OUT_DIM, "Ended", t, "");
    }
}
static void job_feed(void) {
    if (typedLen) {
        long n = mos_spawn_write(jobPid, typed, (size_t)typedLen);
        if (n == (long)SYS_ERR_AGAIN) return;
        if (n <= 0) { typedLen = 0; return; }
        typedLen -= (int)n; memmove(typed, typed + n, (size_t)typedLen);
    }
    if (!typedLen && inEnded == 1) { mos_spawn_write_end(jobPid); inEnded = 2; }
}
static void job_poll(int timer) {
    static char part[4096]; long n = 0; int round, any = 0, dots; mos_wait_result_t r; long w;
    (void)timer;
    if (!job) { easyui.unchanged(); return; }
    if (job == JOB_RUN) job_feed();
    for (round = 0; round < 8; round++) {                         /* 32 KB at a time leaves room for keys and drawing */
        n = mos_spawn_read(jobPid, part, sizeof part);
        if (n <= 0) break;
        if (!jobStopping) out_put(part, n);
        any = 1;
    }
    dots = (int)((mos_uptime() - jobStart) / 400);
    if (n > 0 || n == (long)SYS_ERR_AGAIN) {
        if (!any && (job != JOB_BUILD || dots == jobBusyDots)) easyui.unchanged();
        jobBusyDots = dots;
        return;
    }
    memset(&r, 0, sizeof r);
    w = mos_waitpid(jobPid, MOS_WAIT_NOHANG, &r);
    if (w == (long)SYS_ERR_AGAIN) { easyui.unchanged(); return; }
    job_ended(&r);
}
static void job_stop(void) {
    if (!job) { set_msg("Nothing is running", 0); return; }
    if (jobStopping) return;
    jobStopping = 1;
    mos_task_end((uint64_t)jobPid);
}

/* ===========================================================================
 *  Find in files
 * =========================================================================== */
#define HITS_MAX   1000
#define SR_FILES   4000
typedef struct { char path[PATH_MAX_]; int line, col; char text[140]; } Hit;
static Hit* hits; static int nhits, srTimer, srAt, srCount, srIn, srLen, srCase;
static char (*srPath)[PATH_MAX_]; static char srWord[160];

static int sr_add(const char* p) { if (srCount >= SR_FILES) return 0; strlcpy_safe(srPath[srCount++], p, PATH_MAX_); return 1; }
static void search_text(const char* path, const char* t, int len) {
    int p = 0, line = 1, ls = 0, before = nhits;
    for (; p + srLen <= len && nhits < HITS_MAX; p++) {
        if (t[p] == '\n') { line++; ls = p + 1; continue; }
        if (!eq_at(t + p, srWord, srLen, srCase)) continue;
        {
            Hit* h = &hits[nhits++]; int a = ls, k = 0;
            strlcpy_safe(h->path, path, PATH_MAX_); h->line = line; h->col = p - ls + 1;
            while (a < p && (t[a] == ' ' || t[a] == '\t')) a++;
            if (p - a > 60) a = p - 40;
            while (a < len && t[a] != '\n' && t[a] != '\r' && k < (int)sizeof h->text - 1) { h->text[k++] = t[a] == '\t' ? ' ' : t[a]; a++; }
            h->text[k] = 0;
        }
        while (p < len && t[p] != '\n') p++;                      /* one hit a line */
        p--;
    }
    if (nhits > before) srIn++;
}
static void sr_tick(int timer) {
    long until = mos_uptime() + 12;
    (void)timer;
    while (srAt < srCount && nhits < HITS_MAX && mos_uptime() < until) {
        const char* p = srPath[srAt++]; int k = tab_find(p), n, i; char* t;
        if (k >= 0) { search_text(p, tabs[k]->text, tabs[k]->len); continue; }
        if (ends(p, ".run") || !(t = read_whole(p, DOC_MAX, &n))) continue;
        for (i = 0; i < n && i < 1024 && t[i]; i++) {}
        if (i == n || i == 1024) search_text(p, t, n);            /* a 0 early on: not text */
        free(t);
    }
    if (srAt >= srCount || nhits >= HITS_MAX) { easyui.stoptimer(srTimer); srTimer = 0; }
}
static void search_start(const char* q) {
    int i;
    if (!hits) hits = (Hit*)malloc(sizeof(Hit) * HITS_MAX);
    if (!srPath) srPath = (char(*)[PATH_MAX_])malloc((size_t)SR_FILES * PATH_MAX_);
    if (!hits || !srPath) { set_msg("Out of memory", 1); return; }
    strlcpy_safe(srWord, q, sizeof srWord); srLen = (int)strlen(srWord);
    if (!srLen) return;
    for (srCase = i = 0; i < srLen; i++) if (srWord[i] >= 'A' && srWord[i] <= 'Z') srCase = 1;
    nhits = srAt = srCount = srIn = 0; panelSel[PT_SEARCH] = panelTop[PT_SEARCH] = 0;
    walk(treeRoot, 0, sr_add);
    if (!srTimer) srTimer = easyui.settimer(16, sr_tick);
    panel_show(PT_SEARCH); focus = F_PANEL;
}
static void hit_open(int i) { panelSel[PT_SEARCH] = i; go_to(hits[i].path, hits[i].line, hits[i].col, srLen); }

/* ===========================================================================
 *  Go to definition, and the words of included headers
 * =========================================================================== */
static char defWord[64], defPath[PATH_MAX_]; static int defLen, defBest, defPos, defLang;
static int def_try(const char* path) {
    int n, pos = 0, sc; char* t;
    if (lang_for_name(path) != defLang || tab_find(path) >= 0 || !(t = read_whole(path, DOC_MAX, &n))) return 1;
    sc = definition_find(defLang, t, n, defWord, defLen, -1, &pos);
    if (sc > defBest) { defBest = sc; defPos = pos; strlcpy_safe(defPath, path, sizeof defPath); }
    free(t);
    return defBest < 100;
}
static int find_header(const char* name, int kind, char* out) {
    static const char* const at[] = { SDK_INC, GCC_INC, GCC_INC "/c++/15.1.0" };
    char d[PATH_MAX_]; int i;
    if (kind == 1 && !D->untitled) {
        dir_of(D->path, d, sizeof d); join(out, PATH_MAX_, d, name);
        { char r[PATH_MAX_]; path_resolve(out, r, sizeof r); strlcpy_safe(out, r, PATH_MAX_); }
        if (is_file(out)) return 1;
    }
    for (i = 0; i < 3; i++) {
        join(d, sizeof d, treeRoot, i == 0 ? "" : i == 1 ? "src" : "include"); join(out, PATH_MAX_, d, name);
        if (is_file(out)) return 1;
    }
    for (i = 0; i < 3; i++) { join(out, PATH_MAX_, at[i], name); if (is_file(out)) return 1; }
    return 0;
}
static void go_definition(void) {
    int a = word_start(D, D->caret), b = word_end(D, D->caret), l = line_of(D, D->caret), i, pos = 0, sc, own; char name[100], p[PATH_MAX_];
    i = D->lang == LANG_C ? include_name(D->text + D->ls[l], line_end_(D, l) - D->ls[l], name, sizeof name) : 0;
    if (i) {
        if (find_header(name, i, p)) go_to(p, 1, 1, 0); else set_msg2("Not found: ", name, 1);
        return;
    }
    if (b - a < 1 || b - a >= (int)sizeof defWord || D->lang == LANG_TEXT) { set_msg("Put the caret on a name first", 0); return; }
    memcpy(defWord, D->text + a, (size_t)(b - a)); defWord[b - a] = 0; defLen = b - a;
    defLang = D->lang; defPath[0] = 0;
    defBest = definition_find(defLang, D->text, D->len, defWord, defLen, a, &defPos);
    own = cur;
    for (i = 0; i < ntabs && defBest < 100; i++) if (i != cur && tabs[i]->lang == defLang) {
        sc = definition_find(defLang, tabs[i]->text, tabs[i]->len, defWord, defLen, -1, &pos);
        if (sc > defBest) { defBest = sc; defPos = pos; own = i; }
    }
    if (defBest < 100) walk(treeRoot, 0, def_try);
    if (defBest < 85 && defLang == LANG_C) { if (walk(SDK_INC, 7, def_try)) walk(GCC_INC, 7, def_try); }
    if (!defBest) { set_msg2("No definition found: ", defWord, 0); return; }
    place_push();
    if (defPath[0]) { if (!open_file(defPath)) return; } else if (own != cur) tab_activate(own);
    caret_to(defPos, defLen);
}

/* Word completion also knows the headers a C file includes. */
static struct { char* text; int len; } hdr[8]; static int nhdr;
static void comp_headers(const char* pre, int pl) {
    static uint32_t have; uint32_t h = 2166136261u; char name[100], p[PATH_MAX_]; int l, k, pass;
    static Doc fake;
    if (D->lang != LANG_C) return;
    for (pass = 0; pass < 2; pass++) {
        for (l = 0; l < D->nl && l < 300; l++) {
            const char* s = D->text + D->ls[l]; const char* q; int n = line_end_(D, l) - D->ls[l];
            if (!n || (*s != '#' && *s != ' ') || !(k = include_name(s, n, name, sizeof name))) continue;
            for (q = name; *q; q++) h = (h ^ (unsigned char)*q) * 16777619u;
            if (pass && nhdr < 8 && find_header(name, k, p) && tab_find(p) < 0 && (hdr[nhdr].text = read_whole(p, DOC_MAX, &hdr[nhdr].len))) {
                drop_comments(hdr[nhdr].text, hdr[nhdr].len); nhdr++;
            }
        }
        if (pass || h == have) break;
        have = h;
        while (nhdr) free(hdr[--nhdr].text);
    }
    for (k = 0; k < nhdr; k++) { fake.text = hdr[k].text; fake.len = hdr[k].len; comp_collect(&fake, pre, pl, -1); }
}

/* ===========================================================================
 *  The panel
 * =========================================================================== */
enum { PB_STOP, PB_COPY, PB_CLEAR, PB_CLOSE, PB_N };
static int px, py, pw, pRows;                                    /* the panel; how many rows fit under its header */
static int row_h(void) { return panelTab == PT_OUTPUT ? LH : ROW_H; }
static int list_n(void) { return panelTab == PT_PROBLEMS ? nprobs : nhits; }
static int in_visible(void) { return job == JOB_RUN && !jobStopping && inEnded == 0; }
static int out_partial(void) { return on > obLine; }
static int out_total(void) { return nrows - (nrows && !out_partial() ? 1 : 0) + (in_visible() && !out_partial() ? 1 : 0); }
static int panel_total(void) { return panelTab == PT_OUTPUT ? out_total() : list_n(); }

static void panel_geom(void) {
    int c, m;
    px = L.sbw; py = L.H - STATUS_H - L.ph; pw = L.W - L.sbw;
    pRows = imax(1, (L.ph - PH_HDR - 6) / row_h());
    c = imax(20, (pw - 14 - SCROLL_W) / CW);
    if (c != outCols) { outCols = c; if (out_ready()) rows_all(); }
    m = imax(0, panel_total() - pRows);
    if (panelTab == PT_OUTPUT && outFollow) panelTop[PT_OUTPUT] = m;
    panelTop[panelTab] = iclamp(panelTop[panelTab], 0, m);
}
static void ptab_label(int i, char* t, int cap) {
    static const char* const n[] = { "Output", "Problems", "Search" };
    strlcpy_safe(t, n[i], (size_t)cap);
    if (i == PT_PROBLEMS && nprobs) { cat(t, cap, " "); cat_num(t, cap, nprobs); }
    if (i == PT_SEARCH && nhits) { cat(t, cap, " "); cat_num(t, cap, nhits); if (nhits >= HITS_MAX) cat(t, cap, "+"); }
}
static void ptab_rect(int i, int* r) {
    char t[32]; int k; r[0] = px + 6;
    for (k = 0; ; k++) { ptab_label(k, t, sizeof t); r[2] = TW(t) + 20; if (k == i) break; r[0] += r[2]; }
    r[1] = py + 1; r[3] = PH_HDR - 1;
}
static int pbtn_shown(int i) { return i == PB_CLOSE || (i == PB_STOP ? job != 0 : panelTab == PT_OUTPUT && on > 0); }
static void pbtn_rect(int i, int* r) {
    int k; r[0] = px + pw - 4;
    for (k = PB_CLOSE; k >= i; k--) if (pbtn_shown(k)) r[0] -= 28;
    r[1] = py + 3; r[2] = 26; r[3] = 24;
}

static void draw_output(int y0) {
    int i, k, x = px + 12; char t[1100];
    if (!out_ready()) return;
    for (i = 0; i < pRows && panelTop[PT_OUTPUT] + i < nrows; i++) {
        int v = panelTop[PT_OUTPUT] + i, a = rows[v], e = v + 1 < nrows ? rows[v + 1] : on, h = a, n, y = y0 + i * LH; uint32_t c = C_TEXT;
        while (h > 0 && ob[h - 1] != '\n' && a - h < 2000) h--;
        for (n = h; n < on && ob[n] != '\n' && n - h < 1000; n++) {}
        if (n > h && (unsigned char)ob[h] < 4) {
            c = ob[h] == OUT_BAD ? C_DANGER : ob[h] == OUT_GOOD ? 0xFF8FCB7Bu : C_MUTED;
            if (a == h) a++;
        } else if (job == JOB_BUILD || (builtOut[0] || nprobs)) {
            Message m = message_read(ob + h, n - h);
            if (m.kind >= MSG_WARNING) c = kind_color(m.kind);
            else if (n > h && ob[h] == ' ' && nprobs) c = 0xFFA9AEB8u;
        }
        for (k = 0; a < e && ob[a] != '\n' && k < (int)sizeof t - 1; a++) t[k++] = (unsigned char)ob[a] < 127 ? ob[a] : '?';
        t[k] = 0;
        if (hoverId == H_PROW + v) R(px, y, pw - SCROLL_W, LH, 0x12FFFFFF);
        code_text(x, y + text_off(), t, c);
    }
    if (in_visible()) {                                           /* what is being typed */
        int last = nrows - 1, col = out_partial() ? on - rows[last] - (rows[last] < on && (unsigned char)ob[rows[last]] < 4) : 0;
        int y = y0 + (last - panelTop[PT_OUTPUT]) * LH, room = imax(4, outCols - col - 1), from = imax(0, inLen - room);
        if (last - panelTop[PT_OUTPUT] >= 0 && last - panelTop[PT_OUTPUT] < pRows) {
            code_text(x + col * CW, y + text_off(), inBuf + from, g_accent);
            if (focus == F_PANEL && caretOn) R(x + (col + inLen - from) * CW, y + 2, 2, LH - 4, 0xFFE6E6E6);
        }
    }
}
static void draw_list(int y0) {
    int i, tab = panelTab, n = list_n(); char t[260], w[PATH_MAX_ + 20];
    if (!n) {
        const char* s = tab == PT_PROBLEMS ? (job == JOB_BUILD ? "Building..." : "No problems. Build with Ctrl+Shift+B, or build and run with F5.")
                                           : srTimer ? "Searching..." : srWord[0] ? "Nothing found" : "Search all files of the folder with Ctrl+Shift+F.";
        T(px + 14, y0 + 6, s, C_MUTED);
        return;
    }
    for (i = panelTop[tab]; i < n && i < panelTop[tab] + pRows; i++) {
        int y = y0 + (i - panelTop[tab]) * ROW_H, ty = y + (ROW_H - UI_H) / 2, x = px + 14, room = pw - SCROLL_W - 28, ww; const char* path; int line;
        if (i == panelSel[tab]) R(px, y, pw - SCROLL_W, ROW_H, with_alpha(g_accent, focus == F_PANEL ? 0x50 : 0x28));
        else if (hoverId == H_PROW + i) R(px, y, pw - SCROLL_W, ROW_H, C_TAB_HOT);
        if (tab == PT_PROBLEMS) { path = probs[i].path; line = probs[i].line; } else { path = hits[i].path; line = hits[i].line; }
        strlcpy_safe(w, path, sizeof w);
        if (!strncmp(path, treeRoot, strlen(treeRoot))) { const char* q = path + strlen(treeRoot); while (*q == '/') q++; strlcpy_safe(w, q, sizeof w); }
        if (line) { cat(w, sizeof w, ":"); cat_num(w, sizeof w, line); }
        if (tab == PT_PROBLEMS) {
            easyui.fillcircle(x + 3, y + ROW_H / 2, 4, probs[i].touched ? C_GUTTER : kind_color(probs[i].kind)); x += 16;
            fit(t, sizeof t, w, room / 3, 1); ww = TW(t);
            T(px + pw - SCROLL_W - 14 - ww, ty, t, C_MUTED);
            fit(t, sizeof t, probs[i].msg, room - ww - 32, 0);
            T(x, ty, t, probs[i].touched ? C_MUTED : C_TEXT);
        } else {
            fit(t, sizeof t, w, room / 3, 1); ww = imax(TW(t), imin(160, room / 3));
            T(x, ty, t, C_MUTED);
            fit(t, sizeof t, hits[i].text, room - ww - 16, 0);
            T(x + ww + 16, ty, t, C_TEXT);
        }
    }
}
static int psb_thumb(int* ty, int* th) {
    int n = panel_total(), h = L.ph - PH_HDR - 4;
    if (n <= pRows) return 0;
    *th = imax(24, h * pRows / n); *ty = py + PH_HDR + (int)((long)(h - *th) * panelTop[panelTab] / (n - pRows));
    return 1;
}
static void draw_panel(void) {
    static const int icons[PB_N] = { EASYUI_ICON_STOP, EASYUI_ICON_COPY, EASYUI_ICON_TRASH, EASYUI_ICON_CLOSE };
    int i, r[4], ty, th; char t[80];
    if (!L.ph) return;
    panel_geom();
    R(px, py, pw, L.ph, C_TABBAR); R(px, py, pw, 1, hoverId == H_PSPLIT || dragPanel ? g_accent : C_BORDER);
    for (i = 0; i < PT_N; i++) {
        ptab_rect(i, r); ptab_label(i, t, sizeof t);
        if (i == panelTab) R(r[0] + 8, r[1] + r[3] - 3, r[2] - 16, 2, g_accent);
        T(r[0] + 10, r[1] + (r[3] - UI_H) / 2, t, i == panelTab ? 0xFFFFFFFF : hoverId == H_PTAB + i ? C_TEXT : C_MUTED);
    }
    for (i = 0; i < PB_N; i++) if (pbtn_shown(i)) {
        pbtn_rect(i, r);
        if (hoverId == H_PBTN + i) easyui.fillroundrect(r[0], r[1], r[2], r[3], 4, 0xFF33353Au);
        easyui.drawicon(icons[i], r[0] + 5, r[1] + 4, 16, i == PB_STOP ? C_DANGER : 0xFFA9AEB8u);
    }
    t[0] = 0;
    if (job == JOB_BUILD) { strlcpy_safe(t, "Building, ", sizeof t); cat_num(t, sizeof t, (int)((mos_uptime() - jobStart) / 1000)); cat(t, sizeof t, " s"); }
    else if (panelTab == PT_SEARCH && srWord[0]) { strlcpy_safe(t, srTimer ? "Searching, " : "In ", sizeof t); cat_count(t, sizeof t, srIn, "file"); }
    ptab_rect(PT_N - 1, r);
    if (t[0]) { int b[4]; for (i = 0; i < PB_N; i++) if (pbtn_shown(i)) { pbtn_rect(i, b); if (b[0] - 12 - TW(t) > r[0] + r[2]) T(b[0] - 12 - TW(t), py + (PH_HDR - UI_H) / 2, t, C_MUTED); break; } }
    clipr(px, py + PH_HDR, pw, L.ph - PH_HDR);
    if (panelTab == PT_OUTPUT) draw_output(py + PH_HDR + 2); else draw_list(py + PH_HDR + 2);
    if (psb_thumb(&ty, &th)) R(px + pw - SCROLL_W + 2, ty, SCROLL_W - 4, th, hoverId == H_PSB || dragPsb ? 0x99808690 : 0x55808690);
    unclip();
}

static int panel_hover(int x, int y) {
    int i, r[4], ty, th;
    if (!L.ph || x < L.sbw + 3) return H_NONE;
    panel_geom();
    if (y >= py - 3 && y <= py + 2) return H_PSPLIT;
    if (y < py || y >= py + L.ph) return H_NONE;
    if (y < py + PH_HDR) {
        for (i = 0; i < PT_N; i++) { ptab_rect(i, r); if (in_rect(x, y, r)) return H_PTAB + i; }
        for (i = 0; i < PB_N; i++) if (pbtn_shown(i)) { pbtn_rect(i, r); if (in_rect(x, y, r)) return H_PBTN + i; }
        return H_PANEL;
    }
    if (x >= px + pw - SCROLL_W) return psb_thumb(&ty, &th) ? H_PSB : H_PANEL;
    i = (y - py - PH_HDR - 2) / row_h();
    if (i < 0 || i >= pRows) return H_PANEL;
    i += panelTop[panelTab];
    if (panelTab == PT_OUTPUT) {
        int a, e; Message m;                                      /* only lines that name a place are worth a click */
        if (i >= nrows || !ob) return H_PANEL;
        a = rows[i]; while (a > 0 && ob[a - 1] != '\n' && rows[i] - a < 2000) a--;
        for (e = a; e < on && ob[e] != '\n' && e - a < 1000; e++) {}
        m = message_read(ob + a, e - a);
        return m.line && m.pathLen ? H_PROW + i : H_PANEL;
    }
    return i < list_n() ? H_PROW + i : H_PANEL;
}
static void output_open(int row) {
    int a = rows[row], e; Message m; char n[PATH_MAX_], p[PATH_MAX_];
    while (a > 0 && ob[a - 1] != '\n') a--;
    for (e = a; e < on && ob[e] != '\n'; e++) {}
    m = message_read(ob + a, e - a);
    if (!m.line || !m.pathLen) return;
    path_from_unix(ob + a + m.path, m.pathLen, n, sizeof n);
    if (path_is_abs(n)) path_resolve(n, p, sizeof p); else join(p, sizeof p, jobDir, n);
    go_to(p, m.line, m.col, 0);
}
static void output_copy(void) {
    int i, o = 0; char* t = on ? (char*)malloc((size_t)on) : 0;
    if (!t) return;
    for (i = 0; i < on; i++) if ((unsigned char)ob[i] >= 4) t[o++] = ob[i];
    if (clip_store(t, o)) { clipLine = 0; clip_share(); set_msg("Output copied", 0); }
    free(t);
}
static void panel_close(void) { panelOpen = 0; if (focus == F_PANEL) focus = F_EDITOR; }
static int panel_press(int x, int y) {
    int h = panel_hover(x, y), ty, th;
    if (h == H_NONE) return 0;
    if (h == H_PSPLIT) { dragPanel = 1; return 1; }
    focus = F_PANEL; compOpen = 0;
    if (h >= H_PTAB && h < H_PTAB + PT_N) panelTab = h - H_PTAB;
    else if (h >= H_PBTN && h < H_PBTN + PB_N) {
        h -= H_PBTN;
        if (h == PB_STOP) job_stop(); else if (h == PB_COPY) output_copy(); else if (h == PB_CLEAR) out_clear(); else panel_close();
    } else if (h == H_PSB) {
        if (psb_thumb(&ty, &th)) {
            if (y >= ty && y < ty + th) { dragPsb = 1; dragOff = y - ty; }
            else { outFollow = 0; panelTop[panelTab] += y < ty ? -pRows : pRows; }
        }
    } else if (h >= H_PROW) {
        h -= H_PROW;
        if (panelTab == PT_OUTPUT) output_open(h); else if (panelTab == PT_PROBLEMS) { probStepped = 1; prob_open(h); } else hit_open(h);
    }
    return 1;
}
static void panel_scroll(int rowsBy) {
    int m;
    panel_geom(); m = imax(0, panel_total() - pRows);
    panelTop[panelTab] = iclamp(panelTop[panelTab] + rowsBy, 0, m);
    if (panelTab == PT_OUTPUT) outFollow = panelTop[panelTab] >= m;
}
static void panel_drag(int y) {
    int ty, th, h = L.ph - PH_HDR - 4;
    panel_geom();
    if (!psb_thumb(&ty, &th) || h <= th) return;
    panelTop[panelTab] = (int)((long)(y - dragOff - py - PH_HDR) * (panel_total() - pRows) / (h - th));
    outFollow = 0; panel_scroll(0);
}
/* Keys while the panel has them: 1 if the key was used. */
static int panel_key(int key, int mods) {
    int ctrl = (mods & M_CTRL) != 0, c;
    if (key == K_ESC) { focus = F_EDITOR; return 1; }
    if (panelTab != PT_OUTPUT) {
        int n = list_n(), *s = &panelSel[panelTab];
        if (key == K_UP || key == K_DOWN || key == K_PGUP || key == K_PGDN) {
            *s = iclamp(*s + (key == K_UP ? -1 : key == K_DOWN ? 1 : key == K_PGUP ? -pRows : pRows), 0, imax(0, n - 1));
            if (*s < panelTop[panelTab]) panelTop[panelTab] = *s;
            if (*s >= panelTop[panelTab] + pRows) panelTop[panelTab] = *s - pRows + 1;
            return 1;
        }
        if ((key == K_ENTER || key == K_KPENTER) && *s < n) { if (panelTab == PT_PROBLEMS) { probStepped = 1; prob_open(*s); } else hit_open(*s); return 1; }
        return 1;
    }
    if (key == K_PGUP || key == K_PGDN) { panel_scroll(key == K_PGUP ? -pRows : pRows); return 1; }
    if (ctrl && key == K_C) { if (job) job_stop(); else output_copy(); return 1; }
    if (!in_visible()) return 1;
    if (ctrl && key == K_D) {                                     /* what was typed so far still counts */
        if (typedLen + inLen > (int)sizeof typed) { set_msg("The program is not reading what you type", 1); return 1; }
        memcpy(typed + typedLen, inBuf, (size_t)inLen); typedLen += inLen;
        inBuf[inLen] = '\n'; if (inLen) out_put(inBuf, inLen + 1);
        inLen = 0; inBuf[0] = 0; inEnded = 1; job_feed();
        return 1;
    }
    if (ctrl && key == K_V) {
        int i; clip_fetch();
        for (i = 0; i < clipLen && clipbuf[i] != '\n' && inLen < (int)sizeof inBuf - 1; i++) if (clipbuf[i] >= 32) inBuf[inLen++] = clipbuf[i];
        inBuf[inLen] = 0; return 1;
    }
    if (ctrl) return 1;
    outFollow = 1;
    if (key == K_BACKSPACE) { if (inLen) inBuf[--inLen] = 0; return 1; }
    if (key == K_ENTER || key == K_KPENTER) {
        if (typedLen + inLen + 1 > (int)sizeof typed) { set_msg("The program is not reading what you type", 1); return 1; }
        memcpy(typed + typedLen, inBuf, (size_t)inLen); typedLen += inLen; typed[typedLen++] = '\n';
        inBuf[inLen++] = '\n'; out_put(inBuf, inLen); inLen = 0; inBuf[0] = 0;
        job_feed();
        return 1;
    }
    c = key_char(key, mods);
    if (c >= 32 && inLen < (int)sizeof inBuf - 2) { inBuf[inLen++] = (char)c; inBuf[inLen] = 0; }
    return 1;
}

/* ===========================================================================
 *  The menu next to Run, also the list of a dropdown
 * =========================================================================== */
enum { MENU_NONE, MENU_RUN, MENU_KIND };
typedef struct { const char* name; const char* keys; int id; } MenuItem;
static const MenuItem k_runmenu[] = {
    { "Build and run", "F5", CMD_RUN }, { "Build", "Ctrl+Shift+B", CMD_BUILD }, { "Build and run only this file", "", CMD_RUN_FILE },
    { "Stop", "Shift+F5", CMD_STOP }, { "Arguments for the program...", "", CMD_ARGS }, { "Show warnings", "", CMD_WARNINGS },
    { "Optimise fully (builds slower)", "", CMD_FULL_SPEED },
    { "New project...", "Ctrl+Shift+N", CMD_NEW_PROJECT },
};
static const MenuItem k_kinds[] = { { "Window app", "", 0 }, { "Text program in C", "", 1 }, { "Text program in C++", "", 2 }, { "Java program", "", 3 } };
static int menuOpen;
static int npOpen, npKind; static Field fName; static char npErr[90];

static void np_rects(int box[4], int name[4], int kind[4], int btn[2][4]) {
    int w = imin(440, L.W - 30), h = 236;
    box[0] = (L.W - w) / 2; box[1] = imax(TAB_H, (L.H - h) / 2 - 30); box[2] = w; box[3] = h;
    name[0] = kind[0] = box[0] + 100; name[2] = kind[2] = w - 120; name[3] = kind[3] = 28;
    name[1] = box[1] + 58; kind[1] = name[1] + 40;
    btn[1][2] = 84; btn[0][2] = 92; btn[0][3] = btn[1][3] = 30; btn[0][1] = btn[1][1] = box[1] + h - 46;
    btn[1][0] = box[0] + w - 20 - 84; btn[0][0] = btn[1][0] - 10 - 92;
}
static const MenuItem* menu_items(int* n) {
    *n = menuOpen == MENU_RUN ? (int)(sizeof k_runmenu / sizeof k_runmenu[0]) : (int)(sizeof k_kinds / sizeof k_kinds[0]);
    return menuOpen == MENU_RUN ? k_runmenu : k_kinds;
}
static void menu_rect(int* r) {
    int n; menu_items(&n); r[3] = n * 28 + 8;
    if (menuOpen == MENU_RUN) { r[2] = 290; r[0] = imax(0, L.W - r[2] - 6); r[1] = TAB_H + 2; }
    else { int b[4], a[4], c[2][4], k[4]; np_rects(b, a, k, c); r[0] = k[0]; r[1] = k[1] + k[3] + 2; r[2] = k[2]; }
}
static int menu_off(int id) { return (id == CMD_STOP && !job) || ((id == CMD_RUN || id == CMD_BUILD || id == CMD_RUN_FILE) && job); }
static void draw_menu(void) {
    int r[4], i, n; const MenuItem* m;
    if (!menuOpen) return;
    m = menu_items(&n); menu_rect(r);
    easyui.fillroundrect(r[0] + 2, r[1] + 4, r[2], r[3], 6, 0x60000000u);
    easyui.fillroundrect(r[0] - 1, r[1] - 1, r[2] + 2, r[3] + 2, 7, 0xFF45474Du);
    easyui.fillroundrect(r[0], r[1], r[2], r[3], 6, C_PANEL);
    for (i = 0; i < n; i++) {
        int y = r[1] + 4 + i * 28, off = menuOpen == MENU_RUN && menu_off(m[i].id);
        int on_ = menuOpen == MENU_KIND ? i == npKind : (m[i].id == CMD_WARNINGS && !noWarnings) || (m[i].id == CMD_FULL_SPEED && fullSpeed) || (m[i].id == CMD_ARGS && runArgs[0]);
        if (hoverId == H_MENU + i && !off) easyui.fillroundrect(r[0] + 4, y, r[2] - 8, 28, 4, with_alpha(g_accent, 0x60));
        if (on_) easyui.drawicon(EASYUI_ICON_CHECK, r[0] + 10, y + 6, 16, g_accent);
        T(r[0] + 34, y + (28 - UI_H) / 2, m[i].name, off ? C_GUTTER : C_TEXT);
        T(r[0] + r[2] - 14 - TW(m[i].keys), y + (28 - UI_H) / 2, m[i].keys, off ? C_GUTTER : C_MUTED);
    }
}
static int menu_hover(int x, int y) {
    int r[4], n, i; menu_items(&n); menu_rect(r);
    i = (y - r[1] - 4) / 28;
    return in_rect(x, y, r) && y >= r[1] + 4 && i < n ? H_MENU + i : H_NONE;
}
static void menu_press(int x, int y) {
    int h = menu_hover(x, y), n, kind = menuOpen; const MenuItem* m = menu_items(&n);
    if (h == H_NONE) { menuOpen = MENU_NONE; return; }
    h -= H_MENU;
    if (kind == MENU_RUN && menu_off(m[h].id)) return;
    menuOpen = MENU_NONE;
    if (kind == MENU_KIND) npKind = h; else run_command(m[h].id);
}

/* ===========================================================================
 *  New project
 * =========================================================================== */
static const char k_window_app[] =
"/* A window with a label and a button. F5 builds and starts it.\n"
" * Everything a window can hold: 0:/sdk/docs/easyui.md */\n"
"#include <stdio.h>\n"
"#include \"easyui.h\"\n"
"\n"
"static int label, clicks;\n"
"\n"
"static void on_click(int value)\n"
"{\n"
"    (void)value;\n"
"    char text[64];\n"
"    snprintf(text, sizeof text, \"Clicked %d times\", ++clicks);\n"
"    easyui.settext(label, text);\n"
"}\n"
"\n"
"int main(void)\n"
"{\n"
"    if (!easyui.init(\"@\", 360, 200)) return 1;\n"
"    label = easyui.createlabel(24, 24, 312, 24, \"Hello from Minimal-OS\");\n"
"    int button = easyui.createbutton(24, 72, 140, 36, \"Click me\");\n"
"    easyui.recallfunc(button, ONCLICK, on_click);\n"
"    return easyui.run();\n"
"}\n";
static const char k_c_program[] =
"/* F5 builds and runs it. What it prints appears below. */\n"
"#include <stdio.h>\n"
"\n"
"int main(void)\n"
"{\n"
"    char name[80];\n"
"    printf(\"What is your name? \");\n"
"    fflush(stdout);\n"
"    if (scanf(\"%79s\", name) == 1)\n"
"        printf(\"Hello, %s!\\n\", name);\n"
"    return 0;\n"
"}\n";
static const char k_cxx_program[] =
"// F5 builds and runs it. What it prints appears below.\n"
"#include <iostream>\n"
"#include <string>\n"
"\n"
"int main()\n"
"{\n"
"    std::string name;\n"
"    std::cout << \"What is your name? \" << std::flush;\n"
"    if (std::cin >> name)\n"
"        std::cout << \"Hello, \" << name << \"!\\n\";\n"
"}\n";
static const char k_java_program[] =
"// F5 builds and runs it. What it prints appears below.\n"
"import java.util.Scanner;\n"
"\n"
"public class Main {\n"
"    public static void main(String[] args) {\n"
"        System.out.print(\"What is your name? \");\n"
"        Scanner in = new Scanner(System.in);\n"
"        if (in.hasNextLine())\n"
"            System.out.println(\"Hello, \" + in.nextLine() + \"!\");\n"
"    }\n"
"}\n";

static void home_folder(char* out) {
#ifdef CODE_HAS_MOSDESK
    mosdesk_settings_t s = mosdesk_settings_load();
    if (mosdesk_user_path(out, PATH_MAX_, s.username, NULL) && mos_is_dir(out) == 1) return;
#endif
    strlcpy_safe(out, "0:/", PATH_MAX_);
}
/* where the new folder goes: the open folder, or next to it when that is a project itself */
static void np_parent(char* out) {
    char p[PATH_MAX_], q[PATH_MAX_];
    if (is_drive_root(treeRoot)) { home_folder(out); return; }
    strlcpy_safe(out, treeRoot, PATH_MAX_);
    join(p, sizeof p, treeRoot, "main.c"); join(q, sizeof q, treeRoot, "main.cpp");
    if (is_file(p) || is_file(q)) { dir_of(treeRoot, out, PATH_MAX_); return; }
    join(p, sizeof p, treeRoot, "Main.java");
    if (is_file(p)) dir_of(treeRoot, out, PATH_MAX_);
}
static void np_open(void) {
    npOpen = 1; npErr[0] = 0; field_set(&fName, "myapp"); fName.all = 1; focus = F_NAME;
    if (!have_sdk() && npKind == 0) npKind = 1;
}
static void np_close(void) { npOpen = 0; menuOpen = MENU_NONE; focus = F_EDITOR; }
static void np_create(void) {
    char parent[PATH_MAX_], dir[PATH_MAX_], file[PATH_MAX_], text[1400]; int i, o = 0; const char* t;
    if (!fName.len) { strlcpy_safe(npErr, "Type a name", sizeof npErr); return; }
    for (i = 0; i < fName.len; i++) if (!is_word((unsigned char)fName.buf[i]) && fName.buf[i] != '-') {
        strlcpy_safe(npErr, "Use letters, numbers, - and _", sizeof npErr); return;
    }
    if (fName.len > 40) { strlcpy_safe(npErr, "Use a shorter name", sizeof npErr); return; }
    if (npKind == 3 && !is_file(JAVA_BIN "javac")) { strlcpy_safe(npErr, "Java is not on this drive", sizeof npErr); return; }
    if (npKind == 0 && !have_sdk()) { strlcpy_safe(npErr, "Window apps need the SDK, which is not on this drive", sizeof npErr); return; }
    np_parent(parent); join(dir, sizeof dir, parent, fName.buf);
    if (mos_exists(dir) == 1) { strlcpy_safe(npErr, "There is something with this name already", sizeof npErr); return; }
    if (strlen(dir) > PATH_MAX_ - 40 || mos_mkdir(dir) < 0) { strlcpy_safe(npErr, "Could not create the folder", sizeof npErr); return; }
    for (t = npKind == 0 ? k_window_app : npKind == 1 ? k_c_program : npKind == 2 ? k_cxx_program : k_java_program; *t && o < (int)sizeof text - 60; t++) {
        if (*t == '@') { memcpy(text + o, fName.buf, (size_t)fName.len); o += fName.len; } else text[o++] = *t;
    }
    text[o] = 0;
    join(file, sizeof file, dir, npKind == 3 ? "Main.java" : npKind == 2 ? "main.cpp" : "main.c");
    if (!write_whole(file, text)) { strlcpy_safe(npErr, "Could not write the first file. Is the drive full?", sizeof npErr); return; }
    np_close();
    tree_set_root(dir); sbOn = 1;
    if (open_file(file)) set_msg("Press F5 to build and run it", 0);
}
static void draw_new_project(void) {
    int b[4], n[4], k[4], btn[2][4], i; char p[PATH_MAX_], w[PATH_MAX_ + 48], t[PATH_MAX_ + 48];
    static const char* const lab[2] = { "Create", "Cancel" };
    if (!npOpen) return;
    np_rects(b, n, k, btn);
    R(0, 0, L.W, L.H, 0x99000000);
    easyui.fillroundrect(b[0] - 1, b[1] - 1, b[2] + 2, b[3] + 2, 9, 0xFF45474Du);
    easyui.fillroundrect(b[0], b[1], b[2], b[3], 8, C_PANEL);
    easyui.drawtext(b[0] + 20, b[1] + 16, "New project", 0xFFFFFFFF, 2);
    T(b[0] + 20, n[1] + (28 - UI_H) / 2, "Name", C_MUTED); T(b[0] + 20, k[1] + (28 - UI_H) / 2, "Type", C_MUTED);
    draw_field(n, &fName, F_NAME, "myapp");
    R(k[0], k[1], k[2], k[3], hoverId == H_NP + 2 ? 0xFF3A3D44u : C_FIELD);
    easyui.drawrect(k[0], k[1], k[2], k[3], menuOpen ? g_accent : 0xFF3B3D43u);
    T(k[0] + 7, k[1] + (28 - UI_H) / 2, k_kinds[npKind].name, C_TEXT);
    easyui.drawicon(EASYUI_ICON_DOWN, k[0] + k[2] - 22, k[1] + 7, 14, C_MUTED);
    np_parent(p); strlcpy_safe(w, "New folder ", sizeof w); { char d[PATH_MAX_]; join(d, sizeof d, p, fName.buf); cat(w, sizeof w, d); }
    fit(t, sizeof t, npErr[0] ? npErr : w, b[2] - 40, 0);
    T(b[0] + 20, k[1] + 44, t, npErr[0] ? C_DANGER : C_MUTED);
    for (i = 0; i < 2; i++) {
        int hot = hoverId == H_NP + i;
        easyui.fillroundrect(btn[i][0], btn[i][1], btn[i][2], btn[i][3], 5, i == 0 ? (hot ? mix(g_accent, 0xFFFFFFFFu, 36) : g_accent) : hot ? 0xFF474A52u : 0xFF3A3D44u);
        T(btn[i][0] + (btn[i][2] - TW(lab[i])) / 2, btn[i][1] + (30 - UI_H) / 2, lab[i], 0xFFFFFFFF);
    }
}
static int np_hover(int x, int y) {
    int b[4], n[4], k[4], btn[2][4]; np_rects(b, n, k, btn);
    return in_rect(x, y, btn[0]) ? H_NP : in_rect(x, y, btn[1]) ? H_NP + 1 : in_rect(x, y, k) ? H_NP + 2 : H_NONE;
}
static void np_press(int x, int y) {
    int b[4], n[4], k[4], btn[2][4], h = np_hover(x, y); np_rects(b, n, k, btn);
    if (h == H_NP) np_create(); else if (h == H_NP + 1) np_close(); else if (h == H_NP + 2) menuOpen = MENU_KIND;
    else if (in_rect(x, y, n)) { field_click(&fName, n, x); focus = F_NAME; }
}
static void np_key(int key, int mods) {
    if (key == K_ESC) { if (menuOpen) menuOpen = MENU_NONE; else np_close(); return; }
    if (key == K_UP || key == K_DOWN) { npKind = (npKind + (key == K_UP ? 3 : 1)) % 4; npErr[0] = 0; return; }
    if (key == K_ENTER || key == K_KPENTER) { if (menuOpen) menuOpen = MENU_NONE; else np_create(); return; }
    if (key == K_TAB) return;
    if (field_key(&fName, key, mods)) npErr[0] = 0;
}
#endif
