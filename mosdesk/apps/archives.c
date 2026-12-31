/*
 * Archives - looks into zip, tar, tar.gz and gz files, unpacks them, and makes
 * zip files.
 *
 *     run 0:/programs/mos_archives.run photos.zip     shows what is in it
 *     run 0:/programs/mos_archives.run 0:/users/me/x  packs a file or folder: x.zip
 *
 * mosWM opens archives with it, and "Compress to ZIP" in the menu of a file or
 * folder does the second. "Extract all" makes a new folder next to the archive;
 * nothing that is there already is ever replaced. The archive library
 * (0:/programs/libraries/archive.slib) does the work, on a thread of its own so
 * that the window stays usable.
 *
 * Double-click a folder to go in, a file to open it (a copy in 0:/tmp).
 */
#include "easyui.h"
#include "find_files.h"
#include "stdlib.h"
#include "string.h"
#include "thread.h"
#include <slib/archive.h>

#define TOP EASYUI_TOOLBAR_HEIGHT
#define HEAD_H 38               /* where we are, and the columns */
#define ROW_H 32
#define BAR_H 34
#define PATH_SIZE EASYUI_PATH_MAX
#define KINDS ".zip;.tar;.tgz;.gz"

static char g_path[PATH_SIZE];          /* the open archive */
static char g_dir[PATH_SIZE];           /* the folder shown in it: "" or "photos/2024" */
static archive_t* g_archive;
static int canvas, start_page, t_up, t_all, t_to, t_pack, t_stop;

/* One line of the list: a file, or a folder (which an archive may not name). */
typedef struct { char name[128]; int folder, index, items; uint64_t size; int64_t modified; } row_t;
static row_t* g_rows;
static int g_count, g_room, g_selected = -1, g_hover = -1, g_scroll;
static uint64_t g_last_click;
static char g_note[PATH_SIZE + 64];     /* the line at the bottom */

/* ---- the work, on its thread ---- */

enum { IDLE, EXTRACT, EXTRACT_ONE, PACK };
static struct {
    mos_thread_t thread;
    int kind, index;
    volatile int running, stop, done, total;
    volatile int ok;
    const char* volatile why;
    char from[PATH_SIZE], to[PATH_SIZE];
} job;
static int g_timer;

static int on_progress(void* data, int done, int total, const char* name) {
    (void)data; (void)name;
    job.done = done;
    job.total = total;
    return !job.stop;
}

static const char* base_name(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static void work(void* unused) {
    (void)unused;
    const char* why = "";
    int ok = 0;
    if (job.kind == PACK) {
        archive_writer_t* w = archive_create(job.to, &why);
        if (w) {
            archive_watch(w, on_progress, 0);
            ok = archive_add(w, job.from, base_name(job.from), &why);
            if (ok) ok = archive_finish(w, &why);
            else archive_cancel(w);
        }
    } else {
        /* An archive of its own: the window goes on using the other one. */
        archive_t* a = archive_open(job.from, &why);
        if (a) ok = job.kind == EXTRACT ? archive_extract_all(a, job.to, on_progress, 0, &why) : archive_extract(a, job.index, job.to, &why);
        archive_close(a);
    }
    job.why = why;
    job.ok = ok;
    __atomic_store_n(&job.running, 0, __ATOMIC_RELEASE);
}

/* ---- the list ---- */

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int row_before(const row_t* a, const row_t* b) {
    if (a->folder != b->folder) return a->folder;
    for (const char* x = a->name, *y = b->name;; x++, y++) {
        char p = lower(*x), q = lower(*y);
        if (p != q || !p) return p < q;
    }
}
static void sort_rows(void) {
    for (int gap = g_count / 2; gap; gap /= 2)
        for (int i = gap; i < g_count; i++) {
            row_t v = g_rows[i];
            int j = i;
            for (; j >= gap && row_before(&v, &g_rows[j - gap]); j -= gap) g_rows[j] = g_rows[j - gap];
            g_rows[j] = v;
        }
}

static void list(void) {
    const size_t at = strlen(g_dir);
    g_count = 0;
    g_selected = g_hover = -1;
    g_scroll = 0;
    const int n = g_archive ? archive_count(g_archive) : 0;
    for (int i = 0; i < n; i++) {
        const archive_entry_t* e = archive_entry(g_archive, i);
        const char* name = e->name;
        if (at) {
            if (strncmp(name, g_dir, at) || name[at] != '/') continue;
            name += at + 1;
        }
        size_t len = 0;
        while (name[len] && name[len] != '/') len++;
        const int folder = name[len] == '/' || e->folder;
        if (len > sizeof g_rows->name - 1) len = sizeof g_rows->name - 1;
        row_t* r = 0;
        if (folder)                     /* folders come once */
            for (int k = g_count; k-- > 0 && !r;) if (g_rows[k].folder && !strncmp(g_rows[k].name, name, len) && !g_rows[k].name[len]) r = &g_rows[k];
        if (!r) {
            if (g_count == g_room) {
                int room = g_room ? g_room * 2 : 128;
                row_t* more = (row_t*)realloc(g_rows, (size_t)room * sizeof *more);
                if (!more) break;
                g_rows = more;
                g_room = room;
            }
            r = &g_rows[g_count++];
            memset(r, 0, sizeof *r);
            memcpy(r->name, name, len);
            r->folder = folder;
            r->index = i;
        }
        if (!e->folder) { r->size += e->size; r->items++; }
        if (e->modified > r->modified) r->modified = e->modified;
    }
    sort_rows();
}

static void number(char* out, uint64_t v) {
    char d[24];
    int n = 0;
    out += strlen(out);
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *out++ = d[--n];
    *out = '\0';
}
static void size_text(char* out, uint64_t v) {
    static const char* const units[] = {" bytes", " KB", " MB", " GB"};
    int u = 0;
    uint64_t tenths = v * 10u;
    while (tenths >= 10240u && u < 3) { tenths = (tenths + 512u) / 1024u; u++; }
    out[0] = '\0';
    number(out, tenths / 10u);
    if (u && tenths < 1000u && tenths % 10u) { strcpy(out + strlen(out), "."); number(out, tenths % 10u); }
    strcpy(out + strlen(out), units[u]);
}
static void date_text(char* out, int64_t t) {
    out[0] = '\0';
    if (t <= 0) return;
    int64_t days = t / 86400 + 719468;
    const int64_t era = days / 146097;
    const uint32_t doe = (uint32_t)(days - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    const uint32_t day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;
    number(out, (uint64_t)((int64_t)yoe + era * 400 + (month <= 2)));
    strcpy(out + strlen(out), month < 10 ? "-0" : "-"); number(out, month);
    strcpy(out + strlen(out), day < 10 ? "-0" : "-"); number(out, day);
}

static void count_note(void) {
    uint64_t size = 0;
    int files = 0;
    char t[32];
    for (int i = 0; i < archive_count(g_archive); i++) {
        const archive_entry_t* e = archive_entry(g_archive, i);
        if (!e->folder) { files++; size += e->size; }
    }
    g_note[0] = '\0';
    number(g_note, (uint64_t)files);
    strcpy(g_note + strlen(g_note), files == 1 ? " file, " : " files, ");
    size_text(t, size);
    strcpy(g_note + strlen(g_note), t);
    strcpy(g_note + strlen(g_note), " unpacked");
}

static void show_state(void) {
    const int busy = job.kind != IDLE;
    easyui.setvisible(start_page, !g_archive && !busy && !g_note[0]);
    easyui.setvisible(canvas, g_archive || busy || g_note[0]);
    easyui.setenabled(t_up, g_dir[0] != '\0');
    easyui.setenabled(t_all, g_archive && !busy);
    easyui.setenabled(t_to, g_archive && !busy);
    easyui.setenabled(t_pack, !busy);
    easyui.setvisible(t_stop, busy);
    easyui.settitle(g_path[0] ? base_name(g_path) : "Archives");
    easyui.redraw();
}

static void open_archive(const char* path) {
    const char* why = mos_slib_error();
    archive_t* a = MOS_SLIB_READY(archive) ? archive_open(path, &why) : 0;
    if (!a) {
        easyui.alert(EASYUI_ALERT_ERROR, "This archive can't be opened", why);
        return;
    }
    if (g_archive) archive_close(g_archive);
    g_archive = a;
    if (path != g_path) strlcpy_safe(g_path, path, sizeof g_path);
    g_dir[0] = '\0';
    list();
    count_note();
}

/* ---- starting work ---- */

static void on_timer(int unused) {
    (void)unused;
    if (__atomic_load_n(&job.running, __ATOMIC_ACQUIRE)) { easyui.redraw(); return; }
    mos_thread_join(&job.thread);
    easyui.stoptimer(g_timer);
    const int kind = job.kind;
    job.kind = IDLE;
    if (!job.ok) {
        if (job.stop) strcpy(g_note, kind == PACK ? "Stopped. No archive was made." : "Stopped. What was unpacked so far is still there.");
        else {
            easyui.alert(EASYUI_ALERT_ERROR, kind == PACK ? "The archive was not made" : "The files were not unpacked", job.why);
            if (g_archive) count_note();
            else g_note[0] = '\0';
        }
    } else if (kind == PACK) {
        open_archive(job.to);
        strcpy(g_note, "Made ");
        strlcpy_safe(g_note + 5, job.to, sizeof g_note - 5);
    } else if (kind == EXTRACT) {
        strcpy(g_note, "Unpacked to ");
        strlcpy_safe(g_note + 12, job.to, sizeof g_note - 12);
    } else {
        /* A copy of one file: with the program for its kind. */
        const char* const code = "0:/programs/mos_code.run";
        const char* app = find_ends_with_any(job.to, ".png;.jpg;.jpeg;.gif;.bmp;.img") ? "0:/programs/mos_photos.run"
            : find_ends_with_any(job.to, KINDS) ? "0:/programs/mos_archives.run"
            : find_ends_with(job.to, ".adi") ? "0:/programs/mos_player.run"
            : find_ends_with(job.to, ".vid") ? "0:/programs/mos_video.run"
            : find_ends_with_any(job.to, ".c;.h;.cpp;.hpp;.py;.js;.json;.lua;.fgsl;.sh;.css;.html") && mos_exists(code) == 1 ? code
            : "0:/programs/mos_edit.run";
        const char* args[1] = {job.to};
        if (mos_exec(app, args, 1) < 0) easyui.alert(EASYUI_ALERT_ERROR, "The file could not be opened", app);
        count_note();
    }
    show_state();
}

static void start(int kind) {
    if (job.kind != IDLE) return;
    const char* why = mos_slib_error();
    if (!MOS_SLIB_READY(archive)) { easyui.alert(EASYUI_ALERT_ERROR, "Archives can't work", why); return; }
    job.kind = kind;
    job.stop = job.done = job.total = job.ok = 0;
    job.why = "";
    job.running = 1;
    if (mos_thread_create(&job.thread, work, 0, 256u * 1024u) != 0) {
        job.kind = IDLE;
        job.running = 0;
        easyui.alert(EASYUI_ALERT_ERROR, "Archives can't work", "There is not enough memory.");
        return;
    }
    g_timer = easyui.settimer(60, on_timer);
    show_state();
}

/* `folder`/`name` with `ending`, or "name 2", "name 3": the first that is
 * not there yet. */
static int new_name(char* out, const char* folder, const char* name, const char* ending) {
    if (strlen(folder) + strlen(name) + strlen(ending) + 12 > PATH_SIZE) return 0;
    find_join(out, folder, name);
    const size_t n = strlen(out);
    for (uint32_t k = 2; k < 10000; k++) {
        strcpy(out + strlen(out), ending);
        if (mos_exists(out) != 1 && mos_is_dir(out) != 1) return 1;
        strcpy(out + n, " ");
        number(out, k);
    }
    return 0;
}
static void folder_of(char* out, const char* path) {
    strlcpy_safe(out, path, PATH_SIZE);
    char* slash = strrchr(out, '/');
    if (slash) slash[slash > out && slash[-1] == ':' ? 1 : 0] = '\0';
}

static void extract_to(const char* folder) {
    char name[PATH_SIZE];
    strlcpy_safe(name, base_name(g_path), sizeof name);
    static const char* const endings[] = {".tar.gz", ".tgz", ".zip", ".tar", ".gz"};
    for (int i = 0; i < 5; i++)
        if (find_ends_with(name, endings[i])) { name[strlen(name) - strlen(endings[i])] = '\0'; break; }
    if (!strcmp(name, base_name(g_path))) strcpy(name + strlen(name) - (strlen(name) > 200 ? 10 : 0), " files");
    strlcpy_safe(job.from, g_path, sizeof job.from);
    if (!new_name(job.to, folder, name, "")) { easyui.alert(EASYUI_ALERT_ERROR, "The files were not unpacked", "The folder's name would be too long."); return; }
    start(EXTRACT);
}
static void do_all(int v) {
    (void)v;
    if (!g_archive) return;
    char folder[PATH_SIZE];
    folder_of(folder, g_path);
    extract_to(folder);
}
static void on_target(int ok) { if (ok && g_archive) extract_to(easyui.pickedpath()); }
static void do_to(int v) { (void)v; if (g_archive) easyui.pickfolder("Unpack to", find_user_folder(0), on_target); }

static void pack(const char* path) {
    char folder[PATH_SIZE];
    folder_of(folder, path);
    strlcpy_safe(job.from, path, sizeof job.from);
    if (!base_name(path)[0] || !new_name(job.to, folder, base_name(path), ".zip")) {
        easyui.alert(EASYUI_ALERT_ERROR, "The archive was not made", base_name(path)[0] ? "Its name would be too long." : "Pick a folder on the drive, not the whole drive.");
        return;
    }
    start(PACK);
}
static void on_packed(int ok) { if (ok) pack(easyui.pickedpath()); }
static void do_pack(int v) { (void)v; easyui.pickfolder("Compress a folder", find_user_folder(0), on_packed); }
static void do_stop(int v) { (void)v; job.stop = 1; }

static void on_opened(int ok) { if (ok) { open_archive(easyui.pickedpath()); show_state(); } }
static void do_open(int v) { (void)v; easyui.pickfile("Open an archive", find_user_folder(0), "zip;tar;tgz;gz", on_opened); }
static void on_found(int i) { open_archive(easyui.getitem(start_page, i)); show_state(); }

/* ---- moving around ---- */

static int view_h(void) { return easyui.height() - TOP - HEAD_H - BAR_H; }
static void clamp_scroll(void) {
    int most = g_count * ROW_H + 8 - view_h();
    if (g_scroll > most) g_scroll = most;
    if (g_scroll < 0) g_scroll = 0;
}
static void do_up(int v) {
    (void)v;
    char was[PATH_SIZE];
    if (!g_dir[0]) return;
    strlcpy_safe(was, base_name(g_dir), sizeof was);
    char* slash = strrchr(g_dir, '/');
    *(slash ? slash : g_dir) = '\0';
    list();
    for (int i = 0; i < g_count; i++) if (!strncmp(g_rows[i].name, was, sizeof g_rows->name - 1)) g_selected = i;
    show_state();
}
static void enter(int i) {
    if (i < 0 || i >= g_count) return;
    if (g_rows[i].folder) {
        const archive_entry_t* e = archive_entry(g_archive, g_rows[i].index);
        size_t end = strlen(g_dir) + (g_dir[0] != 0);
        while (e->name[end] && e->name[end] != '/') end++;      /* the whole name, however long */
        if (end >= sizeof g_dir) return;
        memcpy(g_dir, e->name, end);
        g_dir[end] = '\0';
        list();
        show_state();
        return;
    }
    if (job.kind != IDLE) return;
    if (mos_is_dir("0:/tmp") != 1) mos_mkdir("0:/tmp");
    if (mos_is_dir("0:/tmp/archives") != 1) mos_mkdir("0:/tmp/archives");
    strlcpy_safe(job.from, g_path, sizeof job.from);
    job.index = g_rows[i].index;
    find_join(job.to, "0:/tmp/archives", g_rows[i].name);
    start(EXTRACT_ONE);
}
static int row_at(int x, int y) {
    if (!g_archive || x < 0 || y < TOP + HEAD_H || y >= easyui.height() - BAR_H) return -1;
    int i = (y - TOP - HEAD_H - 4 + g_scroll) / ROW_H;
    return i < g_count ? i : -1;
}
static void on_press(int unused) {
    (void)unused;
    int x, y, b;
    easyui.mouse(&x, &y, &b);
    const int i = row_at(x, y);
    const uint64_t now = (uint64_t)mos_uptime();
    if (i >= 0 && i == g_selected && now - g_last_click < 500u) { g_last_click = 0; enter(i); return; }
    g_selected = i;
    g_last_click = now;
    easyui.redraw();
}
static void on_mouse(int buttons) {
    int x, y;
    (void)buttons;
    easyui.mouse(&x, &y, 0);
    const int i = row_at(x, y);
    if (i != g_hover) { g_hover = i; easyui.redraw(); }
}
static void on_leave(int v) { (void)v; g_hover = -1; easyui.redraw(); }
static void on_wheel(int up) { g_scroll -= up * ROW_H * 2; clamp_scroll(); easyui.redraw(); }
static void select_row(int i) {
    if (!g_count) return;
    g_selected = i < 0 ? 0 : i >= g_count ? g_count - 1 : i;
    if (g_selected * ROW_H < g_scroll) g_scroll = g_selected * ROW_H;
    if ((g_selected + 1) * ROW_H + 8 > g_scroll + view_h()) g_scroll = (g_selected + 1) * ROW_H + 8 - view_h();
    clamp_scroll();
    easyui.redraw();
}
static void on_key(int value) {
    const int key = value & 0xFF, ctrl = (value >> 8) & SYSCALL_INPUT_MOD_CTRL;
    const long k = key >= 4 && key <= 56 ? mos_syscall(SYS_USB, SYS_USB_KEY_TO_ASCII, key, 0) : 0;
    if (ctrl && k == 'o') do_open(0);
    else if (ctrl && k == 'e') do_all(0);
    else if (ctrl || !g_archive) return;
    else if (key == EASYUI_KEY_UP) select_row(g_selected - 1);
    else if (key == EASYUI_KEY_DOWN) select_row(g_selected + 1);
    else if (key == EASYUI_KEY_HOME) select_row(0);
    else if (key == EASYUI_KEY_END) select_row(g_count - 1);
    else if (key == EASYUI_KEY_ENTER) enter(g_selected);
    else if (key == EASYUI_KEY_BACKSPACE) do_up(0);
}

/* ---- drawing ---- */

/* Text cut off with ... to fit. */
static void text_in(int x, int y, int w, const char* t, uint32_t color) {
    char s[PATH_SIZE + 64];
    strlcpy_safe(s, t, sizeof s - 3);
    size_t n = strlen(s);
    if (easyui.textwidth(s, 1) > w) {
        do s[--n] = '\0', strcpy(s + n, "..."); while (n > 1 && easyui.textwidth(s, 1) > w);
    }
    easyui.drawtext(x, y, s, color, 1);
}
static int icon_of(const row_t* r) {
    if (r->folder) return EASYUI_ICON_OPEN;
    if (find_ends_with_any(r->name, ".png;.jpg;.jpeg;.gif;.bmp;.img;.webp;.svg")) return EASYUI_ICON_IMAGE;
    if (find_ends_with_any(r->name, ".mp3;.wav;.adi;.ogg;.flac")) return EASYUI_ICON_MUSIC;
    if (find_ends_with_any(r->name, ".vid;.mp4;.mov;.mkv;.avi")) return EASYUI_ICON_FILM;
    if (find_ends_with_any(r->name, ".c;.h;.cpp;.hpp;.py;.js;.json;.css;.html;.sh;.lua;.fgsl")) return EASYUI_ICON_CODE;
    return EASYUI_ICON_TEXT;
}

static void draw(int unused) {
    (void)unused;
    const easyui_theme_t* th = easyui.theme();
    const int W = easyui.width(), H = easyui.height(), list_y = TOP + HEAD_H, wide = W >= 560;
    const int x_size = wide ? W - 220 : W - 100, x_date = W - 110;
    char t[PATH_SIZE + 64];
    if (g_archive) {
        clamp_scroll();
        for (int i = g_scroll / ROW_H; i < g_count; i++) {
            const row_t* r = &g_rows[i];
            const int y = list_y + 4 + i * ROW_H - g_scroll, ty = y + (ROW_H - 12) / 2;
            if (y >= H - BAR_H) break;
            if (i == g_selected) easyui.fillroundrect(8, y, W - 16, ROW_H, 6, (th->accent & 0xFFFFFFu) | 0x50000000u);
            else if (i == g_hover) easyui.fillroundrect(8, y, W - 16, ROW_H, 6, th->button_hover);
            easyui.drawicon(icon_of(r), 18, y + 7, 18, r->folder ? th->accent : th->muted);
            text_in(46, ty, x_size - 60, r->name, th->text);
            if (r->folder) { t[0] = '\0'; number(t, (uint64_t)r->items); strcpy(t + strlen(t), r->items == 1 ? " file" : " files"); }
            else size_text(t, r->size);
            easyui.drawtext(x_size, ty, t, th->muted, 1);
            if (wide) { date_text(t, r->modified); easyui.drawtext(x_date, ty, t, th->muted, 1); }
        }
        if (!g_count) easyui.drawtext((W - easyui.textwidth("Nothing in here", 1)) / 2, list_y + 40, "Nothing in here", th->muted, 1);
        const int all = g_count * ROW_H + 8, view = view_h();
        if (all > view) {
            int h = view * view / all;
            if (h < 24) h = 24;
            easyui.fillroundrect(W - 7, list_y + (int)((int64_t)g_scroll * (view - h) / (all - view)), 4, h, 2, th->border);
        }
        /* Drawn over what scrolls under it: where we are, and the columns. */
        easyui.fillrect(0, TOP, W, HEAD_H, th->background);
        strlcpy_safe(t, base_name(g_path), sizeof t);
        for (const char* s = g_dir; *s;) {
            size_t n = strlen(t);
            strcpy(t + n, "  >  ");
            for (n += 5; *s && *s != '/' && n + 6 < sizeof t; s++) t[n++] = *s;
            t[n] = '\0';
            while (*s && *s != '/') s++;
            if (*s) s++;
        }
        text_in(18, TOP + 13, x_size - 34, t, th->text);
        easyui.drawtext(x_size, TOP + 13, "Size", th->muted, 1);
        if (wide) easyui.drawtext(x_date, TOP + 13, "Changed", th->muted, 1);
        easyui.fillrect(0, TOP + HEAD_H - 1, W, 1, th->border);
    }
    const int y = H - BAR_H, ty = y + (BAR_H - 12) / 2;
    easyui.fillrect(0, y, W, BAR_H, th->surface);
    easyui.fillrect(0, y, W, 1, th->border);
    if (job.kind == IDLE) { text_in(14, ty, W - 28, g_note, th->text); return; }
    const int bar = 180, bx = W - bar - 14, by = y + (BAR_H - 6) / 2, total = job.total, done = job.done;
    strcpy(t, job.kind == PACK ? "Compressing " : "Unpacking ");
    strlcpy_safe(t + strlen(t), base_name(job.from), PATH_SIZE);
    if (done) {
        strcpy(t + strlen(t), ", ");
        number(t, (uint64_t)done);
        if (total) { strcpy(t + strlen(t), " of "); number(t, (uint64_t)total); }
        strcpy(t + strlen(t), done == 1 && !total ? " file" : " files");
    }
    text_in(14, ty, bx - 28, t, th->text);
    easyui.fillroundrect(bx, by, bar, 6, 3, th->track);
    if (total) { if (done) easyui.fillroundrect(bx, by, 6 + (int)((int64_t)(bar - 6) * done / total), 6, 3, th->accent); }
    else {                              /* how much is left is not known */
        int at = (int)((uint64_t)mos_uptime() / 8u % (uint32_t)(2 * (bar - 50)));
        easyui.fillroundrect(bx + (at < bar - 50 ? at : 2 * (bar - 50) - at), by, 50, 6, 3, th->accent);
    }
}

int main(int argc, char** argv) {
    if (!easyui.init("Archives", 720, 500)) return 1;
    int bar = easyui.createtoolbar();
    easyui.addtool(bar, EASYUI_ICON_OPEN, "Open", do_open);
    easyui.addtotoolbar(bar, easyui.createseparator(0, 0, 9));
    t_up = easyui.addtool(bar, EASYUI_ICON_BACK, "Back", do_up);
    t_all = easyui.addtool(bar, EASYUI_ICON_DOWN, "Extract all", do_all);
    t_to = easyui.addtool(bar, EASYUI_ICON_NONE, "Extract to...", do_to);
    easyui.addtoolgap(bar);
    t_stop = easyui.addtool(bar, EASYUI_ICON_STOP, "Stop", do_stop);
    t_pack = easyui.addtool(bar, EASYUI_ICON_NEW, "Compress folder", do_pack);
    start_page = easyui.createstartpage(EASYUI_ICON_OPEN, "Open an archive",
        "Look into ZIP, TAR and GZ files and unpack them, or compress a folder.", "Open archive");
    easyui.recallfunc(start_page, ONCLICK, do_open);
    easyui.recallfunc(start_page, ONCHANGE, on_found);
    canvas = easyui.createcanvas(0, TOP, easyui.width(), easyui.height() - TOP);
    easyui.setanchor(canvas, EASYUI_ANCHOR_LEFT | EASYUI_ANCHOR_RIGHT | EASYUI_ANCHOR_TOP | EASYUI_ANCHOR_BOTTOM);
    easyui.recallfunc(canvas, ONDRAW, draw);
    easyui.recallfunc(canvas, ONPRESS, on_press);
    easyui.recallfunc(canvas, ONMOUSE, on_mouse);
    easyui.recallfunc(canvas, ONLEAVE, on_leave);
    easyui.recallfunc(canvas, ONWHEEL, on_wheel);
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    const char* path = argc > 1 && argv[1] ? argv[1] : "";
    if (path[0]) {
        if (mos_is_dir(path) != 1 && find_ends_with_any(path, KINDS)) open_archive(path);
        else pack(path);
    }
    if (!g_archive && job.kind == IDLE) find_files(start_page, KINDS);
    show_state();
    const int result = easyui.run();
    if (job.kind != IDLE) { job.stop = 1; mos_thread_join(&job.thread); }     /* leaves no half-made file */
    return result;
}
