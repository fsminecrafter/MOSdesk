/*
 * Paint - draw a picture and keep it as an .img file.
 *
 *     run 0:/programs/mos_paint.run [picture.img]
 *
 * The left button draws, the right one erases. The wheel changes the size.
 *   Ctrl+N / O / S            new, open, save (Shift+S: under a new name)
 *   Ctrl+Z / Y                undo, redo
 *   B, E, F                   brush, eraser, fill
 *   [ and ]                   smaller, larger brush
 * A picture larger than the window is shown smaller, never cut off.
 */
#include "easyui.h"
#include "mosmedia.h"
#include "find_files.h"
#include "stdlib.h"
#include "string.h"

#define PAPER   0xFFFFFFFFu
#define PAPER_W 800
#define PAPER_H 500
#define COLOR_BAR 52
#define UNDO_MAX 24
#define UNDO_BYTES (96u * 1024u * 1024u)

static const uint32_t palette[] = {
    0xFF17232Au, 0xFF6B7780u, 0xFFFFFFFFu, 0xFF7A4B2Au, 0xFFC8383Du, 0xFFE35D6Au, 0xFFFF8FB1u, 0xFFE8843Cu, 0xFFF2C14Eu,
    0xFF8BC34Au, 0xFF2E9E6Bu, 0xFF1F9AA8u, 0xFF3DAEE9u, 0xFF2D62C9u, 0xFF8E6CEFu, 0xFFB44AC0u
};
#define COLORS ((int)(sizeof(palette) / sizeof(palette[0])))

enum { BRUSH, ERASER, FILL };

static uint32_t* pic;                   /* the picture */
static int pic_w, pic_h;
static uint32_t color = 0xFF3DAEE9u;
static int tool = BRUSH, size = 8;
static char path[EASYUI_PATH_MAX];      /* "" until it was saved or opened */
static int changed;                     /* since then */

/* A stroke in progress: how much of each pixel it covers, over the picture
 * as it was before (the newest undo step). */
static uint8_t* cover;
static int drawing;                     /* mouse buttons that draw, 0 none */
static int last_x, last_y;              /* in 1/16 picture pixels */

typedef struct { uint32_t* px; int w, h; } snapshot_t;
static snapshot_t undo[UNDO_MAX], redo[UNDO_MAX];
static int undo_count, redo_count;

static int canvas, t_brush, t_eraser, t_fill, t_undo, t_redo, slider;
static int after_ask;                   /* what the user wanted: 1 new, 2 open, 3 close */
static void act(int what);

/* ---- picture and undo ---- */

static void show_title(void) {
    char title[96];
    const char* name = path[0] ? path : "New picture";
    for (const char* p = path; *p; p++) if (*p == '/') name = p + 1;
    strlcpy_safe(title, changed ? "* " : "", sizeof title);
    strlcpy_safe(title + strlen(title), name, sizeof title - strlen(title));
    strlcpy_safe(title + strlen(title), " - Paint", sizeof title - strlen(title));
    easyui.settitle(title);
}

static void set_changed(int on) {
    if (changed == on) return;
    changed = on;
    show_title();
}

static void drop(snapshot_t* list, int* count) {
    while (*count) free(list[--*count].px);
}

static void update_tools(void) {
    easyui.setenabled(t_undo, undo_count > 0);
    easyui.setenabled(t_redo, redo_count > 0);
    easyui.setvalue(t_brush, tool == BRUSH);
    easyui.setvalue(t_eraser, tool == ERASER);
    easyui.setvalue(t_fill, tool == FILL);
    easyui.redraw();
}

static int push(snapshot_t* list, int* count) {
    const size_t bytes = (size_t)pic_w * (size_t)pic_h * 4u;
    size_t held = bytes;
    for (int i = 0; i < *count; i++) held += (size_t)list[i].w * (size_t)list[i].h * 4u;
    while (*count && (*count == UNDO_MAX || held > UNDO_BYTES)) {   /* forget the oldest */
        held -= (size_t)list[0].w * (size_t)list[0].h * 4u;
        free(list[0].px);
        memmove(&list[0], &list[1], sizeof(list[0]) * (size_t)--*count);
    }
    uint32_t* copy = (uint32_t*)malloc(bytes);
    if (!copy) return 0;
    memcpy(copy, pic, bytes);
    list[(*count)++] = (snapshot_t){ copy, pic_w, pic_h };
    return 1;
}

/* Before every change. */
static int remember(void) {
    if (!push(undo, &undo_count)) {
        easyui.messagebox("Paint", "There is not enough memory to go on drawing.");
        return 0;
    }
    drop(redo, &redo_count);
    set_changed(1);
    update_tools();
    return 1;
}

static int set_picture(uint32_t* px, int w, int h) {
    uint8_t* mask = (uint8_t*)calloc((size_t)w * (size_t)h, 1);
    if (!mask) return 0;
    free(cover);
    cover = mask;
    if (px != pic) free(pic);
    pic = px; pic_w = w; pic_h = h;
    drawing = 0;
    return 1;
}

static void go(snapshot_t* from, int* from_count, snapshot_t* to, int* to_count) {
    if (drawing || !*from_count || !push(to, to_count)) return;
    snapshot_t s = from[*from_count - 1];
    if (set_picture(s.px, s.w, s.h)) --*from_count;
    set_changed(1);
    update_tools();
}
static void do_undo(int v) { (void)v; go(undo, &undo_count, redo, &redo_count); }
static void do_redo(int v) { (void)v; go(redo, &redo_count, undo, &undo_count); }

static int new_picture(int w, int h) {
    uint32_t* px = (uint32_t*)malloc((size_t)w * (size_t)h * 4u);
    if (!px) return 0;
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) px[i] = PAPER;
    if (!set_picture(px, w, h)) { free(px); return 0; }
    drop(undo, &undo_count);
    drop(redo, &redo_count);
    path[0] = '\0';
    changed = 0;
    return 1;
}

/* ---- where the picture is in the window ---- */

typedef struct { int x, y, w, h; } view_t;

static view_t view(void) {
    int top = EASYUI_TOOLBAR_HEIGHT, room_w = easyui.width() - 32, room_h = easyui.height() - top - COLOR_BAR - 32;
    view_t v = { 0, 0, pic_w, pic_h };
    if (room_w < 16) room_w = 16;
    if (room_h < 16) room_h = 16;
    if (v.w > room_w) { v.h = (int)((int64_t)v.h * room_w / v.w); v.w = room_w; }
    if (v.h > room_h) { v.w = (int)((int64_t)v.w * room_h / v.h); v.h = room_h; }
    if (v.w < 1) v.w = 1;
    if (v.h < 1) v.h = 1;
    v.x = (easyui.width() - v.w) / 2;
    v.y = top + 16 + (room_h - v.h) / 2;
    return v;
}

/* ---- drawing on it ---- */

static uint32_t blend(uint32_t under, uint32_t over, uint32_t a) {      /* a: 0-255 */
    uint32_t out = 0;
    for (int s = 0; s < 32; s += 8)
        out |= ((((under >> s) & 255u) * (255u - a) + ((over >> s) & 255u) * a + 127u) / 255u) << s;
    return out;
}

static int32_t root(int64_t v) {
    int64_t r = 0, bit = (int64_t)1 << 42;
    while (bit > v) bit >>= 2;
    for (; bit; bit >>= 2) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
    }
    return (int32_t)r;
}

/* A line with round ends; coordinates in 1/16 pixels. Every pixel keeps the
 * most any part of the stroke covered it, so soft edges stay soft. */
static void line_to(int x0, int y0, int x1, int y1, uint32_t c) {
    const int half = size * 8;
    int left = ((x0 < x1 ? x0 : x1) - half) / 16 - 1, right = ((x0 > x1 ? x0 : x1) + half) / 16 + 2;
    int top = ((y0 < y1 ? y0 : y1) - half) / 16 - 1, bottom = ((y0 > y1 ? y0 : y1) + half) / 16 + 2;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > pic_w) right = pic_w;
    if (bottom > pic_h) bottom = pic_h;
    const uint32_t* before = undo[undo_count - 1].px;
    const int64_t dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = top; y < bottom; y++) {
        for (int x = left; x < right; x++) {
            const int64_t px = x * 16 + 8 - x0, py = y * 16 + 8 - y0;
            int64_t t = px * dx + py * dy;
            if (t < 0) t = 0;
            if (t > len2) t = len2;
            const int64_t ex = len2 ? px - dx * t / len2 : px, ey = len2 ? py - dy * t / len2 : py;
            int32_t a = half * 16 - root((ex * ex + ey * ey) * 256) + 128;
            if (a <= 0) continue;
            if (a > 255) a = 255;
            const size_t at = (size_t)y * (size_t)pic_w + (size_t)x;
            if (a <= cover[at]) continue;
            cover[at] = (uint8_t)a;
            pic[at] = blend(before[at], c, (uint32_t)a);
        }
    }
}

/* Paints the area of one colour around (x, y). */
static void fill_at(int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= pic_w || y >= pic_h) return;
    const uint32_t old = pic[(size_t)y * (size_t)pic_w + (size_t)x];
    if (old == c || !remember()) return;
    size_t cap = 4096, n = 0;
    int32_t* stack = (int32_t*)malloc(cap * sizeof(int32_t));
    if (stack) stack[n++] = y * pic_w + x;
    while (stack && n) {
        int32_t at = stack[--n];
        int row = at / pic_w, a = at % pic_w, b;
        uint32_t* line = pic + (size_t)row * (size_t)pic_w;
        if (line[a] != old) continue;
        while (a > 0 && line[a - 1] == old) a--;
        for (b = a; b < pic_w && line[b] == old; b++) line[b] = c;
        for (int side = -1; side <= 1; side += 2) {
            if (row + side < 0 || row + side >= pic_h) continue;
            const uint32_t* next = line + side * pic_w;
            for (int i = a; i < b; i++) {
                if (next[i] != old || (i > a && next[i - 1] == old)) continue;
                if (n == cap) {
                    int32_t* more = (int32_t*)realloc(stack, cap * 2u * sizeof(int32_t));
                    if (!more) break;
                    stack = more;
                    cap *= 2u;
                }
                stack[n++] = (row + side) * pic_w + i;
            }
        }
    }
    free(stack);
}

static void set_tool(int which) { tool = which; update_tools(); }
static void set_size(int to) {
    size = to < 1 ? 1 : to > 60 ? 60 : to;
    easyui.setvalue(slider, size);
    easyui.redraw();
}

/* Which colour of the bar is at (x, y), -1 none. */
static int color_x(int i) { return 16 + i * 32; }
static int color_at(int x, int y) {
    if (y < easyui.height() - COLOR_BAR) return -1;
    for (int i = 0; i < COLORS; i++) if (x >= color_x(i) - 3 && x < color_x(i) + 29) return i;
    return -1;
}

static void on_mouse(int buttons) {
    int x, y;
    easyui.mouse(&x, &y, 0);
    view_t v = view();
    int px = (int)(((int64_t)(x - v.x) * 16 + 8) * pic_w / v.w), py = (int)(((int64_t)(y - v.y) * 16 + 8) * pic_h / v.h);
    const int want = buttons & (SYSCALL_MOUSE_BTN_LEFT | SYSCALL_MOUSE_BTN_RIGHT);
    if (drawing) {
        const uint32_t c = (drawing & SYSCALL_MOUSE_BTN_RIGHT) || tool == ERASER ? PAPER : color;
        line_to(last_x, last_y, px, py, c);
        last_x = px; last_y = py;
        if (!want) { drawing = 0; memset(cover, 0, (size_t)pic_w * (size_t)pic_h); }
    }
    easyui.redraw();        /* also the ring that shows the brush's size */
}

static void begin(int buttons) {
    int x, y;
    easyui.mouse(&x, &y, 0);
    view_t v = view();
    if (drawing || x < v.x - 12 || y < v.y - 12 || x >= v.x + v.w + 12 || y >= v.y + v.h + 12) return;
    int px = (int)(((int64_t)(x - v.x) * 16 + 8) * pic_w / v.w), py = (int)(((int64_t)(y - v.y) * 16 + 8) * pic_h / v.h);
    if (tool == FILL) {
        fill_at(px / 16, py / 16, buttons & SYSCALL_MOUSE_BTN_RIGHT ? PAPER : color);
        easyui.redraw();
        return;
    }
    if (!remember()) return;
    drawing = buttons;
    last_x = px; last_y = py;
    on_mouse(buttons);
}

static void on_press(int button) {
    int x, y;
    easyui.mouse(&x, &y, 0);
    const int i = color_at(x, y);
    if (i >= 0 && button == SYSCALL_MOUSE_BTN_LEFT) {
        color = palette[i];
        if (tool == ERASER) tool = BRUSH;
        update_tools();
    } else if (y < easyui.height() - COLOR_BAR) begin(button);
}

/* easyui presses widgets with the left button only: the right one is seen
 * here. */
static void on_pointer(int buttons) {
    static int before;
    const int right = SYSCALL_MOUSE_BTN_RIGHT;
    if ((buttons & right) && !(before & right)) on_press(right);
    before = buttons;
    on_mouse(buttons);
}

static void on_wheel(int up) { set_size(size + (up > 0 ? 1 : -1) * (size >= 16 ? 4 : 2)); }

static void draw(int unused) {
    (void)unused;
    const easyui_theme_t* th = easyui.theme();
    const int W = easyui.width(), H = easyui.height();
    view_t v = view();
    easyui.fillrect(v.x + 3, v.y + 4, v.w, v.h, 0x28000000u);
    uint32_t* px = easyui.pixels();
    for (int y = 0; y < v.h && v.y + y < H; y++) {
        const uint32_t* src = pic + (size_t)((int64_t)y * pic_h / v.h) * (size_t)pic_w;
        uint32_t* dst = px + (size_t)(v.y + y) * (size_t)W + v.x;
        if (v.w == pic_w) memcpy(dst, src, (size_t)v.w * 4u);
        else for (int x = 0; x < v.w; x++) dst[x] = src[(int64_t)x * pic_w / v.w];
    }
    /* colours */
    easyui.fillrect(0, H - COLOR_BAR, W, COLOR_BAR, th->surface);
    easyui.fillrect(0, H - COLOR_BAR, W, 1, th->border);
    for (int i = 0; i < COLORS; i++) {
        const int x = color_x(i) + 13, y = H - COLOR_BAR / 2;
        if (palette[i] == color) easyui.fillcircle(x, y, 15, th->accent);
        easyui.fillcircle(x, y, palette[i] == color ? 13 : 12, palette[i] == color ? th->background | 0xFF000000u : th->border | 0xFF000000u);
        easyui.fillcircle(x, y, 11, palette[i]);
    }
    /* the brush's size, where the pointer is */
    int mx, my;
    easyui.mouse(&mx, &my, 0);
    if (tool != FILL && mx >= v.x && my >= v.y && mx < v.x + v.w && my < v.y + v.h) {
        const int r = size * v.w / pic_w / 2 + 1, r2 = r * r, in = (r - 1) * (r - 1);
        for (int y = -r; y <= r; y++)
            for (int x = -r; x <= r; x++) {
                const int d = x * x + y * y, sx = mx + x, sy = my + y;
                if (d > r2 || d < in || sx < v.x || sy < v.y || sx >= v.x + v.w || sy >= v.y + v.h) continue;
                uint32_t* p = px + (size_t)sy * (size_t)W + sx;
                const uint32_t c = *p;
                const uint32_t light = ((c >> 16 & 255u) * 3u + (c >> 8 & 255u) * 6u + (c & 255u)) / 10u;
                *p = light > 128u ? 0xFF303A41u : 0xFFE8EDF0u;
            }
    }
}

/* ---- files ---- */

static void open_file(const char* from) {
    long fd = mos_open(from, SYS_O_RDONLY);
    long bytes = fd >= 0 ? mos_size(fd) : -1;
    uint8_t* data = bytes > 0 && bytes <= 64 * 1024 * 1024 ? (uint8_t*)malloc((size_t)bytes) : 0;
    long got = 0;
    while (data && got < bytes) {
        long n = mos_read(fd, data + got, (size_t)(bytes - got));
        if (n <= 0) break;
        got += n;
    }
    if (fd >= 0) mos_close(fd);
    mimg_info_t info;
    uint32_t* px = 0;
    if (data && got == bytes && mimg_info(data, (size_t)bytes, &info)) {
        px = (uint32_t*)malloc((size_t)info.width * info.height * 4u);
        if (px && !mimg_decode(data, (size_t)bytes, px, info.width)) { free(px); px = 0; }
    }
    free(data);
    if (px)     /* see-through parts lie on the paper */
        for (size_t i = 0; i < (size_t)info.width * info.height; i++)
            if (px[i] >> 24 != 255u) px[i] = 0xFF000000u | blend(PAPER, px[i], px[i] >> 24);
    if (!px || !set_picture(px, (int)info.width, (int)info.height)) {
        free(px);
        easyui.alert(EASYUI_ALERT_ERROR, "Paint can't open this picture", "It is not an .img picture, it is damaged, or it is too large.");
        return;
    }
    drop(undo, &undo_count);
    drop(redo, &redo_count);
    strlcpy_safe(path, from, sizeof path);
    changed = 0;
    show_title();
    update_tools();
}

/* Writes a new file first: when that fails (a full disk), the old picture
 * is still there. */
static int write_file(const char* to) {
    char fresh[EASYUI_PATH_MAX + 8];
    const size_t cap = mimg_encode_bound((uint32_t)pic_w, (uint32_t)pic_h);
    uint8_t* data = (uint8_t*)malloc(cap);
    size_t n = data ? mimg_encode(pic, (uint32_t)pic_w, (uint32_t)pic_h, (uint32_t)pic_w, false, data, cap) : 0, done = 0;
    strlcpy_safe(fresh, to, EASYUI_PATH_MAX);
    strcpy(fresh + strlen(fresh), ".new");
    if (mos_exists(fresh) == 1) mos_delete(fresh);
    long fd = n && mos_is_dir(to) != 1 && mos_create(fresh, "image", "img") >= 0 ? mos_open(fresh, SYS_O_RDWR) : -1;
    while (fd > 0 && done < n) {
        long part = mos_fwrite(fd, data + done, n - done);
        if (part <= 0) break;
        done += (size_t)part;
    }
    if (fd > 0) mos_close(fd);
    free(data);
    if (!n || done != n) { mos_delete(fresh); return 0; }
    if (mos_exists(to) == 1) mos_delete(to);
    return mos_rename(fresh, to) == 0;
}

static void on_save_name(int ok) {
    const int what = after_ask;
    after_ask = 0;
    if (!ok) return;
    char to[EASYUI_PATH_MAX];
    strlcpy_safe(to, easyui.pickedpath(), sizeof to);
    if (!find_ends_with(to, ".img") && strlen(to) + 5 < sizeof to) strcpy(to + strlen(to), ".img");
    if (!write_file(to)) {
        easyui.alert(EASYUI_ALERT_ERROR, "The picture was not saved", "The folder can't be written to, or the disk is full.");
        return;
    }
    strlcpy_safe(path, to, sizeof path);
    changed = 0;
    show_title();
    act(what);
}

static void save_as(int v) { (void)v; easyui.savefile("Save picture", find_user_folder("Pictures"), path[0] ? strrchr(path, '/') + 1 : "picture.img", on_save_name); }

static void save(int v) {
    if (!path[0]) { save_as(v); return; }
    const int what = after_ask;
    after_ask = 0;
    if (!write_file(path)) {
        easyui.alert(EASYUI_ALERT_ERROR, "The picture was not saved", "The folder can't be written to, or the disk is full.");
        return;
    }
    changed = 0;
    show_title();
    act(what);
}

static void on_open(int ok) { if (ok) open_file(easyui.pickedpath()); }

static void act(int what) {
    if (what == 1 && new_picture(PAPER_W, PAPER_H)) { show_title(); update_tools(); }
    if (what == 2) easyui.pickfile("Open a picture", find_user_folder("Pictures"), "img", on_open);
    if (what == 3) easyui.quit();
}

static void on_answer(int answer) {
    const int what = after_ask;
    if (answer == 1) { save(0); return; }       /* goes on once it is saved */
    after_ask = 0;
    if (answer == 0) act(what);
}

/* New, Open and closing: first ask about a picture that isn't saved. */
static void leave(int what) {
    if (!changed) { act(what); return; }
    after_ask = what;
    easyui.ask("Save this picture?", "You changed it since it was last saved.", "Save", "Don't save", on_answer);
}
static void do_new(int v) { (void)v; leave(1); }
static void do_open(int v) { (void)v; leave(2); }
static void on_close(int v) { (void)v; leave(3); }
static void do_brush(int v) { (void)v; set_tool(BRUSH); }
static void do_eraser(int v) { (void)v; set_tool(ERASER); }
static void do_fill(int v) { (void)v; set_tool(FILL); }
static void on_size(int v) { size = v; easyui.redraw(); }

static void on_key(int value) {
    const int key = value & 0xFF, mods = value >> 8;
    const int ctrl = mods & SYSCALL_INPUT_MOD_CTRL, shift = mods & SYSCALL_INPUT_MOD_SHIFT;
    const long k = key >= 4 && key <= 56 ? mos_syscall(SYS_USB, SYS_USB_KEY_TO_ASCII, key, 0) : 0;
    if (ctrl) {
        if (k == 'n') leave(1);
        else if (k == 'o') leave(2);
        else if (k == 's') { if (shift) save_as(0); else save(0); }
        else if (k == 'z') { if (shift) do_redo(0); else do_undo(0); }
        else if (k == 'y') do_redo(0);
    } else if (k == 'b') set_tool(BRUSH);
    else if (k == 'e') set_tool(ERASER);
    else if (k == 'f') set_tool(FILL);
    else if (key == 47 || k == '[') set_size(size - 2);
    else if (key == 48 || k == ']') set_size(size + 2);
}

int main(int argc, char** argv) {
    if (!easyui.init("Paint", 860, 640)) return 1;
    int bar = easyui.createtoolbar();
    easyui.addtool(bar, EASYUI_ICON_NEW, "New", do_new);
    easyui.addtool(bar, EASYUI_ICON_OPEN, "Open", do_open);
    easyui.addtool(bar, EASYUI_ICON_SAVE, "Save", save);
    easyui.addtotoolbar(bar, easyui.createseparator(0, 0, 9));
    t_undo = easyui.addtool(bar, EASYUI_ICON_UNDO, "Undo", do_undo);
    t_redo = easyui.addtool(bar, EASYUI_ICON_REDO, "Redo", do_redo);
    easyui.addtotoolbar(bar, easyui.createseparator(0, 0, 9));
    t_brush = easyui.addtool(bar, EASYUI_ICON_BRUSH, "Brush", do_brush);
    t_eraser = easyui.addtool(bar, EASYUI_ICON_ERASER, "Eraser", do_eraser);
    t_fill = easyui.addtool(bar, EASYUI_ICON_FILL, "Fill", do_fill);
    easyui.addtoolgap(bar);
    easyui.addtotoolbar(bar, easyui.createlabel(0, 0, 34, 24, "Size"));
    slider = easyui.createslider(0, 0, 130, 24, 1, 60, size);
    easyui.recallfunc(slider, ONCHANGE, on_size);
    easyui.addtotoolbar(bar, slider);
    canvas = easyui.createcanvas(0, EASYUI_TOOLBAR_HEIGHT, easyui.width(), easyui.height() - EASYUI_TOOLBAR_HEIGHT);
    easyui.setanchor(canvas, EASYUI_ANCHOR_LEFT | EASYUI_ANCHOR_RIGHT | EASYUI_ANCHOR_TOP | EASYUI_ANCHOR_BOTTOM);
    easyui.recallfunc(canvas, ONDRAW, draw);
    easyui.recallfunc(canvas, ONPRESS, on_press);
    easyui.recallfunc(canvas, ONMOUSE, on_pointer);
    easyui.recallfunc(canvas, ONWHEEL, on_wheel);
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    easyui.recallfunc(EASYUI_WINDOW, ONCLOSE, on_close);
    if (!new_picture(PAPER_W, PAPER_H)) return 1;
    if (argc > 1 && argv[1] && argv[1][0]) open_file(argv[1]);
    show_title();
    update_tools();
    return easyui.run();
}
