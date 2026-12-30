/*
 * Video - plays .vid videos (Minimal-OS's video format, see mosmedia.h).
 *
 *     run 0:/programs/mos_video.run file.vid
 *
 * mosWM opens .vid files with it. Frames are read from the file as they
 * are needed (never the whole video at once) and decoded on the CPU,
 * using SMP tile decoding when the kernel supports it. The soundtrack
 * plays in the kernel straight from the same file
 * (mos_audio_open_at), and the picture follows the sound's clock, so they
 * stay in step; without a sound card the picture keeps its own time.
 *
 * Space or a click on the picture: play / pause. Left / Right: 5 seconds
 * back / forward. Click or drag the line under the picture to seek.
 * Ctrl+O opens another video; without one the start page lists what it finds.
 */
#include "easyui.h"
#include "audio.h"
#include "mosmedia.h"
#include "find_files.h"
#include "stdlib.h"
#include "string.h"

#define BAR_H 52
#define TOP EASYUI_TOOLBAR_HEIGHT
#define C_BG     0xFF000000u

static char g_path[SYSCALL_AUDIO_PATH_MAX];
static long g_fd = -1;
static mvid_reader_t g_vid;
static uint32_t* g_frame;           /* decoded frame, width x height */
static int64_t g_shown = -1;        /* frame number in g_frame */
static char g_note[96];
static int canvas, start_page;

/* Time. With sound the kernel's playback position is the clock;
 * otherwise uptime since g_clock_start. */
static int g_has_sound;             /* the soundtrack is playing in the kernel */
static int g_playing;
static uint32_t g_pos_ms;           /* position while paused / last computed */
static long g_clock_start;          /* uptime at position 0 (no sound) */
static uint32_t g_audio_pos, g_audio_seen;   /* last kernel position, uptime then */
static int g_seeking;
static uint32_t g_seek_ms;

/* Scaling: each output column's source column. */
static int g_view_x, g_view_y, g_view_w, g_view_h;
static uint32_t* g_xmap;
static int g_xmap_w;
static uint32_t g_xmap_src;         /* ... for a video this wide */

static void append(char* dst, size_t size, const char* src) {
    size_t n = strlen(dst);
    while (*src && n + 1 < size) dst[n++] = *src++;
    dst[n] = '\0';
}

static void append_time(char* dst, size_t size, uint32_t ms) {
    uint32_t s = ms / 1000u;
    char t[16];
    int n = 0;
    uint32_t m = s / 60u;
    char digits[12];
    int d = 0;
    do { digits[d++] = (char)('0' + m % 10u); m /= 10u; } while (m);
    while (d) t[n++] = digits[--d];
    t[n++] = ':';
    t[n++] = (char)('0' + s % 60u / 10u);
    t[n++] = (char)('0' + s % 10u);
    t[n] = '\0';
    append(dst, size, t);
}

static bool file_read(void* ctx, uint64_t offset, void* buf, size_t len) {
    long fd = *(long*)ctx;
    if (offset > 0x7FFFFFFFull || mos_seek(fd, (long)offset) < 0) return false;
    uint8_t* p = (uint8_t*)buf;
    while (len) {
        long got = mos_read(fd, p, len);
        if (got <= 0) return false;
        p += got;
        len -= (size_t)got;
    }
    return true;
}

static void* app_alloc(size_t n) { return malloc(n); }
static void app_free(void* p) { free(p); }

static uint32_t duration(void) { return g_vid.info.duration_ms; }

/* The current position in milliseconds. */
static uint32_t position(void) {
    if (!g_playing) return g_pos_ms;
    long now = mos_uptime();
    uint32_t pos;
    if (g_has_sound) {
        syscall_audio_status_t st;
        mos_audio_status(&st);
        if (st.state == SYSCALL_AUDIO_ENDED || st.state == SYSCALL_AUDIO_IDLE) {
            pos = duration();
        } else {
            /* The kernel reports in steps; fill in between them. */
            if (st.position_ms != g_audio_pos) { g_audio_pos = st.position_ms; g_audio_seen = (uint32_t)now; }
            uint32_t since = (uint32_t)now - g_audio_seen;
            pos = g_audio_pos + (since < 500u ? since : 500u);
        }
    } else {
        pos = (uint32_t)(now - g_clock_start);
    }
    if (pos >= duration()) {
        pos = duration();
        g_playing = 0;
    }
    g_pos_ms = pos;
    return pos;
}

static void start_at(uint32_t ms) {
    if (ms >= duration()) ms = 0;
    g_pos_ms = ms;
    g_playing = 1;
    g_clock_start = mos_uptime() - (long)ms;
    g_audio_pos = ms;
    g_audio_seen = (uint32_t)mos_uptime();
    if (g_has_sound) {
        syscall_audio_status_t st;
        mos_audio_status(&st);
        if (st.state == SYSCALL_AUDIO_IDLE || st.state == SYSCALL_AUDIO_ENDED ||
            strcmp(st.path, g_path) != 0) {
            if (mos_audio_open_at(g_path, (uint32_t)g_vid.info.audio_offset) != (long)SYS_SUCCESS) {
                g_has_sound = 0;
                return;
            }
        }
        mos_audio_seek(ms);
        mos_audio_resume();
    }
}

static void pause_video(void) {
    g_pos_ms = position();
    g_playing = 0;
    if (g_has_sound) mos_audio_pause();
}

static void play_pause(void) {
    if (g_playing) pause_video();
    else start_at(g_pos_ms);
}

static void seek_to(uint32_t ms) {
    if (ms > duration()) ms = duration();
    if (g_playing) start_at(ms);
    else {
        g_pos_ms = ms;
        if (g_has_sound) mos_audio_seek(ms);
    }
}

static void layout(void) {
    int w = easyui.width(), h = easyui.height() - BAR_H - TOP;
    if (h < 1) h = 1;
    uint32_t vw = g_vid.info.width, vh = g_vid.info.height;
    if (!vw || !vh) { g_view_w = g_view_h = 0; return; }
    /* Fit inside, keeping the shape. */
    int fw = w, fh = (int)((uint64_t)vh * (uint32_t)w / vw);
    if (fh > h) { fh = h; fw = (int)((uint64_t)vw * (uint32_t)h / vh); }
    g_view_w = fw; g_view_h = fh;
    g_view_x = (w - fw) / 2; g_view_y = TOP + (h - fh) / 2;
    if (g_xmap_w != fw || g_xmap_src != vw) {
        free(g_xmap);
        g_xmap = (uint32_t*)malloc((size_t)(fw > 0 ? fw : 1) * 4u);
        g_xmap_w = g_xmap ? fw : 0;
        g_xmap_src = vw;
        for (int x = 0; g_xmap && x < fw; x++) g_xmap[x] = (uint32_t)((uint64_t)x * vw / (uint32_t)fw);
    }
}

static void draw_picture(void) {
    uint32_t* px = easyui.pixels();
    int stride = easyui.width(), H = easyui.height() - BAR_H;
    if (!px || !g_frame || g_shown < 0 || !g_xmap || g_xmap_w != g_view_w) return;
    uint32_t vw = g_vid.info.width, vh = g_vid.info.height;
    for (int y = 0; y < g_view_h; y++) {
        int dy = g_view_y + y;
        if (dy < 0 || dy >= H) continue;
        const uint32_t* src = g_frame + (size_t)((uint64_t)y * vh / (uint32_t)g_view_h) * vw;
        uint32_t* dst = px + (size_t)dy * (size_t)stride + g_view_x;
        for (int x = 0; x < g_view_w; x++) {
            uint32_t c = src[g_xmap[x]], a = c >> 24;
            dst[x] = 0xFF000000u | (((c >> 16) & 255u) * a / 255u) << 16 |
                     (((c >> 8) & 255u) * a / 255u) << 8 | ((c & 255u) * a / 255u);
        }
    }
}

/* Where the seek line is. */
static void seek_line(int* x0, int* x1, int* y) {
    *x0 = 64;
    *x1 = easyui.width() - 120;
    *y = easyui.height() - BAR_H / 2;
}

static void draw(int unused) {
    (void)unused;
    const easyui_theme_t* th = easyui.theme();
    int W = easyui.width(), H = easyui.height();
    easyui.fillrect(0, TOP, W, H - BAR_H - TOP, C_BG);
    draw_picture();
    if (g_note[0]) {
        int tw = easyui.textwidth(g_note, 2);
        easyui.drawtext((W - tw) / 2, TOP + (H - BAR_H - TOP) / 2 - 8, g_note, 0xFFF2F5F8u, 2);
    }
    /* Control bar: play button, seek line, time. */
    easyui.fillrect(0, H - BAR_H, W, BAR_H, th->surface);
    int cy = H - BAR_H / 2;
    easyui.fillcircle(32, cy, 17, easyui.accent());
    easyui.drawicon(g_playing ? EASYUI_ICON_PAUSE : EASYUI_ICON_PLAY, 23, cy - 9, 18, 0xFFFFFFFFu);
    int x0, x1, ly;
    seek_line(&x0, &x1, &ly);
    uint32_t pos = g_seeking ? g_seek_ms : g_pos_ms;
    int at = duration() ? x0 + (int)((uint64_t)(x1 - x0) * pos / duration()) : x0;
    easyui.fillroundrect(x0, ly - 2, x1 - x0, 4, 2, th->track);
    easyui.fillroundrect(x0, ly - 2, at - x0, 4, 2, easyui.accent());
    easyui.fillcircle(at, ly, 7, 0xFFFFFFFFu);
    char t[32] = "";
    append_time(t, sizeof t, pos);
    append(t, sizeof t, " / ");
    append_time(t, sizeof t, duration());
    easyui.drawtext(x1 + 18, ly - 6, t, th->muted, 1);
}

/* Shows the frame for the current time; true when it changed. */
static int show_current(void) {
    if (!g_frame) return 0;
    uint32_t n = mvid_frame_at(&g_vid.info, g_seeking ? g_seek_ms : position());
    if ((int64_t)n == g_shown) return 0;
    if (mvid_decode(&g_vid, n, g_frame)) {
        g_shown = n;
        g_note[0] = '\0';
    } else {
        strcpy(g_note, "This video is damaged");
        g_shown = -1;
    }
    return 1;
}

static uint32_t seek_ms_at(int x) {
    int x0, x1, y;
    seek_line(&x0, &x1, &y);
    if (x < x0) x = x0;
    if (x > x1) x = x1;
    return (uint32_t)((uint64_t)duration() * (uint32_t)(x - x0) / (uint32_t)(x1 - x0 > 0 ? x1 - x0 : 1));
}

/* Only a playing video needs a pass for every frame. */
static void on_frame(int unused) {
    (void)unused;
    show_current();
    if (!g_playing) easyui.recallfunc(EASYUI_WINDOW, ONFRAME, 0);
}
static void keep_time(void) { easyui.recallfunc(EASYUI_WINDOW, ONFRAME, g_playing ? on_frame : 0); }
static void toggle(void) { play_pause(); keep_time(); }

static void on_press(int unused) {
    (void)unused;
    if (!g_frame) return;
    int x, y, b;
    easyui.mouse(&x, &y, &b);
    int x0, x1, ly;
    seek_line(&x0, &x1, &ly);
    if (y >= easyui.height() - BAR_H) {
        if (x < 56) toggle();
        else if (x >= x0 - 10 && x <= x1 + 10) { g_seeking = 1; g_seek_ms = seek_ms_at(x); }
    } else {
        toggle();
    }
    easyui.redraw();
}

static void on_mouse(int buttons) {
    if (!g_seeking) return;
    int x;
    easyui.mouse(&x, 0, 0);
    g_seek_ms = seek_ms_at(x);
    if (!(buttons & SYSCALL_MOUSE_BTN_LEFT)) {
        g_seeking = 0;
        seek_to(g_seek_ms);
    }
    show_current();
    easyui.redraw();
}

static void do_open(int unused);

static void on_key(int value) {
    int key = value & 0xFF;
    if ((value >> 8) & SYSCALL_INPUT_MOD_CTRL) {
        if (mos_syscall(SYS_USB, SYS_USB_KEY_TO_ASCII, key, 0) == 'o') do_open(0);
        return;
    }
    if (!g_frame) return;
    if (key == EASYUI_KEY_SPACE || key == EASYUI_KEY_ENTER) toggle();
    else if (key == EASYUI_KEY_LEFT) seek_to(position() > 5000u ? position() - 5000u : 0);
    else if (key == EASYUI_KEY_RIGHT) seek_to(position() + 5000u);
    else if (key == EASYUI_KEY_HOME) seek_to(0);
    else return;
    show_current();
    easyui.redraw();
}

static void on_resize(int unused) {
    (void)unused;
    layout();
}

static void on_close(int unused) {
    (void)unused;
    easyui.quit();
}

static const char* base_name(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static void close_video(void) {
    if (g_has_sound) mos_audio_stop();
    g_has_sound = g_playing = g_seeking = 0;
    g_shown = -1;
    g_pos_ms = 0;
    g_note[0] = '\0';
    free(g_frame);
    g_frame = NULL;
    mvid_close(&g_vid, app_free);
    memset(&g_vid, 0, sizeof g_vid);
    if (g_fd >= 0) mos_close(g_fd);
    g_fd = -1;
}

/* Opens the video; on failure g_note says why. */
static void open_video(const char* path) {
    close_video();
    size_t i = 0;
    for (; path[i] && i + 1 < sizeof g_path; i++) g_path[i] = path[i];
    g_path[i] = '\0';
    g_fd = mos_open(g_path, SYS_O_RDONLY);
    if (g_fd < 0) { strcpy(g_note, "The video could not be opened"); return; }
    long size = mos_size(g_fd);
    if (size <= 0 || !mvid_open(&g_vid, file_read, &g_fd, (uint64_t)size, app_alloc)) {
        strcpy(g_note, "This is not a .vid video, or it is damaged");
        return;
    }
    g_frame = (uint32_t*)calloc((size_t)g_vid.info.width * g_vid.info.height, 4u);
    if (!g_frame) { strcpy(g_note, "Not enough memory for this video"); return; }
    /* The soundtrack, if the machine can play it. */
    g_has_sound = 0;
    if (g_vid.info.has_audio) {
        if (mos_audio_open_at(g_path, (uint32_t)g_vid.info.audio_offset) == (long)SYS_SUCCESS) {
            g_has_sound = 1;
            mos_audio_pause();
        }
    }
    show_current();
    start_at(0);
}

static void show_video(void) {
    easyui.setvisible(start_page, !g_path[0]);
    easyui.setvisible(canvas, g_path[0] != 0);
    easyui.settitle(g_path[0] ? base_name(g_path) : "Video");
    layout();
    keep_time();
    easyui.redraw();
}
static void open_and_show(const char* path) {
    char copy[SYSCALL_AUDIO_PATH_MAX];
    strlcpy_safe(copy, path, sizeof copy);
    open_video(copy);
    show_video();
}
static void on_opened(int ok) { if (ok) open_and_show(easyui.pickedpath()); }
static void do_open(int unused) {
    (void)unused;
    if (g_playing) toggle();
    easyui.pickfile("Open a video", 0, "vid", on_opened);
}
static void on_found(int i) { open_and_show(easyui.getitem(start_page, i)); }

int main(int argc, char** argv) {
    int w = 800, h = 450 + BAR_H + TOP;
    if (argc > 1 && argv[1] && argv[1][0]) open_video(argv[1]);
    if (g_frame) {
        /* The video's size, within reason. */
        uint32_t vw = g_vid.info.width, vh = g_vid.info.height;
        if (vw > 960u) { vh = vh * 960u / vw; vw = 960u; }
        if (vh > 600u) { vw = vw * 600u / vh; vh = 600u; }
        if (vw < 400u) vw = 400u;
        w = (int)vw;
        h = (int)vh + BAR_H + TOP;
    }
    easyui.setdarkmode(1);
    if (!easyui.init(g_frame ? base_name(g_path) : "Video", w, h)) return 1;
    int bar = easyui.createtoolbar();
    easyui.addtool(bar, EASYUI_ICON_OPEN, "Open", do_open);
    start_page = easyui.createstartpage(EASYUI_ICON_FILM, "Open a video",
        "Video plays .vid files. Pick one here, or double-click one in Files.", "Open video");
    easyui.recallfunc(start_page, ONCLICK, do_open);
    easyui.recallfunc(start_page, ONCHANGE, on_found);
    if (!g_path[0]) find_files(start_page, ".vid");
    canvas = easyui.createcanvas(0, TOP, w, h - TOP);
    easyui.setanchor(canvas, EASYUI_ANCHOR_LEFT | EASYUI_ANCHOR_RIGHT |
                             EASYUI_ANCHOR_TOP | EASYUI_ANCHOR_BOTTOM);
    easyui.recallfunc(canvas, ONDRAW, draw);
    easyui.recallfunc(canvas, ONPRESS, on_press);
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    easyui.recallfunc(canvas, ONMOUSE, on_mouse);
    easyui.recallfunc(EASYUI_WINDOW, ONRESIZE, on_resize);
    easyui.recallfunc(EASYUI_WINDOW, ONCLOSE, on_close);
    show_video();
    int result = easyui.run();
    close_video();
    return result;
}
