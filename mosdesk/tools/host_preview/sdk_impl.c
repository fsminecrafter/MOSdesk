/* Host implementation of the Minimal-OS syscalls: files via open(), heap via
 * malloc, plus a tiny window server so the real mosWM can be driven. */
#define _GNU_SOURCE
#include "syscall.h"
#include "graphics.h"
#include "window.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <stdlib.h>
#include <unistd.h>
uint32_t harness_cursor_status; uint64_t harness_uptime_ms;
uint32_t* harness_fb; uint32_t harness_w = 1280, harness_h = 720;
syscall_window_info_t harness_windows[8]; int harness_nwin;
uint32_t* harness_frames[8];
struct { uint16_t year; uint8_t month, day, hour, minute, second; } harness_time = {2026, 10, 12, 13, 37, 0};
/* hooks supplied by the driver */
void (*hook_exec)(const char* path);
void (*hook_event)(uint32_t id, const syscall_window_event_t* e);
void (*hook_bounds)(uint32_t id, uint32_t w, uint32_t h);
const char* harness_exec_arg;   /* first argument of the last SYS_EXEC, if any */

static char hid_to_ascii(uint32_t key, uint32_t mods) {
    int shift = (mods & (1u << 1)) != 0;
    if (key >= 4 && key <= 29) return (char)((shift ? 'A' : 'a') + (key - 4));
    if (key >= 30 && key <= 38) return (char)('1' + (key - 30));
    if (key == 39) return '0';
    if (key == 44) return ' ';
    return 0;
}
uint64_t mos_syscall3(uint64_t n, uint64_t a, uint64_t b, uint64_t c) {
    switch (n) {
    case SYS_UPTIME: return harness_uptime_ms;
    case SYS_HEAP: if (a == 1) return (uint64_t)(uintptr_t)calloc(1, c); if (a == 2) { free((void*)(uintptr_t)b); return 0; } return (uint64_t)-1;
    case SYS_OPEN: { int fd = open((const char*)(uintptr_t)a, b == 1 ? O_RDWR : O_RDONLY); return fd < 0 ? (uint64_t)-1 : (uint64_t)fd; }
    case SYS_FWRITE: return (uint64_t)write((int)a, (const void*)(uintptr_t)b, (size_t)c);
    case 34u /* SYS_CREATE */: { int fd = creat((const char*)(uintptr_t)a, 0644); if (fd >= 0) close(fd); return fd < 0 ? (uint64_t)-1 : 0; }
    case 20u /* SYS_DELETE */: return unlink((const char*)(uintptr_t)a) == 0 ? 0 : (uint64_t)-1;
    case SYS_SIZE: { struct stat st; return fstat((int)a, &st) == 0 ? (uint64_t)st.st_size : (uint64_t)-1; }
    case SYS_READ: return (uint64_t)read((int)a, (void*)(uintptr_t)b, (size_t)c);
    case SYS_CLOSE: close((int)a); return 0;
    case SYS_SEEK: return (uint64_t)lseek((int)a, (off_t)b, SEEK_SET) < 0 ? (uint64_t)-1 : 0;
    case SYS_USB: return (uint64_t)(unsigned char)hid_to_ascii((uint32_t)b, (uint32_t)c);
    case SYS_RANDOM: { uint8_t* p = (uint8_t*)(uintptr_t)a; for (uint64_t i = 0; i < b; i++) p[i] = (uint8_t)(i * 37 + 11); return b; }
    case SYS_LISTDIR: {
        const char* p = (const char*)(uintptr_t)a; syscall_dirent_t* e = (syscall_dirent_t*)(uintptr_t)b;
        /* Lists the directory in the host sandbox (cwd holds "0:/..."), sorted by name. */
        DIR* d = opendir(p);
        if (d) {
            static char names[256][64]; unsigned n = 0; struct dirent* de;
            while ((de = readdir(d)) && n < 256u) {
                if (de->d_name[0] == '.' || strlen(de->d_name) >= 64u) continue;
                strcpy(names[n++], de->d_name);
            }
            closedir(d);
            qsort(names, n, sizeof names[0], (int (*)(const void*, const void*))strcmp);
            if (n > c) n = (unsigned)c;
            memset(e, 0, sizeof(*e) * (size_t)c);
            for (unsigned i = 0; i < n; i++) {
                char full[512]; struct stat st; size_t len = strlen(names[i]);
                snprintf(full, sizeof full, "%s/%s", p, names[i]);
                strcpy(e[i].name, names[i]);
                if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) e[i].type = SYSCALL_DIRENT_TYPE_DIR;
                else if (len > 4u && !strcmp(names[i] + len - 4u, ".run")) e[i].type = SYSCALL_DIRENT_TYPE_EXECUTABLE;
                else e[i].type = SYSCALL_DIRENT_TYPE_FILE;
            }
            return n;
        }
        /* No such directory on the host: keep the original tiny fixed tree. */
        memset(e, 0, sizeof(*e) * 4);
        if (!strcmp(p, "0:/programs")) {
            strcpy(e[0].name, "mosdesk"); e[0].type = SYSCALL_DIRENT_TYPE_DIR;
            strcpy(e[1].name, "mosWM");   e[1].type = SYSCALL_DIRENT_TYPE_DIR;
            return 2;
        }
        if (!strcmp(p, "0:/programs/mosdesk")) { strcpy(e[0].name, "mosdesk.run"); e[0].type = SYSCALL_DIRENT_TYPE_EXECUTABLE; return 1; }
        if (!strcmp(p, "0:/programs/mosWM"))   { strcpy(e[0].name, "mosWM.run");   e[0].type = SYSCALL_DIRENT_TYPE_EXECUTABLE; return 1; }
        return (uint64_t)-1;
    }
    case SYS_GET_METADATA: {
        /* Size and a fixed date from the host file. */
        struct stat st; syscall_file_metadata_t* m = (syscall_file_metadata_t*)(uintptr_t)b;
        if (stat((const char*)(uintptr_t)a, &st) != 0) return (uint64_t)-1;
        memset(m, 0, sizeof(*m));
        m->data_length = (uint32_t)st.st_size;
        snprintf(m->last_changed, sizeof m->last_changed, "2026-11-%02d 1%d:%02d:00",
                 (int)(st.st_size % 17) + 1, (int)(st.st_size % 9), (int)(st.st_size % 60));
        strcpy(m->filetype, "binary"); strcpy(m->fileformat, "bin");
        return 0;
    }
    case SYS_EXISTS: { struct stat st; return stat((const char*)(uintptr_t)a, &st) == 0 ? 1u : 0u; }
    case SYS_RMDIR: return rmdir((const char*)(uintptr_t)a) == 0 ? 0 : (uint64_t)-1;
    case SYS_IS_DIR: { struct stat st; return stat((const char*)(uintptr_t)a, &st) == 0 && S_ISDIR(st.st_mode); }
    case SYS_MKDIR: return mkdir((const char*)(uintptr_t)a, 0755) == 0 ? 0 : (uint64_t)-1;
    case SYS_EXEC:
        harness_exec_arg = (c >= 1u && b) ? *(const char* const*)(uintptr_t)b : NULL;
        if (hook_exec) hook_exec((const char*)(uintptr_t)a);
        return 1;
    default: return (uint64_t)-1;
    }
}
uint64_t mos_syscall(uint64_t n, uint64_t a, uint64_t b, uint64_t c) { return mos_syscall3(n, a, b, c); }
uint64_t mos_syscall1(uint64_t n, uint64_t a) {
    if (n == SYS_GETTIME) { memcpy((void*)(uintptr_t)a, &harness_time, sizeof harness_time); return 0; }
    if (n == SYS_UPTIME) return harness_uptime_ms;
    return (uint64_t)-1;
}
uint64_t mos_graphics_acquire(void) { return 0; }
uint64_t mos_graphics_release(void) { return 0; }
uint64_t mos_graphics_info(syscall_graphics_info_t* i) { i->width = harness_w; i->height = harness_h; i->pixel_format = 1; i->pitch = harness_w * 4; return 0; }
uint64_t mos_graphics_blit_surface(const uint32_t* px, uint32_t w, uint32_t h, uint32_t pitch, int32_t sx, int32_t sy, int32_t sw, int32_t sh, int32_t dx, int32_t dy, uint32_t flags) {
    (void)w; (void)h; (void)flags;
    /* The compositor blits the whole scene, then small pointer patches. */
    if (!harness_fb) harness_fb = calloc((size_t)harness_w * harness_h, 4);
    for (int32_t row = 0; row < sh; row++) {
        if (dy + row < 0 || (uint32_t)(dy + row) >= harness_h) continue;
        for (int32_t col = 0; col < sw; col++) {
            if (dx + col < 0 || (uint32_t)(dx + col) >= harness_w) continue;
            harness_fb[(size_t)(dy + row) * harness_w + (uint32_t)(dx + col)] =
                *(const uint32_t*)((const uint8_t*)px + (size_t)(sy + row) * pitch + (size_t)(sx + col) * 4u);
        }
    }
    return 0;
}
uint64_t mos_graphics_present(int32_t x, int32_t y, int32_t w, int32_t h) { (void)x; (void)y; (void)w; (void)h; return 0; }
uint64_t mos_window_register_manager(void) { return 0; }
uint64_t mos_window_list(syscall_window_info_t* w, uint64_t max) { (void)max; memcpy(w, harness_windows, sizeof(harness_windows[0]) * harness_nwin); return (uint64_t)harness_nwin; }
uint64_t mos_window_get_frame(uint32_t id, syscall_window_frame_t* f) {
    for (int i = 0; i < harness_nwin; i++) if (harness_windows[i].id == id) {
        memcpy(f->pixels, harness_frames[i], (size_t)f->width * f->height * 4); return 0; }
    return (uint64_t)-1;
}
uint64_t mos_window_get_icon(uint32_t id, uint32_t* p) { (void)id; (void)p; return SYS_ERR_NOTFOUND; }
uint64_t mos_window_set_flags(uint32_t id, uint32_t f) {
    for (int i = 0; i < harness_nwin; i++) if (harness_windows[i].id == id) {
        if (f & SYSCALL_WINDOW_FOCUSED) for (int j = 0; j < harness_nwin; j++) harness_windows[j].flags &= ~SYSCALL_WINDOW_FOCUSED;
        harness_windows[i].flags = f; harness_windows[i].frame_version++; return 0; }
    return (uint64_t)-1;
}
uint64_t mos_window_set_bounds(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    for (int i = 0; i < harness_nwin; i++) if (harness_windows[i].id == id) {
        int resized = harness_windows[i].width != w || harness_windows[i].height != h;
        harness_windows[i].x = (int32_t)x; harness_windows[i].y = (int32_t)y;
        harness_windows[i].width = w; harness_windows[i].height = h;
        if (resized && hook_bounds) hook_bounds(id, w, h);
        harness_windows[i].frame_version++; return 0; }
    return (uint64_t)-1;
}
uint64_t mos_window_post_event(uint32_t id, const syscall_window_event_t* e) { if (hook_event) hook_event(id, e); return 0; }
uint64_t mos_input_read(syscall_input_event_t* e, uint64_t max, uint64_t a, void* b) { (void)e; (void)max; (void)a; (void)b; return 0; }
void mos_register_cleanup(void (*fn)(void)) { (void)fn; }
void mos_exit() { exit(0); }
void mos_sleep(uint32_t ms) { (void)ms; }
uint64_t mos_write(const char* s, uint32_t n) { return (uint64_t)write(2, s, n); }
uint64_t mos_window_next_event(uint32_t id, syscall_window_event_t* e) { (void)id; (void)e; return 1; }
uint64_t mos_window_get_info(uint32_t id, syscall_window_info_t* i) {
    for (int k = 0; k < harness_nwin; k++) if (harness_windows[k].id == id) { *i = harness_windows[k]; return 0; }
    return (uint64_t)-1;
}
uint64_t mos_window_get_cursor_state(syscall_cursor_state_t* state) { if (state) { memset(state, 0, sizeof(*state)); state->status = harness_cursor_status; } return 0; }

/* ---- tiny window server: windows created by mosWM itself (the Files window) ---- */
static uint32_t harness_next_id = 100;
static uint8_t harness_owned[8];          /* frame buffer allocated here, freed on close */
static int window_index(uint32_t id) { for (int i = 0; i < harness_nwin; i++) if (harness_windows[i].id == id) return i; return -1; }
/* Adds a window whose frame buffer the caller owns (used by the driver for Settings). */
uint32_t harness_add_window(const syscall_window_info_t* info, uint32_t* frame) {
    if (harness_nwin >= 8) return 0;
    harness_windows[harness_nwin] = *info; harness_frames[harness_nwin] = frame; harness_owned[harness_nwin] = 0;
    harness_nwin++;
    return info->id;
}
void harness_remove_window(uint32_t id) {
    int i = window_index(id); if (i < 0) return;
    if (harness_owned[i]) free(harness_frames[i]);
    for (int k = i; k + 1 < harness_nwin; k++) {
        harness_windows[k] = harness_windows[k + 1]; harness_frames[k] = harness_frames[k + 1]; harness_owned[k] = harness_owned[k + 1];
    }
    harness_nwin--;
}
uint32_t mos_window_create(uint32_t a, int32_t x, int32_t y, uint32_t w, uint32_t h, const char* t) {
    (void)a; if (harness_nwin >= 8) return 0;
    int i = harness_nwin++;
    syscall_window_info_t* wi = &harness_windows[i]; memset(wi, 0, sizeof *wi);
    wi->id = harness_next_id++; wi->frame_version = 1; wi->x = x; wi->y = y; wi->width = w; wi->height = h;
    wi->flags = SYSCALL_WINDOW_VISIBLE;
    strncpy(wi->title, t, sizeof(wi->title) - 1u);
    harness_frames[i] = calloc((size_t)harness_w * harness_h, 4); harness_owned[i] = 1;
    return wi->id;
}
uint64_t mos_window_close(uint32_t id) { if (window_index(id) < 0) return (uint64_t)-1; harness_remove_window(id); return 0; }
uint64_t mos_window_set_resizable(uint32_t id, bool b) {
    int i = window_index(id); if (i < 0) return (uint64_t)-1;
    if (b) harness_windows[i].flags |= SYSCALL_WINDOW_RESIZABLE; else harness_windows[i].flags &= ~SYSCALL_WINDOW_RESIZABLE;
    return 0;
}
uint64_t mos_window_set_style(uint32_t id, syscall_window_style_t st) {
    int i = window_index(id); if (i < 0) return (uint64_t)-1;
    harness_windows[i].style = st; harness_windows[i].frame_version++; return 0;
}
uint64_t mos_window_present(uint32_t id, const uint32_t* px, uint32_t pitch, int32_t x, int32_t y, int32_t w, int32_t h) {
    int i = window_index(id); (void)x; (void)y; if (i < 0 || !harness_frames[i]) return (uint64_t)-1;
    /* get_frame reads a dense width*height buffer, so repack rows here. */
    for (int32_t row = 0; row < h && (uint32_t)row < harness_h; row++)
        memcpy(harness_frames[i] + (size_t)row * (uint32_t)w, (const uint8_t*)px + (size_t)row * pitch, (size_t)w * 4u);
    harness_windows[i].frame_version++; return 0;
}

/* Displays that switch at once, like QEMU's; harness_displays gives further
 * ones, with refresh rates. harness_w x harness_h is what the kernel shows:
 * all of them once there is a layout. */
#include "display.h"
#include "graphics.h"
harness_display_t harness_displays[4] = {{.name = "QEMU Monitor"}};
uint32_t harness_display_count = 1;
static void first_display(void) {
    if (!harness_displays[0].width) {
        harness_displays[0].width = harness_w;
        harness_displays[0].height = harness_h;
    }
}
uint32_t mos_display_count(void) { return harness_display_count; }
uint64_t mos_display_changes(void) { return harness_display_count; }
uint64_t mos_display_info(uint32_t d, syscall_display_info_t* i) {
    if (d >= harness_display_count) return SYS_ERR_NOTFOUND;
    first_display();
    const harness_display_t* h = &harness_displays[d];
    memset(i, 0, sizeof(*i));
    i->size = sizeof(*i);
    i->flags = SYS_DISPLAY_CAN_SWITCH | (d ? 0u : SYS_DISPLAY_CAN_SAVE) | (h->shown || !d ? SYS_DISPLAY_SHOWN : 0u);
    i->width = h->width;
    i->height = h->height;
    i->refresh_mhz = h->refresh_mhz;
    i->x = h->x;
    i->y = h->y;
    strcpy(i->name, h->name);
    strcpy(i->adapter, "QEMU/Bochs standard VGA");
    return SYS_SUCCESS;
}
uint32_t mos_display_modes(uint32_t d, syscall_display_mode_t* m, uint32_t max) {
    static const uint16_t sizes[][2] = {{3840, 2160}, {2560, 1440}, {1920, 1080}, {1600, 900},
                                        {1366, 768}, {1280, 720}, {1024, 768}};
    static const uint32_t rates[] = {143998, 119982, 59951};
    if (d >= harness_display_count) return 0;
    first_display();
    const harness_display_t* h = &harness_displays[d];
    uint32_t n = 0;
    for (uint32_t k = 0; k < 7u; k++)
        for (uint32_t r = 0; r < (h->refresh_mhz && k ? 3u : 1u) && n < max; r++) {
            uint32_t rate = !h->refresh_mhz ? 0 : k ? rates[r] : 59997;
            m[n++] = (syscall_display_mode_t){sizes[k][0], sizes[k][1], rate,
                sizes[k][0] == h->width && sizes[k][1] == h->height && rate == h->refresh_mhz ? SYS_DISPLAY_MODE_CURRENT : 0};
        }
    return n;
}
uint64_t mos_display_set_mode(uint32_t d, uint32_t w, uint32_t h, uint32_t refresh, uint32_t flags) {
    if (d >= harness_display_count) return SYS_ERR_NOTFOUND;
    first_display();
    if (flags & SYS_DISPLAY_SET_NOW) {
        harness_displays[d].width = w ? w : 1920;
        harness_displays[d].height = h ? h : 1080;
        if (harness_displays[d].refresh_mhz && refresh) harness_displays[d].refresh_mhz = refresh;
        mos_display_layout(NULL, 0);
    }
    return SYS_SUCCESS;
}
uint64_t mos_display_set(uint32_t d, uint32_t w, uint32_t h, uint32_t flags) {
    return mos_display_set_mode(d, w, h, 0, flags);
}
uint64_t mos_display_layout(const syscall_display_place_t* p, uint32_t n) {
    first_display();
    uint32_t w = n ? 0 : harness_displays[0].width, h = n ? 0 : harness_displays[0].height;
    for (uint32_t i = 0; i < harness_display_count; i++) harness_displays[i].shown = false;
    for (uint32_t i = 0; i < n; i++) {
        harness_display_t* d = &harness_displays[p[i].display];
        d->shown = true;
        d->x = p[i].x;
        d->y = p[i].y;
        if (w < (uint32_t)d->x + d->width) w = (uint32_t)d->x + d->width;
        if (h < (uint32_t)d->y + d->height) h = (uint32_t)d->y + d->height;
    }
    if (w != harness_w || h != harness_h) { free(harness_fb); harness_fb = NULL; }
    harness_w = w;
    harness_h = h;
    return SYS_SUCCESS;
}
