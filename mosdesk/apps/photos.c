/*
 * Photos - shows .img pictures (Minimal-OS's image format, see mosmedia.h).
 *
 *     run 0:/programs/mos_photos.run picture.img
 *
 * mosWM opens .img files with it. The picture fits the window (never
 * enlarged past twice its size) until you zoom with the wheel, + and -;
 * then drag it around. 0 fits it again. Transparent parts show a
 * checkerboard. Left / Right (or the arrows at the sides) go to the
 * previous / next picture in the same folder, Ctrl+O opens another one and
 * Ctrl+C copies its path. Without a picture the start page lists the ones
 * it finds.
 */
#include "easyui.h"
#include "mosmedia.h"
#include "find_files.h"
#include "stdlib.h"
#include "string.h"

#define TOP EASYUI_TOOLBAR_HEIGHT
#define BAR_H 34
#define MAX_FILES 256
#define MAX_FILE_SIZE (64u * 1024u * 1024u)
#define PATH_SIZE 256

static char g_folder[PATH_SIZE];
static char g_files[MAX_FILES][SYSCALL_DIRENT_NAME_SIZE];
static int g_count, g_current = -1;
static uint32_t* g_pixels;
static mimg_info_t g_info;
static char g_note[96];
static int canvas, start_page, t_prev, t_next, t_in, t_out, t_fit;
static uint32_t g_zoom;             /* 1024 = real size, 0 = fit the window */
static int g_pan_x, g_pan_y;        /* how far it was dragged from the middle */
static int g_dragging, g_drag_x, g_drag_y;
static int g_hover_side;            /* -1 left arrow, 1 right, 0 none */

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static int name_before(const char* a, const char* b) {
    for (;; a++, b++) {
        char x = lower(*a), y = lower(*b);
        if (x != y || !x) return x < y;
    }
}

static void load(int index) {
    free(g_pixels);
    g_pixels = NULL;
    g_note[0] = '\0';
    g_zoom = 0; g_pan_x = g_pan_y = 0;
    g_current = index;
    if (index < 0 || index >= g_count) return;
    char path[PATH_SIZE];
    find_join(path, g_folder, g_files[index]);
    easyui.settitle(g_files[index]);
    long fd = mos_open(path, SYS_O_RDONLY);
    long size = fd >= 0 ? mos_size(fd) : -1;
    if (fd < 0 || size <= 0 || (unsigned long)size > MAX_FILE_SIZE) {
        if (fd >= 0) mos_close(fd);
        strcpy(g_note, size > 0 ? "This picture is too large" : "The picture could not be opened");
        return;
    }
    uint8_t* data = (uint8_t*)malloc((size_t)size);
    long got = 0;
    while (data && got < size) {
        long n = mos_read(fd, data + got, (size_t)(size - got));
        if (n <= 0) break;
        got += n;
    }
    mos_close(fd);
    if (!data || got != size || !mimg_info(data, (size_t)size, &g_info)) {
        free(data);
        strcpy(g_note, "This is not an .img picture, or it is damaged");
        return;
    }
    g_pixels = (uint32_t*)malloc((size_t)g_info.width * g_info.height * 4u);
    if (!g_pixels) strcpy(g_note, "Not enough memory for this picture");
    else if (!mimg_decode(data, (size_t)size, g_pixels, g_info.width)) {
        free(g_pixels);
        g_pixels = NULL;
        strcpy(g_note, "This picture is damaged");
    }
    free(data);
}

static void show_state(void) {
    if (!canvas) return;            /* the window comes later */
    easyui.setvisible(start_page, g_current < 0);
    easyui.setvisible(canvas, g_current >= 0);
    easyui.setenabled(t_prev, g_count > 1);
    easyui.setenabled(t_next, g_count > 1);
    easyui.setenabled(t_in, g_pixels != NULL);
    easyui.setenabled(t_out, g_pixels != NULL);
    easyui.setenabled(t_fit, g_zoom != 0);
    easyui.redraw();
}

/* Lists the folder's pictures and shows `path`. */
static void open_path(const char* path) {
    const char* slash = strrchr(path, '/');
    size_t n = slash ? (size_t)(slash - path) : 0;
    if (n >= PATH_SIZE) n = PATH_SIZE - 1;
    memcpy(g_folder, path, n);
    g_folder[n] = '\0';
    if (!n) strcpy(g_folder, "0:");
    const char* name = slash ? slash + 1 : path;
    static syscall_dirent_t entries[MAX_FILES];
    long count = mos_syscall(SYS_LISTDIR, (long)(uintptr_t)g_folder, (long)(uintptr_t)entries, MAX_FILES);
    g_count = 0;
    for (long i = 0; i < count && i < MAX_FILES; i++) {
        if (entries[i].type == SYSCALL_DIRENT_TYPE_DIR || !find_ends_with(entries[i].name, ".img")) continue;
        /* Sorted by name. */
        int at = g_count++;
        while (at > 0 && name_before(entries[i].name, g_files[at - 1])) {
            strcpy(g_files[at], g_files[at - 1]);
            at--;
        }
        strcpy(g_files[at], entries[i].name);
    }
    int index = -1;
    for (int i = 0; i < g_count; i++)
        if (!strcmp(g_files[i], name)) index = i;
    if (index < 0 && g_count < MAX_FILES) {     /* not listed (yet): show it anyway */
        strcpy(g_files[g_count], name);
        index = g_count++;
    }
    load(index);
    show_state();
}

static uint32_t fit_scale(void) {
    uint32_t sw = (uint32_t)easyui.width() * 1024u / g_info.width;
    uint32_t sh = (uint32_t)(easyui.height() - TOP - BAR_H) * 1024u / g_info.height;
    uint32_t scale = sw < sh ? sw : sh;
    return scale > 2048u ? 2048u : scale ? scale : 1u;      /* at most twice the real size */
}

static void number(char* out, uint32_t v) {
    char d[12];
    int n = 0;
    out += strlen(out);
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *out++ = d[--n];
    *out = '\0';
}

/* The picture's colour under pixel (x, y) of the dw x dh image on the
 * screen: mixed from four pixels, or, when it is made much smaller, the
 * average of the ones that fall together (at most 4 x 4 of them). */
static uint32_t sample(int x, int y, int dw, int dh) {
    const uint32_t iw = g_info.width, ih = g_info.height;
    uint32_t sum[4] = {0, 0, 0, 0}, total = 0;
    if (iw >= 2u * (uint32_t)dw) {
        const uint32_t x0 = (uint32_t)((uint64_t)x * iw / (uint32_t)dw), x1 = (uint32_t)((uint64_t)(x + 1) * iw / (uint32_t)dw);
        const uint32_t y0 = (uint32_t)((uint64_t)y * ih / (uint32_t)dh), y1 = (uint32_t)((uint64_t)(y + 1) * ih / (uint32_t)dh);
        const uint32_t sx = x1 - x0 > 4u ? (x1 - x0 + 3u) / 4u : 1u, sy = y1 - y0 > 4u ? (y1 - y0 + 3u) / 4u : 1u;
        for (uint32_t v = y0; v < y1 || v == y0; v += sy)
            for (uint32_t u = x0; u < x1; u += sx) {
                const uint32_t c = g_pixels[(size_t)v * iw + u];
                for (int s = 0; s < 4; s++) sum[s] += c >> (s * 8) & 255u;
                total++;
            }
    } else {
        /* 8-bit fractions between pixel centres */
        int64_t fx = ((int64_t)(2 * x + 1) * iw * 128) / dw - 128, fy = ((int64_t)(2 * y + 1) * ih * 128) / dh - 128;
        if (fx < 0) fx = 0;
        if (fy < 0) fy = 0;
        uint32_t u = (uint32_t)(fx >> 8), v = (uint32_t)(fy >> 8);
        uint32_t u1 = u + 1u < iw ? u + 1u : iw - 1u, v1 = v + 1u < ih ? v + 1u : ih - 1u;
        if (u >= iw) u = iw - 1u;
        if (v >= ih) v = ih - 1u;
        const uint32_t a = (uint32_t)fx & 255u, b = (uint32_t)fy & 255u;
        const uint32_t c[4] = {g_pixels[(size_t)v * iw + u], g_pixels[(size_t)v * iw + u1],
                               g_pixels[(size_t)v1 * iw + u], g_pixels[(size_t)v1 * iw + u1]};
        const uint32_t w[4] = {(256u - a) * (256u - b), a * (256u - b), (256u - a) * b, a * b};
        for (int s = 0; s < 4; s++)
            for (int k = 0; k < 4; k++) sum[s] += (c[k] >> (s * 8) & 255u) * w[k];
        total = 65536u;
    }
    uint32_t out = 0;
    for (int s = 0; s < 4; s++) out |= (sum[s] + total / 2u) / total << (s * 8);
    return out;
}

static void draw(int unused) {
    (void)unused;
    const easyui_theme_t* th = easyui.theme();
    int W = easyui.width(), H = easyui.height() - TOP - BAR_H;
    uint32_t scale = 0;
    if (g_pixels) {
        uint32_t iw = g_info.width, ih = g_info.height;
        scale = g_zoom ? g_zoom : fit_scale();
        int dw = (int)((uint64_t)iw * scale / 1024u), dh = (int)((uint64_t)ih * scale / 1024u);
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        /* dragging stops at the picture's edges */
        int mx = dw > W ? (dw - W) / 2 : 0, my = dh > H ? (dh - H) / 2 : 0;
        if (g_pan_x > mx) g_pan_x = mx;
        if (g_pan_x < -mx) g_pan_x = -mx;
        if (g_pan_y > my) g_pan_y = my;
        if (g_pan_y < -my) g_pan_y = -my;
        int x0 = (W - dw) / 2 + g_pan_x, y0 = TOP + (H - dh) / 2 + g_pan_y;
        int left = x0 < 0 ? -x0 : 0, right = x0 + dw > W ? W - x0 : dw;
        uint32_t* px = easyui.pixels();
        /* From 3x on, the pixels are shown as they are. */
        const int smooth = scale != 1024u && scale < 3072u;
        for (int y = y0 < TOP ? TOP - y0 : 0; y < dh && y0 + y < TOP + H; y++) {
            const uint32_t* src = g_pixels + (size_t)((uint64_t)y * ih / (uint32_t)dh) * iw;
            uint32_t* dst = px + (size_t)(y0 + y) * (size_t)W;
            for (int x = left; x < right; x++) {
                uint32_t c = smooth ? sample(x, y, dw, dh) : src[(uint64_t)x * iw / (uint32_t)dw];
                uint32_t a = c >> 24;
                if (a != 255u) {
                    /* Over a checkerboard. */
                    uint32_t bg = ((x / 10 + y / 10) & 1) ? 0xFFCCCCCCu : 0xFFFFFFFFu;
                    uint32_t r = (((c >> 16) & 255u) * a + ((bg >> 16) & 255u) * (255u - a)) / 255u;
                    uint32_t g = (((c >> 8) & 255u) * a + ((bg >> 8) & 255u) * (255u - a)) / 255u;
                    uint32_t b = ((c & 255u) * a + (bg & 255u) * (255u - a)) / 255u;
                    c = 0xFF000000u | r << 16 | g << 8 | b;
                }
                dst[x0 + x] = c;
            }
        }
    }
    if (g_note[0]) {
        int tw = easyui.textwidth(g_note, 2);
        easyui.drawtext((W - tw) / 2, TOP + H / 2 - 8, g_note, th->text, 2);
    }
    /* Side arrows when there is more than one picture. */
    if (g_count > 1) {
        for (int side = -1; side <= 1; side += 2) {
            int cx = side < 0 ? 30 : W - 30, cy = TOP + H / 2, hot = g_hover_side == side;
            easyui.fillcircle(cx, cy, 18, hot ? 0xE0FFFFFFu : 0x60000000u);
            easyui.drawicon(side < 0 ? EASYUI_ICON_BACK : EASYUI_ICON_FORWARD, cx - 10, cy - 10, 20, hot ? 0xFF1B1E22u : 0xFFFFFFFFu);
        }
    }
    int y = easyui.height() - BAR_H, ty = y + (BAR_H - 12) / 2;
    easyui.fillrect(0, y, W, BAR_H, th->surface);
    easyui.fillrect(0, y, W, 1, th->border);
    if (g_current < 0) return;
    easyui.drawtext(14, ty, g_files[g_current], th->text, 1);
    if (g_pixels) {
        char t[96] = "";
        if (g_count > 1) {
            number(t, (uint32_t)g_current + 1u); strcpy(t + strlen(t), " of "); number(t, (uint32_t)g_count);
            strcpy(t + strlen(t), "     ");
        }
        number(t, g_info.width); strcpy(t + strlen(t), " x "); number(t, g_info.height);
        strcpy(t + strlen(t), "     "); number(t, (scale * 100u + 512u) / 1024u); strcpy(t + strlen(t), "%");
        easyui.drawtext(W - easyui.textwidth(t, 1) - 14, ty, t, th->muted, 1);
    }
}

static void step(int dir) {
    if (g_count < 2) return;
    load((g_current + dir + g_count) % g_count);
    show_state();
}

/* Zooms by steps of a quarter around the middle of the window. */
static void zoom(int dir) {
    if (!g_pixels) return;
    uint32_t from = g_zoom ? g_zoom : fit_scale();
    uint32_t to = dir > 0 ? from + from / 4u + 1u : from - from / 5u;
    if (to > 1024u * 16u) to = 1024u * 16u;
    if (to < 32u) to = 32u;
    if (from < 1024u && to > 1024u) to = 1024u;     /* stop at the real size */
    if (from > 1024u && to < 1024u) to = 1024u;
    g_pan_x = (int)((int64_t)g_pan_x * to / from);
    g_pan_y = (int)((int64_t)g_pan_y * to / from);
    g_zoom = to;
    show_state();
}

static void do_prev(int v) { (void)v; step(-1); }
static void do_next(int v) { (void)v; step(1); }
static void do_in(int v) { (void)v; zoom(1); }
static void do_out(int v) { (void)v; zoom(-1); }
static void do_fit(int v) { (void)v; g_zoom = 0; g_pan_x = g_pan_y = 0; show_state(); }
static void on_opened(int ok) { if (ok) open_path(easyui.pickedpath()); }
static void do_open(int v) {
    (void)v;
    easyui.pickfile("Open a picture", g_folder[0] ? g_folder : find_user_folder("Pictures"), "img", on_opened);
}
static void on_found(int i) { open_path(easyui.getitem(start_page, i)); }

static int side_at(int x, int y) {
    if (g_count < 2 || x < 0 || y < TOP || y >= easyui.height() - BAR_H) return 0;
    if (x < 64) return -1;
    if (x >= easyui.width() - 64) return 1;
    return 0;
}

static void on_press(int unused) {
    (void)unused;
    int x, y, b;
    easyui.mouse(&x, &y, &b);
    int side = side_at(x, y);
    if (side) { step(side); return; }
    g_dragging = 1; g_drag_x = x; g_drag_y = y;
}

static void on_mouse(int buttons) {
    int x, y;
    easyui.mouse(&x, &y, 0);
    if (!(buttons & SYSCALL_MOUSE_BTN_LEFT)) g_dragging = 0;
    if (g_dragging && g_zoom) {
        g_pan_x += x - g_drag_x; g_pan_y += y - g_drag_y;
        easyui.redraw();
    }
    g_drag_x = x; g_drag_y = y;
    int side = g_dragging ? 0 : side_at(x, y);
    if (side != g_hover_side) { g_hover_side = side; easyui.redraw(); }
}
static void on_leave(int v) { (void)v; g_hover_side = 0; }
static void on_wheel(int up) { zoom(up); }

static void on_key(int value) {
    int key = value & 0xFF, ctrl = (value >> 8) & SYSCALL_INPUT_MOD_CTRL;
    long k = key >= 4 && key <= 87 ? mos_syscall(SYS_USB, SYS_USB_KEY_TO_ASCII, key, 0) : 0;
    if (ctrl && k == 'o') do_open(0);
    else if (ctrl && k == 'c' && g_current >= 0) {
        char path[PATH_SIZE];
        find_join(path, g_folder, g_files[g_current]);
        mos_clipboard_set(path);
    } else if (ctrl) return;
    else if (key == EASYUI_KEY_LEFT || key == EASYUI_KEY_UP) step(-1);
    else if (key == EASYUI_KEY_RIGHT || key == EASYUI_KEY_DOWN || key == EASYUI_KEY_SPACE) step(1);
    else if (k == '+' || k == '=') zoom(1);
    else if (k == '-') zoom(-1);
    else if (k == '0') do_fit(0);
}

int main(int argc, char** argv) {
    if (argc > 1 && argv[1] && argv[1][0]) open_path(argv[1]);
    int w = 800, h = 560;
    if (g_pixels) {
        /* About the picture's size, within reason. */
        uint32_t iw = g_info.width, ih = g_info.height;
        if (iw > 960u) { ih = ih * 960u / iw; iw = 960u; }
        if (ih > 580u) { iw = iw * 580u / ih; ih = 580u; }
        w = iw < 460u ? 460 : (int)iw;
        h = (ih < 240u ? 240 : (int)ih) + TOP + BAR_H;
    }
    easyui.setdarkmode(1);          /* pictures look best on a dark window */
    if (!easyui.init(g_current >= 0 ? g_files[g_current] : "Photos", w, h)) return 1;
    int bar = easyui.createtoolbar();
    easyui.addtool(bar, EASYUI_ICON_OPEN, "Open", do_open);
    easyui.addtotoolbar(bar, easyui.createseparator(0, 0, 9));
    t_prev = easyui.addtool(bar, EASYUI_ICON_BACK, "Previous", do_prev);
    t_next = easyui.addtool(bar, EASYUI_ICON_FORWARD, "Next", do_next);
    easyui.addtoolgap(bar);
    t_out = easyui.addtool(bar, EASYUI_ICON_ZOOMOUT, "", do_out);
    t_in = easyui.addtool(bar, EASYUI_ICON_ZOOMIN, "", do_in);
    t_fit = easyui.addtool(bar, EASYUI_ICON_FIT, "Fit", do_fit);
    start_page = easyui.createstartpage(EASYUI_ICON_IMAGE, "Open a picture",
        "Photos shows .img pictures. Make one in Paint, or pick one of yours.", "Open picture");
    easyui.recallfunc(start_page, ONCLICK, do_open);
    easyui.recallfunc(start_page, ONCHANGE, on_found);
    if (g_current < 0) find_files(start_page, ".img");
    canvas = easyui.createcanvas(0, TOP, w, h - TOP);
    easyui.setanchor(canvas, EASYUI_ANCHOR_LEFT | EASYUI_ANCHOR_RIGHT |
                             EASYUI_ANCHOR_TOP | EASYUI_ANCHOR_BOTTOM);
    easyui.recallfunc(canvas, ONDRAW, draw);
    easyui.recallfunc(canvas, ONPRESS, on_press);
    easyui.recallfunc(canvas, ONMOUSE, on_mouse);
    easyui.recallfunc(canvas, ONLEAVE, on_leave);
    easyui.recallfunc(canvas, ONWHEEL, on_wheel);
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    show_state();
    return easyui.run();
}
