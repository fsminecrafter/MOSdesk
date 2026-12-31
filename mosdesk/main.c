#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ttrend.h"
#include "minimalos.h"
#include "display.h"
#include "window.h"
#include "stdlib.h"
#include "string.h"
#include "settings.h"
#include "password_hash.h"
#include "input.h"
#include "../mosWM/file_icons.h"

#define SETTINGS_WIDTH 760u
#define SETTINGS_HEIGHT 540u
#define NAV_WIDTH 148u
#define NAV_TOP 52
#define NAV_PITCH 44
#define PASSWORD_MAX_LENGTH 63u

/* Page ids. The sidebar lists them in nav_order, not in numeric order. */
#define PAGE_APPEARANCE 0u
#define PAGE_MOUSE 1u
#define PAGE_CURSOR 2u
#define PAGE_LOGIN 3u
#define PAGE_DESKTOP 4u
#define PAGE_DEBUG 5u
#define PAGE_ABOUT 6u
#define PAGE_TIME 7u
#define PAGE_ANIMATIONS 8u
#define PAGE_DISPLAY 9u
#define PAGE_COUNT 10u

#define WALLPAPER_DIRECTORY "0:/programs/mosWM/assets/wallpapers"
#define THUMB_WIDTH 96u
#define THUMB_HEIGHT 60u
#define TILE_PITCH_X 108
#define TILE_PITCH_Y 86
#define MAX_PHOTOS 16u
#define CONTENT_TOP 43
#define SCROLLBAR_WIDTH 6
#define SCROLLBAR_GRAB 18
#define SCROLLBAR_MIN_THUMB 28

typedef struct {
    char path[MOSDESK_WALLPAPER_PATH_SIZE];
    char label[24];
    bool has_thumb;
    uint32_t pixels[THUMB_WIDTH * THUMB_HEIGHT];
} wallpaper_photo_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t* pixels;
} settings_surface_t;

static settings_surface_t surface;
static mosdesk_settings_t preferences;
static uint32_t window_id;
static uint32_t category;
static bool password_editing;
static char password_entry[PASSWORD_MAX_LENGTH + 1u];
static uint32_t password_entry_length;
static char settings_message[64];
static bool needs_redraw = true;
static bool left_was_down;
static int32_t nav_scroll;
static uint32_t nav_hover = UINT32_MAX;
static int32_t appearance_scroll;
static bool scroll_dragging;
static int32_t scroll_grab_offset;
static wallpaper_photo_t* photos;
static uint32_t photo_count;
static bool photos_loaded;

static const uint32_t nav_order[PAGE_COUNT] = {
    PAGE_APPEARANCE, PAGE_DISPLAY, PAGE_ANIMATIONS, PAGE_MOUSE, PAGE_CURSOR, PAGE_LOGIN,
    PAGE_DESKTOP, PAGE_TIME, PAGE_DEBUG, PAGE_ABOUT
};
/* Scroll offset of the Time page (Appearance has appearance_scroll). */
static int32_t time_scroll;
static int32_t animations_scroll;
static int32_t animations_page_height(void);
static int32_t time_page_height(void);
static int32_t display_page_height(void);
static int32_t display_scroll;
static ttrend_font_t small_font = {1, 1, 0, 0};
static ttrend_font_t large_font = {2, 1, 1, 0};
static ttrend_font_t loaded_font;
static ttrend_font_t loaded_large_font;

static const uint32_t cursor_colors[] = {
    0xFFFFFFFFu, 0xFFFFE4A6u, 0xFF8EC5FFu, 0xFF55D6BEu
};

static const uint32_t accent_colors[] = {
    0xFF59A6D8u, 0xFF48B8A5u, 0xFFD28C54u,
    0xFF69A86Au, 0xFFD66B83u, 0xFFE1B64Cu
};
static const char* const theme_names[] = {
    "Blue", "Teal", "Copper", "Forest", "Rose", "Gold"};

static ttrend_surface_t text_target(void) {
    return (ttrend_surface_t){surface.pixels, surface.width,
                              surface.height, surface.width};
}

static bool resize_surface(uint32_t width, uint32_t height) {
    if (width < 360u || height < 220u ||
        (size_t)width > SIZE_MAX / height / sizeof(uint32_t))
        return false;
    uint32_t* pixels = (uint32_t*)realloc(surface.pixels,
        (size_t)width * height * sizeof(uint32_t));
    if (!pixels) return false;
    surface.pixels = pixels;
    surface.width = width;
    surface.height = height;
    return true;
}

static void fill_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                      uint32_t color) {
    int64_t right = (int64_t)x + width;
    int64_t bottom = (int64_t)y + height;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > surface.width) right = surface.width;
    if (bottom > surface.height) bottom = surface.height;
    for (int32_t py = y; py < bottom; py++) {
        uint32_t* row = surface.pixels + (size_t)py * surface.width;
        for (int32_t px = x; px < right; px++) row[px] = color;
    }
}

static void draw_text(int32_t x, int32_t y, const char* text,
                      uint32_t color, bool large);

/* One pixel of `color` over the surface, by coverage 0-255. */
static void blend_pixel(int32_t x, int32_t y, uint32_t color, uint32_t cover) {
    if (x < 0 || y < 0 || x >= (int32_t)surface.width ||
        y >= (int32_t)surface.height || !cover)
        return;
    uint32_t* at = surface.pixels + (size_t)y * surface.width + x;
    uint32_t a = ((color >> 24) * cover + 127u) / 255u, keep = 255u - a;
    uint32_t d = *at;
    *at = 0xFF000000u |
        ((((d >> 16) & 255u) * keep + ((color >> 16) & 255u) * a) / 255u) << 16 |
        ((((d >> 8) & 255u) * keep + ((color >> 8) & 255u) * a) / 255u) << 8 |
        (((d & 255u) * keep + (color & 255u) * a) / 255u);
}

/* Share (0-255) of pixel (px, py) inside the disc centred at (cx, cy) with
 * radius rad, all in 1/8 pixel; 4x4 samples. */
static uint32_t disc_cover(int32_t px, int32_t py, int32_t cx, int32_t cy,
                           int32_t rad) {
    uint32_t inside = 0;
    for (int32_t j = 0; j < 4; j++) {
        int32_t dy = py * 8 + 2 * j + 1 - cy;
        for (int32_t i = 0; i < 4; i++) {
            int32_t dx = px * 8 + 2 * i + 1 - cx;
            if (dx * dx + dy * dy <= rad * rad) inside++;
        }
    }
    return inside * 255u / 16u;
}

/* A rounded rectangle with anti-aliased corners. */
static void fill_round(int32_t x, int32_t y, int32_t width, int32_t height,
                       int32_t radius, uint32_t color) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2 > width) radius = width / 2;
    if (radius * 2 > height) radius = height / 2;
    if (radius <= 0) {
        fill_rect(x, y, width, height, color);
        return;
    }
    fill_rect(x + radius, y, width - 2 * radius, height, color);
    fill_rect(x, y + radius, radius, height - 2 * radius, color);
    fill_rect(x + width - radius, y + radius, radius, height - 2 * radius,
              color);
    int32_t r8 = radius * 8;
    for (int32_t fy = 0; fy < radius; fy++) {
        for (int32_t fx = 0; fx < radius; fx++) {
            uint32_t cover = disc_cover(fx, fy, r8, r8, r8);
            blend_pixel(x + fx, y + fy, color, cover);
            blend_pixel(x + width - 1 - fx, y + fy, color, cover);
            blend_pixel(x + fx, y + height - 1 - fy, color, cover);
            blend_pixel(x + width - 1 - fx, y + height - 1 - fy, color, cover);
        }
    }
}

/* A disc of radius `radius` centred on the middle of pixel (cx, cy). */
static void fill_disc(int32_t cx, int32_t cy, int32_t radius, uint32_t color) {
    int32_t c8x = cx * 8 + 4, c8y = cy * 8 + 4, r8 = radius * 8 + 4;
    for (int32_t py = cy - radius; py <= cy + radius; py++)
        for (int32_t px = cx - radius; px <= cx + radius; px++)
            blend_pixel(px, py, color, disc_cover(px, py, c8x, c8y, r8));
}

static void stroke_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                        int32_t thickness, uint32_t color) {
    fill_rect(x, y, width, thickness, color);
    fill_rect(x, y + height - thickness, width, thickness, color);
    fill_rect(x, y, thickness, height, color);
    fill_rect(x + width - thickness, y, thickness, height, color);
}

static int32_t content_left(void) {
    return (int32_t)NAV_WIDTH + 22;
}

static int32_t content_width(void) {
    return (int32_t)surface.width - (int32_t)NAV_WIDTH - 44;
}

/* -------------------------------------------------------------- appearance */

/* "john-towner-3Kv48NS4WUU-unsplash.qoi" -> "John Towner" */
static void photo_label(char* output, size_t capacity, const char* name) {
    size_t used = 0;
    uint32_t words = 0;
    bool word_start = true;
    for (size_t i = 0; name[i] && name[i] != '.' && used + 1u < capacity;
         i++) {
        char character = name[i];
        if (character == '-' || character == '_') {
            if (++words >= 2u) break;
            output[used++] = ' ';
            word_start = true;
            continue;
        }
        if (word_start && character >= 'a' && character <= 'z')
            character = (char)(character - 32);
        word_start = false;
        output[used++] = character;
    }
    output[used] = '\0';
}

static bool read_file_exact(const char* path, void* output, size_t size) {
    long fd = (long)mos_syscall(SYS_OPEN, (long)(uintptr_t)path,
                                SYS_O_RDONLY, 0);
    if (fd < 0) return false;
    size_t total = 0;
    bool ok = (long)mos_syscall(SYS_SIZE, fd, 0, 0) == (long)size;
    while (ok && total < size) {
        long got = (long)mos_syscall(SYS_READ, fd,
            (long)(uintptr_t)((uint8_t*)output + total),
            (long)(size - total));
        if (got <= 0) ok = false;
        else total += (size_t)got;
    }
    mos_syscall(SYS_CLOSE, fd, 0, 0);
    return ok;
}

/* Lists the bundled photos and loads their small previews (the .thm files in thumbs/:
 * "MTHB", u16 width, u16 height, then 0xAARRGGBB pixels). */
static void load_photos(void) {
    if (photos_loaded) return;
    photos_loaded = true;
    static syscall_dirent_t entries[64];
    long count = (long)mos_syscall(SYS_LISTDIR,
        (long)(uintptr_t)WALLPAPER_DIRECTORY, (long)(uintptr_t)entries, 64);
    if (count <= 0) return;
    if (count > 64) count = 64;
    photos = (wallpaper_photo_t*)malloc(sizeof(wallpaper_photo_t) *
                                        MAX_PHOTOS);
    if (!photos) return;
    static uint8_t thumb_file[8u + THUMB_WIDTH * THUMB_HEIGHT * 4u];
    for (long i = 0; i < count && photo_count < MAX_PHOTOS; i++) {
        const char* name = entries[i].name;
        size_t length = strlen(name);
        if (entries[i].type == SYSCALL_DIRENT_TYPE_DIR || length < 5u ||
            (strcmp(name + length - 4u, ".qoi") &&
             strcmp(name + length - 4u, ".img")) ||
            sizeof(WALLPAPER_DIRECTORY) + length + 12u >
                MOSDESK_WALLPAPER_PATH_SIZE)
            continue;
        wallpaper_photo_t* photo = &photos[photo_count++];
        memset(photo, 0, sizeof(*photo));
        strcpy(photo->path, WALLPAPER_DIRECTORY "/");
        strcpy(photo->path + sizeof(WALLPAPER_DIRECTORY), name);
        photo_label(photo->label, sizeof(photo->label), name);

        char thumb_path[MOSDESK_WALLPAPER_PATH_SIZE];
        strcpy(thumb_path, WALLPAPER_DIRECTORY "/thumbs/");
        size_t prefix = strlen(thumb_path);
        memcpy(thumb_path + prefix, name, length - 4u);
        strcpy(thumb_path + prefix + length - 4u, ".thm");
        if (read_file_exact(thumb_path, thumb_file, sizeof(thumb_file)) &&
            !memcmp(thumb_file, "MTHB", 4u) &&
            thumb_file[4] == THUMB_WIDTH && thumb_file[5] == 0u &&
            thumb_file[6] == THUMB_HEIGHT && thumb_file[7] == 0u) {
            memcpy(photo->pixels, thumb_file + 8u, sizeof(photo->pixels));
            photo->has_thumb = true;
        }
    }
}

/* A small rendition of the built-in Minimal-OS wallpaper `style`. */
static void draw_theme_tile(int32_t x, int32_t y, uint32_t style) {
    static const uint8_t colors[6][6] = {
        {9u, 20u, 38u, 31u, 104u, 158u},
        {7u, 27u, 31u, 20u, 111u, 105u},
        {35u, 19u, 12u, 139u, 79u, 39u},
        {12u, 31u, 20u, 83u, 132u, 76u},
        {37u, 17u, 25u, 166u, 72u, 104u},
        {39u, 30u, 12u, 155u, 119u, 47u}
    };
    const uint8_t* palette = colors[style < 6u ? style : 0u];
    for (uint32_t row = 0; row < THUMB_HEIGHT; row++) {
        int32_t py = y + (int32_t)row;
        if (py < 0 || py >= (int32_t)surface.height) continue;
        for (uint32_t column = 0; column < THUMB_WIDTH; column++) {
            int32_t px = x + (int32_t)column;
            if (px < 0 || px >= (int32_t)surface.width) continue;
            uint32_t t = (column * 255u / THUMB_WIDTH +
                          row * 255u / THUMB_HEIGHT) / 2u;
            uint32_t red = (palette[0] * (255u - t) + palette[3] * t) / 255u;
            uint32_t green = (palette[1] * (255u - t) + palette[4] * t) / 255u;
            uint32_t blue = (palette[2] * (255u - t) + palette[5] * t) / 255u;
            /* The hourglass: two bars, one long and two short diagonals. */
            int32_t lx = (int32_t)column - 58, ly = (int32_t)row - 14;
            bool logo = lx >= 0 && lx <= 30 && ly >= 0 && ly <= 30 &&
                (ly <= 1 || ly >= 29 || (lx + ly >= 29 && lx + ly <= 31) ||
                 (lx - ly >= -1 && lx - ly <= 1 && (ly <= 12 || ly >= 18)));
            if (logo) {
                red = (red * 3u + 220u) / 4u;
                green = (green * 3u + 235u) / 4u;
                blue = (blue * 3u + 247u) / 4u;
            }
            surface.pixels[(size_t)py * surface.width + (uint32_t)px] =
                0xFF000000u | red << 16 | green << 8 | blue;
        }
    }
}

static uint32_t mix_rgb(uint32_t from, uint32_t to, uint32_t t) {
    uint32_t r = (((from >> 16) & 255u) * (255u - t) + ((to >> 16) & 255u) * t) / 255u;
    uint32_t g = (((from >> 8) & 255u) * (255u - t) + ((to >> 8) & 255u) * t) / 255u;
    uint32_t b = ((from & 255u) * (255u - t) + (to & 255u) * t) / 255u;
    return 0xFF000000u | r << 16 | g << 8 | b;
}

/* ----------------------------------------------------- animated controls
 * Switches slide, selections fade between buttons, the sidebar highlight
 * glides to the chosen page and a click sends a ripple through the button.
 * Each animated value is kept by key and eased towards its target every
 * time the window is drawn; while any is still moving the window keeps
 * redrawing (ui_animating). Settings > Animations > Interface turns this
 * off, and then everything jumps straight to its end state. */
#define UI_ANIM_SLOTS 64u
#define RIPPLE_MS 380u
typedef struct {
    uint32_t key;               /* 0: free */
    int32_t value;              /* x 256 */
    uint32_t used;              /* frame it was last asked for */
} ui_anim_t;

static ui_anim_t ui_anims[UI_ANIM_SLOTS];
static uint32_t ui_frame;
static uint64_t ui_now;
static uint32_t ui_elapsed;
static bool ui_animating;
static bool ui_was_animating;
static int32_t press_x, press_y;
static uint64_t press_ms;
static bool press_valid;

static uint64_t ui_uptime(void) {
    return (uint64_t)mos_syscall(SYS_UPTIME, 0, 0, 0);
}

static bool ui_animations_on(void) { return preferences.anim_interface != 0u; }

/* Once per drawn frame, before any ui_smooth(). */
static void ui_anim_frame(void) {
    uint64_t now = ui_uptime();
    /* Time only passes for animations that were already running; a fresh
     * one starts from its first step. */
    ui_elapsed = ui_was_animating && now > ui_now
        ? (uint32_t)(now - ui_now > 60u ? 60u : now - ui_now) : 0u;
    ui_now = now;
    ui_frame++;
    ui_animating = false;
}

static uint32_t ui_key(uint32_t kind, int32_t a, int32_t b) {
    uint32_t v = kind * 0x9E3779B1u ^ (uint32_t)a * 0x85EBCA77u ^
                 (uint32_t)b * 0xC2B2AE3Du;
    return v ? v : 1u;
}

/* `target` approached with time constant `tau_ms`. The first time a key is
 * seen it starts at its target. */
static int32_t ui_smooth(uint32_t key, int32_t target, uint32_t tau_ms) {
    ui_anim_t* slot = NULL;
    ui_anim_t* oldest = &ui_anims[0];
    for (uint32_t i = 0; i < UI_ANIM_SLOTS; i++) {
        if (ui_anims[i].key == key) { slot = &ui_anims[i]; break; }
        if (ui_anims[i].used < oldest->used) oldest = &ui_anims[i];
    }
    if (!slot) {
        slot = oldest;
        slot->key = key;
        slot->value = target * 256;
    }
    slot->used = ui_frame;
    int32_t goal = target * 256;
    int32_t diff = goal - slot->value;
    if (!ui_animations_on() || (diff < 48 && diff > -48)) {
        slot->value = goal;
        return target;
    }
    slot->value += (int32_t)((int64_t)diff * ui_elapsed /
                             (tau_ms + ui_elapsed));
    ui_animating = true;
    return slot->value / 256;
}

/* Remembers a click for the ripple of whatever was clicked. */
static void ui_press(int32_t x, int32_t y) {
    press_x = x;
    press_y = y;
    press_ms = ui_uptime();
    press_valid = true;
}

/* A ripple spreading from the last click, if it landed in this rounded
 * rectangle not long ago. */
static void draw_ripple(int32_t x, int32_t y, int32_t width, int32_t height,
                        int32_t radius, uint32_t color) {
    if (!press_valid || !ui_animations_on() ||
        press_x < x || press_y < y || press_x >= x + width ||
        press_y >= y + height)
        return;
    uint64_t age = ui_now > press_ms ? ui_now - press_ms : 0u;
    if (age >= RIPPLE_MS) return;
    ui_animating = true;
    int32_t t = (int32_t)(age * 1024u / RIPPLE_MS);
    int32_t eased = 1024 - (1024 - t) * (1024 - t) / 1024;
    int32_t reach = width > height ? width : height;
    int32_t r = 6 + reach * eased / 1024;
    uint32_t alpha = (uint32_t)(110 * (1024 - t) / 1024);
    for (int32_t py = y; py < y + height; py++) {
        for (int32_t px = x; px < x + width; px++) {
            int32_t dx = px - press_x, dy = py - press_y;
            if (dx * dx + dy * dy > r * r) continue;
            /* Stay inside the rounded corners. */
            int32_t cx = px < x + radius ? x + radius
                : px >= x + width - radius ? x + width - radius - 1 : px;
            int32_t cy = py < y + radius ? y + radius
                : py >= y + height - radius ? y + height - radius - 1 : py;
            int32_t ex = px - cx, ey = py - cy;
            if (ex * ex + ey * ey > radius * radius) continue;
            blend_pixel(px, py, color, alpha);
        }
    }
}

/* An on/off switch: a pill whose knob slides across and whose colour
 * fades to the accent. Drawn at (x, y), 46 x 24, with "On"/"Off" beside. */
static void draw_text(int32_t x, int32_t y, const char* text,
                      uint32_t color, bool large);
static void draw_switch(int32_t x, int32_t y, bool on) {
    int32_t v = ui_smooth(ui_key(1u, x, y), on ? 255 : 0, 45u);
    uint32_t track = mix_rgb(0xFFC3CCD3u, preferences.accent_color,
                             (uint32_t)v);
    fill_round(x, y, 46, 24, 12, track);
    draw_ripple(x - 6, y - 6, 58, 36, 18, 0xFFFFFFFFu);
    int32_t knob_x = x + 12 + 22 * v / 255;
    fill_disc(knob_x, y + 13, 9, 0x30000000u);
    fill_disc(knob_x, y + 12, 9, 0xFFFFFFFFu);
    draw_text(x + 58, y + 6, on ? "On" : "Off", 0xFF34434Cu, false);
}

/* A miniature window in the given style: MOSDESK_UI_STYLE_MODERN (flat dark
 * title bar, round buttons) or MOSDESK_UI_STYLE_AERO (tinted glass frame,
 * glossy title, red close button). */
static void draw_style_tile(int32_t x, int32_t y, uint32_t style) {
    uint32_t accent = preferences.accent_color;
    /* Desktop behind the window. */
    for (int32_t row = 0; row < (int32_t)THUMB_HEIGHT; row++)
        fill_rect(x, y + row, (int32_t)THUMB_WIDTH, 1,
                  mix_rgb(0xFF1C4F7Au, 0xFF5FA3C9u,
                          (uint32_t)(row * 255 / (int32_t)THUMB_HEIGHT)));
    int32_t wx = x + 12, wy = y + 8, ww = 72, wh = 46;
    if (style == MOSDESK_UI_STYLE_AERO) {
        /* Glass frame with a gloss on the upper half of the title. */
        for (int32_t row = 0; row < wh; row++) {
            uint32_t glass = mix_rgb(mix_rgb(0xFF3C78A8u, accent, 120u),
                                     0xFFFFFFFFu,
                                     row < 7 ? 120u - (uint32_t)row * 8u : 40u);
            fill_rect(wx, wy + row, ww, 1, glass);
        }
        stroke_rect(wx, wy, ww, wh, 1, 0xFF1D3247u);
        stroke_rect(wx + 1, wy + 1, ww - 2, wh - 2, 1, 0xFFCFE3F2u);
        fill_rect(wx + 4, wy + 14, ww - 8, wh - 18, 0xFFF0F0F0u);
        stroke_rect(wx + 3, wy + 13, ww - 6, wh - 16, 1, 0xFF4A6378u);
        fill_rect(wx + 6, wy + 5, 22, 4, 0xFF13263Au);
        /* Minimize/maximize strip and the red close button. */
        fill_rect(wx + ww - 33, wy + 1, 14, 8, 0xFFB8CEDEu);
        stroke_rect(wx + ww - 33, wy + 1, 14, 8, 1, 0xFF34495Cu);
        fill_rect(wx + ww - 19, wy + 1, 15, 8, 0xFFC9452Eu);
        stroke_rect(wx + ww - 19, wy + 1, 15, 8, 1, 0xFF4A1A12u);
        fill_rect(wx + ww - 13, wy + 4, 3, 3, 0xFFFFFFFFu);
    } else if (style == MOSDESK_UI_STYLE_LIQUID) {
        /* Dark rounded glass with a lit rim and a bright top edge. */
        uint32_t behind = mix_rgb(0xFF1C4F7Au, 0xFF5FA3C9u, 90u);
        fill_round(wx - 1, wy - 1, ww + 2, wh + 2, 9,
                   mix_rgb(behind, 0xFFFFFFFFu, 120u));
        fill_round(wx, wy, ww, wh, 8, mix_rgb(behind, 0xFF161A1Fu, 150u));
        fill_rect(wx + 8, wy, ww - 16, 1, mix_rgb(behind, 0xFFFFFFFFu, 200u));
        fill_round(wx + 3, wy + 13, ww - 6, wh - 16, 5, 0xFFF3F5F6u);
        fill_rect(wx + 24, wy + 5, 24, 3, 0xFFF4F7F8u);
        for (int32_t i = 0; i < 3; i++)
            fill_round(wx + ww - 11 - i * 8, wy + 4, 6, 6, 3,
                       mix_rgb(behind, 0xFFFFFFFFu, i ? 110u : 170u));
    } else {
        fill_rect(wx, wy, ww, wh, 0xFF536773u);
        fill_rect(wx + 1, wy + 1, ww - 2, 12, 0xFF263945u);
        fill_rect(wx + 1, wy + 13, ww - 2, wh - 14, 0xFFF3F5F6u);
        fill_rect(wx + 24, wy + 5, 24, 3, 0xFFF4F7F8u);
        for (int32_t i = 0; i < 3; i++)
            fill_rect(wx + ww - 10 - i * 8, wy + 4, 5, 5,
                      i ? 0xFF8EA1AEu : accent);
    }
    /* A few lines of "content". */
    for (int32_t i = 0; i < 3; i++)
        fill_rect(wx + 9, wy + 20 + i * 7, 30 + (i % 2) * 18, 3, 0xFFB6C2CBu);
    /* The panel along the bottom. */
    if (style == MOSDESK_UI_STYLE_AERO) {
        fill_rect(x, y + (int32_t)THUMB_HEIGHT - 6, (int32_t)THUMB_WIDTH, 6,
                  mix_rgb(0xFF1B3550u, accent, 60u));
        fill_rect(x, y + (int32_t)THUMB_HEIGHT - 6, (int32_t)THUMB_WIDTH, 1,
                  0xFFC6DCEBu);
        fill_rect(x + 2, y + (int32_t)THUMB_HEIGHT - 6, 6, 6,
                  mix_rgb(accent, 0xFFFFFFFFu, 70u));
    } else if (style == MOSDESK_UI_STYLE_LIQUID) {
        /* The floating capsule panel. */
        fill_round(x + 6, y + (int32_t)THUMB_HEIGHT - 9,
                   (int32_t)THUMB_WIDTH - 12, 7, 3, 0xFF2B3A46u);
        fill_rect(x + 9, y + (int32_t)THUMB_HEIGHT - 9,
                  (int32_t)THUMB_WIDTH - 18, 1, 0xFFB9D2E3u);
        fill_round(x + 8, y + (int32_t)THUMB_HEIGHT - 8, 5, 5, 2, accent);
    } else {
        fill_rect(x, y + (int32_t)THUMB_HEIGHT - 6, (int32_t)THUMB_WIDTH, 6,
                  0xFF1B1E20u);
    }
}

static void draw_photo_tile(int32_t x, int32_t y,
                            const wallpaper_photo_t* photo) {
    if (!photo->has_thumb) {
        fill_rect(x, y, (int32_t)THUMB_WIDTH, (int32_t)THUMB_HEIGHT,
                  0xFFC9D3DAu);
        moswm_draw_file_icon_sized(surface.pixels, surface.width,
            surface.height, x + 32, y + 14, MOSWM_ICON_IMAGE, 32u);
        return;
    }
    for (uint32_t row = 0; row < THUMB_HEIGHT; row++) {
        int32_t py = y + (int32_t)row;
        if (py < 0 || py >= (int32_t)surface.height) continue;
        for (uint32_t column = 0; column < THUMB_WIDTH; column++) {
            int32_t px = x + (int32_t)column;
            if (px < 0 || px >= (int32_t)surface.width) continue;
            surface.pixels[(size_t)py * surface.width + (uint32_t)px] =
                photo->pixels[row * THUMB_WIDTH + column] | 0xFF000000u;
        }
    }
}

static uint32_t tile_columns(void) {
    int32_t columns = (content_width() + 12) / TILE_PITCH_X;
    return columns < 1 ? 1u : (uint32_t)columns;
}

static int32_t tile_rows(uint32_t tiles) {
    uint32_t columns = tile_columns();
    return (int32_t)((tiles + columns - 1u) / columns);
}

/* Vertical layout of the Appearance page, before scrolling is applied: the
 * window style, the accent swatches, then the wallpaper gallery (themes,
 * photos, photo fit). */
static int32_t style_y(void) { return 96; }
static int32_t window_bg_y(void) { return style_y() + TILE_PITCH_Y + 46; }
static int32_t accent_y(void) { return window_bg_y() + 78; }
static int32_t wallpaper_themes_y(void) { return accent_y() + 102; }
static int32_t wallpaper_photos_y(void) {
    return wallpaper_themes_y() + tile_rows(6u) * TILE_PITCH_Y + 34;
}
static int32_t wallpaper_fit_y(void) {
    return wallpaper_photos_y() +
           (photo_count ? tile_rows(photo_count) * TILE_PITCH_Y : 24) + 34;
}
static int32_t appearance_page_height(void) { return wallpaper_fit_y() + 52; }

static int32_t appearance_max_scroll(void) {
    int32_t overflow = appearance_page_height() - (int32_t)surface.height;
    return overflow > 0 ? overflow : 0;
}

/* The scrollbar runs down the right edge of the page, below the header. */
static int32_t scroll_track_top(void) { return CONTENT_TOP + 6; }
static int32_t scroll_track_length(void) {
    return (int32_t)surface.height - CONTENT_TOP - 12;
}
/* The scrolling page shown now: Appearance or Time. */
static int32_t page_height(void) {
    if (category == PAGE_ANIMATIONS) return animations_page_height();
    if (category == PAGE_DISPLAY) return display_page_height();
    return category == PAGE_TIME ? time_page_height()
                                 : appearance_page_height();
}
static int32_t* page_scroll(void) {
    if (category == PAGE_ANIMATIONS) return &animations_scroll;
    if (category == PAGE_DISPLAY) return &display_scroll;
    return category == PAGE_TIME ? &time_scroll : &appearance_scroll;
}
static int32_t page_max_scroll(void) {
    int32_t overflow = page_height() - (int32_t)surface.height;
    return overflow > 0 ? overflow : 0;
}
static void scroll_page_by(int32_t step) {
    int32_t* scroll = page_scroll();
    *scroll += step;
    if (*scroll > page_max_scroll()) *scroll = page_max_scroll();
    if (*scroll < 0) *scroll = 0;
}
static int32_t scroll_thumb_length(void) {
    int32_t track = scroll_track_length();
    int32_t thumb = track * (int32_t)surface.height / page_height();
    if (thumb < SCROLLBAR_MIN_THUMB) thumb = SCROLLBAR_MIN_THUMB;
    return thumb > track ? track : thumb;
}
static int32_t scroll_thumb_top(void) {
    int32_t max_scroll = page_max_scroll();
    if (max_scroll <= 0) return scroll_track_top();
    return scroll_track_top() +
           (scroll_track_length() - scroll_thumb_length()) *
               *page_scroll() / max_scroll;
}

/* Covers scrolled content under the page header and draws the scrollbar. */
static void draw_page_scrollbar(void) {
    fill_rect((int32_t)NAV_WIDTH + 1, 0,
              (int32_t)surface.width - (int32_t)NAV_WIDTH - 1, CONTENT_TOP,
              0xFFF3F5F6u);
    if (page_max_scroll() > 0) {
        int32_t x = (int32_t)surface.width - SCROLLBAR_WIDTH - 5;
        fill_round(x, scroll_track_top(), SCROLLBAR_WIDTH,
                  scroll_track_length(), SCROLLBAR_WIDTH / 2, 0xFFDDE4E9u);
        fill_round(x, scroll_thumb_top(), SCROLLBAR_WIDTH,
                  scroll_thumb_length(), SCROLLBAR_WIDTH / 2,
                  scroll_dragging ? preferences.accent_color : 0xFF94A5B1u);
    }
}

static void draw_tile_frame(int32_t x, int32_t y, bool selected,
                            const char* label) {
    stroke_rect(x - 1, y - 1, (int32_t)THUMB_WIDTH + 2,
                (int32_t)THUMB_HEIGHT + 2, 1, 0xFFB5C1C9u);
    if (selected) {
        stroke_rect(x - 4, y - 4, (int32_t)THUMB_WIDTH + 8,
                    (int32_t)THUMB_HEIGHT + 8, 2, preferences.accent_color);
        fill_rect(x + (int32_t)THUMB_WIDTH - 20, y + 4, 16, 16,
                  preferences.accent_color);
        fill_rect(x + (int32_t)THUMB_WIDTH - 16, y + 12, 3, 3, 0xFFFFFFFFu);
        fill_rect(x + (int32_t)THUMB_WIDTH - 14, y + 13, 3, 3, 0xFFFFFFFFu);
        fill_rect(x + (int32_t)THUMB_WIDTH - 12, y + 10, 3, 3, 0xFFFFFFFFu);
        fill_rect(x + (int32_t)THUMB_WIDTH - 10, y + 8, 3, 3, 0xFFFFFFFFu);
    }
    draw_text(x, y + (int32_t)THUMB_HEIGHT + 7, label,
              selected ? 0xFF273640u : 0xFF667680u, false);
}

static void draw_appearance_page(void) {
    load_photos();
    static const char* const fit_names[4] = {
        "Fill", "Crop", "Stretch", "Rotate"};
    int32_t left = content_left();
    int32_t scroll = appearance_scroll;
    uint32_t columns = tile_columns();
    bool using_photo = preferences.wallpaper_path[0] != '\0';

    static const char* const style_names[3] = {"Modern", "2000s Aero",
                                               "Liquid Glass"};
    draw_text(left, style_y() - 33 - scroll, "Window style", 0xFF34434Cu,
              true);
    for (uint32_t i = 0; i < 3u; i++) {
        int32_t x = left + (int32_t)i * TILE_PITCH_X;
        int32_t y = style_y() - scroll;
        draw_style_tile(x, y, i);
        draw_tile_frame(x, y, preferences.ui_style == i, style_names[i]);
    }
    /* What is behind window content: easyui apps follow this too. */
    static const char* const window_bg_names[3] = {"Style default", "Solid", "Glass"};
    draw_text(left, window_bg_y() - 33 - scroll, "Window background", 0xFF34434Cu,
              true);
    for (uint32_t i = 0; i < 3u; i++) {
        int32_t x = left + (int32_t)i * 124;
        int32_t y = window_bg_y() - scroll;
        bool selected = preferences.window_background == i;
        fill_round(x, y, 116, 28, 6,
                   selected ? preferences.accent_color : 0xFFDCE2E6u);
        draw_text(x + 14, y + 9, window_bg_names[i],
                  selected ? 0xFFFFFFFFu : 0xFF34434Cu, false);
    }
    draw_text(left + 3 * 124 + 4, window_bg_y() + 9 - scroll,
              preferences.window_background == MOSDESK_WINDOW_BG_GLASS
                  ? "Apps show frosted glass behind their content"
                  : preferences.window_background == MOSDESK_WINDOW_BG_SOLID
                      ? "Plain colour, also in Liquid Glass"
                      : "Glass in Liquid Glass only",
              0xFF667680u, false);
    draw_text(left, accent_y() - 33 - scroll, "Desktop accent",
              0xFF34434Cu, true);
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t x = left + (int32_t)i * 50;
        int32_t y = accent_y() - scroll;
        fill_round(x, y, 30, 30, 7, accent_colors[i]);
        if ((preferences.accent_color & 0x00FFFFFFu) ==
            (accent_colors[i] & 0x00FFFFFFu))
            fill_round(x - 2, y - 4, 34, 3, 1, 0xFF34434Cu);
        /* One label per swatch: proportional text cannot be aligned with
         * runs of spaces the way the monospace bitmap font was. */
        draw_text(x, y + 36, theme_names[i], 0xFF667680u, false);
    }
    draw_text(left, wallpaper_themes_y() - 33 - scroll,
              "Minimal-OS wallpapers", 0xFF34434Cu, true);
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t x = left + (int32_t)(i % columns) * TILE_PITCH_X;
        int32_t y = wallpaper_themes_y() - scroll +
                    (int32_t)(i / columns) * TILE_PITCH_Y;
        draw_theme_tile(x, y, i);
        draw_tile_frame(x, y, !using_photo && preferences.wallpaper == i,
                        theme_names[i]);
    }
    draw_text(left, wallpaper_photos_y() - 33 - scroll, "Photo wallpapers",
              0xFF34434Cu, true);
    if (!photo_count)
        draw_text(left, wallpaper_photos_y() - scroll,
                  "No photos are installed.", 0xFF667680u, false);
    for (uint32_t i = 0; i < photo_count; i++) {
        int32_t x = left + (int32_t)(i % columns) * TILE_PITCH_X;
        int32_t y = wallpaper_photos_y() - scroll +
                    (int32_t)(i / columns) * TILE_PITCH_Y;
        draw_photo_tile(x, y, &photos[i]);
        draw_tile_frame(x, y, using_photo &&
            !strcmp(preferences.wallpaper_path, photos[i].path),
            photos[i].label);
    }
    draw_text(left, wallpaper_fit_y() - 33 - scroll, "Photo fit",
              0xFF34434Cu, true);
    for (uint32_t i = 0; i < 4u; i++) {
        int32_t x = left + (int32_t)i * 84 + (i == 3u ? 16 : 0);
        int32_t y = wallpaper_fit_y() - scroll;
        bool selected = i < 3u && preferences.wallpaper_mode == i;
        fill_round(x, y, 76, 28, 6,
                  selected ? preferences.accent_color : 0xFFDCE2E6u);
        draw_text(x + 14, y + 9, fit_names[i],
                  selected ? 0xFFFFFFFFu : 0xFF34434Cu, false);
    }

    /* Scrolled content must not show through the page header. */
    draw_page_scrollbar();
}

/* Dragging the scrollbar thumb, or pressing the track to jump there. Returns
 * true while the pointer belongs to the scrollbar. */
static bool page_scroll_drag(int32_t x, int32_t y, bool pressed) {
    int32_t max_scroll = page_max_scroll();
    if (pressed && max_scroll > 0 && y >= CONTENT_TOP &&
        x >= (int32_t)surface.width - SCROLLBAR_GRAB) {
        int32_t offset = y - scroll_thumb_top();
        scroll_grab_offset = offset >= 0 && offset < scroll_thumb_length()
            ? offset : scroll_thumb_length() / 2;
        scroll_dragging = true;
    }
    if (!scroll_dragging) return false;
    int32_t travel = scroll_track_length() - scroll_thumb_length();
    int32_t position = y - scroll_grab_offset - scroll_track_top();
    if (position < 0) position = 0;
    if (position > travel) position = travel;
    *page_scroll() = travel > 0 ? position * max_scroll / travel : 0;
    return true;
}

static bool appearance_page_click(int32_t x, int32_t y) {
    int32_t left = content_left();
    int32_t page_y = y + appearance_scroll;
    uint32_t columns = tile_columns();
    if (y < CONTENT_TOP || x < left) return false;
    if (page_y >= style_y() && page_y < style_y() + (int32_t)THUMB_HEIGHT + 20) {
        int32_t index = (x - left) / TILE_PITCH_X;
        if (index >= 3 || x - left - index * TILE_PITCH_X >= (int32_t)THUMB_WIDTH)
            return false;
        preferences.ui_style = (uint32_t)index;
        return true;
    }
    if (page_y >= window_bg_y() && page_y < window_bg_y() + 28) {
        int32_t index = (x - left) / 124;
        if (index >= 3 || x - left - index * 124 >= 116) return false;
        preferences.window_background = (uint32_t)index;
        return true;
    }
    if (page_y >= accent_y() - 4 && page_y < accent_y() + 36) {
        int32_t index = (x - left) / 50;
        if (index >= 6) return false;
        preferences.accent_color = accent_colors[index];
        return true;
    }
    for (uint32_t i = 0; i < 6u + photo_count; i++) {
        uint32_t index = i < 6u ? i : i - 6u;
        int32_t tile_x = left + (int32_t)(index % columns) * TILE_PITCH_X;
        int32_t tile_y = (i < 6u ? wallpaper_themes_y()
                                 : wallpaper_photos_y()) +
                         (int32_t)(index / columns) * TILE_PITCH_Y;
        if (x < tile_x || x >= tile_x + (int32_t)THUMB_WIDTH ||
            page_y < tile_y || page_y >= tile_y + (int32_t)THUMB_HEIGHT + 20)
            continue;
        memset(preferences.wallpaper_path, 0,
               sizeof(preferences.wallpaper_path));
        if (i < 6u) {
            preferences.wallpaper = i;
            preferences.accent_color = accent_colors[i];
        } else {
            strcpy(preferences.wallpaper_path, photos[index].path);
        }
        return true;
    }
    if (page_y >= wallpaper_fit_y() && page_y < wallpaper_fit_y() + 28) {
        for (uint32_t i = 0; i < 4u; i++) {
            int32_t button_x = left + (int32_t)i * 84 + (i == 3u ? 16 : 0);
            if (x < button_x || x >= button_x + 76) continue;
            if (i < 3u) preferences.wallpaper_mode = i;
            else preferences.wallpaper_rotation =
                (preferences.wallpaper_rotation + 1u) % 4u;
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------------ sidebar */

static int32_t nav_max_scroll(void) {
    int32_t overflow = NAV_TOP + (int32_t)PAGE_COUNT * NAV_PITCH + 8 -
                       (int32_t)surface.height;
    return overflow > 0 ? overflow : 0;
}

static uint32_t nav_row_at(int32_t x, int32_t y) {
    if (x < 0 || x >= (int32_t)NAV_WIDTH || y < NAV_TOP - 4) return UINT32_MAX;
    int32_t row = (y + nav_scroll - NAV_TOP) / NAV_PITCH;
    if (y + nav_scroll < NAV_TOP || row < 0 || row >= (int32_t)PAGE_COUNT)
        return UINT32_MAX;
    return (uint32_t)row;
}

static void draw_about_page(void) {
    int32_t left = content_left();
    moswm_draw_file_icon_sized(surface.pixels, surface.width, surface.height,
                               left, 60, MOSWM_ICON_COMPUTER, 64u);
    draw_text(left + 80, 70, "MOSdesk", 0xFF273640u, true);
    draw_text(left + 80, 96, "Desktop and window manager for Minimal-OS",
              0xFF667680u, false);
    static const char* const lines[] = {
        "Right-click desktop icons and files for more actions.",
        "Scroll the sidebar when the window is too short for it.",
        "",
        "Typeface: Inter.  Cursors: Posy's Cursor by Michiel de Boer.",
        "Photos: Unsplash contributors, credited under each picture."
    };
    for (uint32_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        draw_text(left, 150 + (int32_t)i * 20, lines[i], 0xFF4D5E69u, false);
}

static void draw_cursor_icon(int32_t x, int32_t y, uint32_t scale,
                             uint32_t fill_color) {
    static const char* const shape[] = {
        "#...........", "##..........", "#x#.........",
        "#xx#........", "#xxx#.......", "#xxxx#......",
        "#xxxxx#.....", "#xxxxxx#....", "#xxxxxxx#...",
        "#xxxxxxxx#..", "#xxxxx###...", "#xx#xx#......",
        "...#..#......", "...#..#......", "....##......."
    };
    for (uint32_t row = 0; row < sizeof(shape) / sizeof(shape[0]); row++) {
        for (uint32_t column = 0; column < 12u; column++) {
            uint32_t color = shape[row][column] == '#'
                ? 0xFF263640u : shape[row][column] == 'x'
                    ? fill_color : 0u;
            if (color)
                fill_rect(x + (int32_t)(column * scale),
                          y + (int32_t)(row * scale),
                          (int32_t)scale, (int32_t)scale, color);
        }
    }
}

static void draw_text(int32_t x, int32_t y, const char* text,
                      uint32_t color, bool large) {
    ttrend_surface_t target = text_target();
    ttrend_draw_text(&target, x, y, text, color,
                     large ? &large_font : &small_font);
}

static void draw_control_labels(void) {
    if (category == 1u) {
        char speed[5];
        uint32_t length;
        if (preferences.mouse_speed >= 100u) {
            speed[0] = (char)('0' + preferences.mouse_speed / 100u);
            speed[1] = (char)('0' + (preferences.mouse_speed / 10u) % 10u);
            speed[2] = (char)('0' + preferences.mouse_speed % 10u);
            length = 3u;
        } else {
            speed[0] = (char)('0' + preferences.mouse_speed / 10u);
            speed[1] = (char)('0' + preferences.mouse_speed % 10u);
            length = 2u;
        }
        speed[length] = '%';
        speed[length + 1u] = '\0';
        draw_text((int32_t)NAV_WIDTH + 22, 63, "Pointer speed",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 129, speed,
                  0xFF667680u, false);
        draw_text((int32_t)NAV_WIDTH + 22, 176, "Drag to adjust",
                  0xFF667680u, false);
    } else if (category == 2u) {
        draw_text((int32_t)NAV_WIDTH + 22, 63, "Cursor fill",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 159, "Size",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 29, 201, "100%",
                  0xFF34434Cu, false);
        draw_text((int32_t)NAV_WIDTH + 85, 201, "200%",
                  0xFF34434Cu, false);
        draw_text((int32_t)NAV_WIDTH + 22, 220, "Pack",
                  0xFF34434Cu, false);
        draw_text((int32_t)NAV_WIDTH + 43, 243, "Posy",
                  preferences.cursor_pack == MOSDESK_CURSOR_PACK_POSY
                      ? 0xFFFFFFFFu : 0xFF34434Cu, false);
        draw_text((int32_t)NAV_WIDTH + 139, 243, "Classic",
                  preferences.cursor_pack == MOSDESK_CURSOR_PACK_CLASSIC
                      ? 0xFFFFFFFFu : 0xFF34434Cu, false);
    } else if (category == 3u) {
        draw_text((int32_t)NAV_WIDTH + 22, 63, "Password sign-in",
                  0xFF34434Cu, true);
        if (password_editing) {
            draw_text((int32_t)NAV_WIDTH + 22, 167,
                      "Enter a password of at least 4 characters.",
                      0xFF667680u, false);
            draw_text((int32_t)NAV_WIDTH + 22, 188, "Press Enter to save",
                      0xFF667680u, false);
        } else if (preferences.login_enabled) {
            /* Below the Change/Disable password buttons (y 106-185) so the
             * note no longer draws on top of the button labels. */
            draw_text((int32_t)NAV_WIDTH + 22, 199,
                      "Sign-in is required after restart.",
                      0xFF667680u, false);
        } else {
            draw_text((int32_t)NAV_WIDTH + 22, 161,
                      "The desktop opens automatically.",
                      0xFF667680u, false);
        }
    } else if (category == 4u) {
        draw_text((int32_t)NAV_WIDTH + 22, 63, "Click once to open / run",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 161,
                  "Off uses double-click to open / run.",
                  0xFF667680u, false);
        draw_text((int32_t)NAV_WIDTH + 22, 195, "Desktop icon grid",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 273,
                  "Off allows free placement.", 0xFF667680u, false);
    } else if (category == PAGE_DEBUG) {
        draw_text((int32_t)NAV_WIDTH + 22, 63, "FPS meter",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 161,
                  "Frame, pointer and mouse-event rates, top right.",
                  0xFF667680u, false);
        draw_text((int32_t)NAV_WIDTH + 22, 195, "Profiler",
                  0xFF34434Cu, true);
        draw_text((int32_t)NAV_WIDTH + 22, 273,
                  "Time mosWM spends in each stage of a frame.",
                  0xFF667680u, false);
    }
}

static void draw_time_page(void);

static void draw_settings_message(void) {
    if (settings_message[0])
        draw_text((int32_t)NAV_WIDTH + 22,
                  (int32_t)surface.height - 22, settings_message,
                  0xFFB43A32u, false);
}

static void draw_animations_page(void);
static void draw_display_page(void);

static void draw_window(void) {
    ui_anim_frame();
    fill_rect(0, 0, (int32_t)surface.width, (int32_t)surface.height,
              0xFFF3F5F6u);
    if (nav_scroll > nav_max_scroll()) nav_scroll = nav_max_scroll();
    if (appearance_scroll > appearance_max_scroll())
        appearance_scroll = appearance_max_scroll();
    if (category == PAGE_TIME && time_scroll > page_max_scroll())
        time_scroll = page_max_scroll();
    if (category == PAGE_ANIMATIONS && animations_scroll > page_max_scroll())
        animations_scroll = page_max_scroll();
    if (category == PAGE_DISPLAY && display_scroll > page_max_scroll())
        display_scroll = page_max_scroll();
    if (category == PAGE_APPEARANCE) draw_appearance_page();
    else if (category == PAGE_ANIMATIONS) draw_animations_page();
    else if (category == PAGE_DISPLAY) draw_display_page();
    else if (category == PAGE_ABOUT) draw_about_page();
    else if (category == PAGE_TIME) draw_time_page();

    /* Sidebar: rows scroll underneath the fixed title. */
    static const moswm_file_icon_t nav_icons[PAGE_COUNT] = {
        MOSWM_ICON_APPEARANCE, MOSWM_ICON_MOUSE, MOSWM_ICON_POINTER,
        MOSWM_ICON_LOCK, MOSWM_ICON_DESKTOP, MOSWM_ICON_TERMINAL,
        MOSWM_ICON_INFO, MOSWM_ICON_NETWORK, MOSWM_ICON_VIDEO,
        MOSWM_ICON_COMPUTER};
    static const char* const nav_names[PAGE_COUNT] = {
        "Appearance", "Mouse", "Cursor", "Login", "Desktop", "Debug",
        "About", "Date & time", "Animations", "Display"};
    fill_rect(0, 0, (int32_t)NAV_WIDTH, (int32_t)surface.height,
              0xFFE6EAEDu);
    /* Hover fades in and out; the selection glides to the chosen row. */
    int32_t selected_row = 0;
    for (uint32_t i = 0; i < PAGE_COUNT; i++) {
        if (nav_order[i] == category) selected_row = (int32_t)i;
        int32_t row = NAV_TOP + (int32_t)i * NAV_PITCH - nav_scroll;
        int32_t lit = ui_smooth(ui_key(2u, (int32_t)i, 0),
                                nav_hover == i && nav_order[i] != category
                                    ? 255 : 0, 35u);
        if (lit)
            fill_round(10, row, 128, NAV_PITCH - 4, 7,
                       mix_rgb(0xFFE6EAEDu, 0xFFDCE4EAu, (uint32_t)lit));
    }
    int32_t glide = ui_smooth(ui_key(3u, 0, 0),
                              NAV_TOP + selected_row * NAV_PITCH, 55u) -
                    nav_scroll;
    fill_round(10, glide, 128, NAV_PITCH - 4, 7, 0xFFD4E4EFu);
    fill_round(12, glide + 8, 3, NAV_PITCH - 20, 1, preferences.accent_color);
    for (uint32_t i = 0; i < PAGE_COUNT; i++) {
        uint32_t page = nav_order[i];
        int32_t row = NAV_TOP + (int32_t)i * NAV_PITCH - nav_scroll;
        if (row + NAV_PITCH <= NAV_TOP - 4 || row >= (int32_t)surface.height)
            continue;
        draw_ripple(10, row, 128, NAV_PITCH - 4, 7, 0xFFFFFFFFu);
        moswm_draw_file_icon_sized(surface.pixels, surface.width,
                                   surface.height, 18, row + 3,
                                   nav_icons[page], 32u);
        draw_text(58, row + 15, nav_names[page], 0xFF34434Cu, false);
    }
    fill_rect(0, 0, (int32_t)NAV_WIDTH, NAV_TOP - 4, 0xFFE6EAEDu);
    draw_text(16, 15, "Settings", 0xFF273640u, true);
    if (nav_max_scroll() > 0) {
        int32_t track = (int32_t)surface.height - NAV_TOP - 8;
        int32_t thumb = track * track /
            ((int32_t)PAGE_COUNT * NAV_PITCH + 8);
        if (thumb < 20) thumb = 20;
        fill_round((int32_t)NAV_WIDTH - 6, NAV_TOP + (track - thumb) *
                   nav_scroll / nav_max_scroll(), 3, thumb, 1, 0xFFA9B8C3u);
    }
    fill_rect((int32_t)NAV_WIDTH, 0, 1, (int32_t)surface.height,
              0xFFD2D9DEu);
    fill_rect((int32_t)NAV_WIDTH + 14, 42,
              (int32_t)surface.width - (int32_t)NAV_WIDTH - 28,
              1, 0xFFD2D9DEu);
    if (category == PAGE_APPEARANCE) {
        draw_text(content_left(), 15, "Appearance", 0xFF273640u, true);
        draw_settings_message();
        return;
    }
    if (category == PAGE_ABOUT) {
        draw_text(content_left(), 15, "About", 0xFF273640u, true);
        return;
    }
    if (category == PAGE_TIME) {
        draw_text(content_left(), 15, "Date & time", 0xFF273640u, true);
        draw_settings_message();
        return;
    }
    if (category == PAGE_DISPLAY) {
        draw_text(content_left(), 15, "Display", 0xFF273640u, true);
        draw_settings_message();
        return;
    }
    if (category == PAGE_ANIMATIONS) {
        draw_text(content_left(), 15, "Animations", 0xFF273640u, true);
        draw_settings_message();
        return;
    }

    if (category == PAGE_DEBUG) {
        draw_text(content_left(), 15, "Debug", 0xFF273640u, true);
        draw_switch((int32_t)NAV_WIDTH + 22, 111, preferences.debug_fps);
        draw_switch((int32_t)NAV_WIDTH + 22, 234,
                    preferences.debug_profiler);
    } else if (category == 1u) {
        int32_t track_x = (int32_t)NAV_WIDTH + 22;
        int32_t track_y = 101;
        int32_t track_width = (int32_t)surface.width - track_x - 24;
        int32_t marker = track_width *
            (int32_t)(preferences.mouse_speed - 50u) / 150;
        fill_round(track_x, track_y, track_width, 5, 2, 0xFFBCC6CDu);
        fill_round(track_x, track_y, marker, 5, 2, preferences.accent_color);
        fill_disc(track_x + marker, track_y + 2, 9, preferences.accent_color);
        fill_disc(track_x + marker, track_y + 2, 4, 0xFFFFFFFFu);
    } else if (category == 2u) {
        draw_cursor_icon((int32_t)surface.width - 52, 58, 2u,
                         preferences.cursor_fill);
        for (uint32_t i = 0; i < 4; i++) {
            int32_t x = (int32_t)NAV_WIDTH + 22 + (int32_t)i * 37;
            fill_round(x, 106, 25, 25, 5, cursor_colors[i]);
            if ((preferences.cursor_fill & 0x00FFFFFFu) ==
                (cursor_colors[i] & 0x00FFFFFFu))
                fill_round(x - 2, 100, 29, 3, 1, preferences.accent_color);
        }
        fill_round((int32_t)NAV_WIDTH + 22, 191, 48, 27, 6, 0xFFDCE2E6u);
        fill_round((int32_t)NAV_WIDTH + 78, 191, 48, 27, 6, 0xFFDCE2E6u);
        fill_round(ui_smooth(ui_key(6u, 0, 0), (int32_t)NAV_WIDTH +
                       (preferences.cursor_scale == 1u ? 30 : 86), 45u),
                   212, 32, 3, 1, preferences.accent_color);
        for (uint32_t pack = 0; pack < 2u; pack++) {
            int32_t px = (int32_t)NAV_WIDTH + 22 + (int32_t)pack * 94;
            uint32_t v = (uint32_t)ui_smooth(ui_key(5u, px, 234),
                preferences.cursor_pack == pack ? 255 : 0, 40u);
            fill_round(px, 234, 84, 28, 6,
                       mix_rgb(0xFFDCE2E6u, preferences.accent_color, v));
            draw_ripple(px, 234, 84, 28, 6, 0xFFFFFFFFu);
        }
    } else if (category == 3u) {
        if (password_editing) {
            int32_t field_w = (int32_t)surface.width - (int32_t)NAV_WIDTH - 44;
            fill_round((int32_t)NAV_WIDTH + 22, 106, field_w, 38, 7,
                       0xFFBCC6CDu);
            fill_round((int32_t)NAV_WIDTH + 23, 107, field_w - 2, 36, 6,
                       0xFFFFFFFFu);
            char masked[PASSWORD_MAX_LENGTH + 1u];
            for (uint32_t i = 0; i < password_entry_length; i++)
                masked[i] = '*';
            masked[password_entry_length] = '\0';
            draw_text((int32_t)NAV_WIDTH + 34, 118, masked,
                      0xFF34434Cu, false);
        } else if (preferences.login_enabled) {
            fill_round((int32_t)NAV_WIDTH + 22, 106, 160, 34, 8,
                      preferences.accent_color);
            draw_ripple((int32_t)NAV_WIDTH + 22, 106, 160, 34, 8,
                        0xFFFFFFFFu);
            fill_round((int32_t)NAV_WIDTH + 22, 151, 160, 34, 8,
                      0xFFDCE2E6u);
            draw_ripple((int32_t)NAV_WIDTH + 22, 151, 160, 34, 8,
                        preferences.accent_color);
        } else {
            fill_round((int32_t)NAV_WIDTH + 22, 106, 160, 34, 8,
                      preferences.accent_color);
            draw_ripple((int32_t)NAV_WIDTH + 22, 106, 160, 34, 8,
                        0xFFFFFFFFu);
        }
    } else {
        draw_switch((int32_t)NAV_WIDTH + 22, 111,
                    preferences.click_once_open);
        draw_switch((int32_t)NAV_WIDTH + 22, 234, preferences.grid_enabled);
    }
    draw_control_labels();
    if (category == 3u && !password_editing) {
        draw_text((int32_t)NAV_WIDTH + 33, 117,
                  preferences.login_enabled ? "Change password"
                                            : "Set password",
                  0xFFFFFFFFu, false);
        if (preferences.login_enabled)
            draw_text((int32_t)NAV_WIDTH + 48, 162, "Disable password",
                      0xFF34434Cu, false);
    }
    draw_settings_message();
}

/* mosWM writes some of the settings itself, after this program read them:
 * the volume, where desktop icons were put and the modes of further screens.
 * They are taken as they are now, so that saving does not undo them. */
static void take_desktop_changes(mosdesk_settings_t* settings) {
    mosdesk_settings_t now = mosdesk_settings_load();
    memcpy(settings->desktop_icon_x, now.desktop_icon_x,
           sizeof(now.desktop_icon_x));
    memcpy(settings->desktop_icon_y, now.desktop_icon_y,
           sizeof(now.desktop_icon_y));
    settings->audio_volume = now.audio_volume;
    settings->audio_muted = now.audio_muted;
    memcpy(settings->audio_output, now.audio_output,
           sizeof(now.audio_output));
    for (uint32_t i = 0; i < MOSDESK_DISPLAYS_MAX; i++) {
        mosdesk_display_t* entry = &settings->displays[i];
        if (!entry->name[0]) *entry = now.displays[i];
        if (memcmp(entry->name, now.displays[i].name, sizeof(entry->name)))
            continue;
        entry->width = now.displays[i].width;
        entry->height = now.displays[i].height;
        entry->refresh_mhz = now.displays[i].refresh_mhz;
    }
}

static void save_preferences(const mosdesk_settings_t* previous) {
    take_desktop_changes(&preferences);
    if (!mosdesk_settings_save(&preferences)) {
        preferences = *previous;
        strcpy(settings_message, "Unable to save settings.");
        return;
    }
    settings_message[0] = '\0';
}

static void save_login_password(void) {
    if (password_entry_length < 4u) {
        strcpy(settings_message, "Use at least 4 characters.");
        return;
    }
    mosdesk_settings_t updated = preferences;
    if (mos_syscall(SYS_RANDOM,
            (long)(uintptr_t)updated.password_salt,
            (long)sizeof(updated.password_salt), 0) !=
        (long)sizeof(updated.password_salt)) {
        strcpy(settings_message, "Could not create password salt.");
        return;
    }
    if (!mosdesk_password_hash(updated.password_salt,
            password_entry, updated.password_hash)) {
        strcpy(settings_message, "Could not set password.");
        return;
    }
    updated.login_enabled = 1u;
    updated.onboarding_complete = 1u;
    take_desktop_changes(&updated);
    if (!mosdesk_settings_save(&updated)) {
        strcpy(settings_message, "Unable to save password settings.");
        return;
    }
    preferences = updated;
    password_editing = false;
    password_entry_length = 0;
    memset(password_entry, 0, sizeof(password_entry));
    settings_message[0] = '\0';
}

/* ------------------------------------------------------------- time page
 *
 * Clock style, date format, time zone and internet time. Opened from the
 * sidebar or by right-clicking the panel clock ("mosdesk.run time").
 */

#define TIME_CLOCK_Y 60
#define TIME_DATE_Y 134
#define TIME_ZONE_Y 208
#define TIME_SYNC_Y 282
#define TIME_URL_Y 346
#define TIME_POLL_Y 414
#define TIME_STATUS_Y 466
#define TIME_BUTTON_H 30

static int32_t time_page_height(void) { return TIME_STATUS_Y + 40; }

/* Bumped whenever the page changes in a way the settings do not show
 * (typing in the address field). */
static uint32_t time_ui_generation;
static bool poll_dragging;

/* The server address while it is being edited. */
static struct {
    bool active;
    char text[MOSDESK_TIME_URL_SIZE];
    uint32_t length;
} url_entry;

static uint16_t now_year;
static uint8_t now_month = 1, now_day = 1, now_hour, now_minute;

/* The local date and time, as the panel shows it. */
static void read_local_time(void) {
    struct {
        uint16_t year;
        uint8_t month, day, hour, minute, second;
    } now = {0};
    if (mos_syscall(SYS_GETTIME, (long)(uintptr_t)&now, 0, 0) != SYS_SUCCESS ||
        now.month < 1u || now.month > 12u)
        return;
    now_year = now.year; now_month = now.month; now_day = now.day;
    now_hour = now.hour; now_minute = now.minute;
    mosdesk_apply_utc_offset(&now_year, &now_month, &now_day, &now_hour,
                             &now_minute, preferences.utc_offset_minutes);
}

static bool inside(int32_t px, int32_t py, int32_t x, int32_t y,
                   int32_t width, int32_t height) {
    return px >= x && px < x + width && py >= y && py < y + height;
}

/* A button; a selected one is filled with the accent, and the fill fades
 * between buttons as the selection moves. */
static void draw_button(int32_t x, int32_t y, int32_t width, const char* label,
                        bool selected) {
    uint32_t v = (uint32_t)ui_smooth(ui_key(4u, x, y + *page_scroll()),
                                     selected ? 255 : 0, 40u);
    fill_round(x, y, width, TIME_BUTTON_H, 7,
               mix_rgb(0xFFDCE2E6u, preferences.accent_color, v));
    draw_ripple(x, y, width, TIME_BUTTON_H, 7,
                v > 127u ? 0xFFFFFFFFu : preferences.accent_color);
    int32_t text_width = (int32_t)ttrend_text_width(label, &small_font);
    draw_text(x + (width - text_width) / 2, y + 10, label,
              mix_rgb(0xFF34434Cu, 0xFFFFFFFFu, v), false);
}

static int32_t url_field_width(void) { return content_width() - 78; }

static int32_t poll_track_width(void) {
    int32_t width = content_width() - 12;
    return width > 40 ? width : 40;
}

static void draw_url_field(int32_t x, int32_t y) {
    int32_t width = url_field_width();
    fill_round(x, y, width, 34, 7,
               url_entry.active ? preferences.accent_color : 0xFFBCC6CDu);
    fill_round(x + 1, y + 1, width - 2, 32, 6, 0xFFFFFFFFu);
    const char* start = url_entry.active ? url_entry.text
                                         : preferences.time_sync_url;
    /* Show the end of a long address, where the caret is. */
    while (*start &&
           (int32_t)ttrend_text_width(start, &small_font) > width - 24)
        start++;
    draw_text(x + 10, y + 11, start, 0xFF34434Cu, false);
    if (url_entry.active) {
        int32_t caret = x + 11 + (int32_t)ttrend_text_width(start, &small_font);
        fill_rect(caret, y + 8, 2, 18, preferences.accent_color);
    }
}

static void append(char* line, size_t capacity, const char* text) {
    size_t at = strlen(line);
    while (*text && at + 1u < capacity) line[at++] = *text++;
    line[at] = '\0';
}

static void append_number(char* line, size_t capacity, uint64_t value) {
    char digits[21];
    uint32_t count = 0;
    do { digits[count++] = (char)('0' + value % 10u); value /= 10u; }
    while (value && count < sizeof(digits));
    char text[22];
    uint32_t at = 0;
    while (count) text[at++] = digits[--count];
    text[at] = '\0';
    append(line, capacity, text);
}

static void draw_time_page(void) {
    int32_t left = content_left();
    int32_t s = time_scroll;
    read_local_time();
    char time_text[12], date_text[12], line[96];

    draw_text(left, TIME_CLOCK_Y - s, "Clock", 0xFF34434Cu, true);
    draw_button(left, TIME_CLOCK_Y + 26 - s, 100, "24-hour",
                preferences.clock_24h != 0u);
    draw_button(left + 108, TIME_CLOCK_Y + 26 - s, 100, "12-hour",
                preferences.clock_24h == 0u);
    mosdesk_format_time(time_text, now_hour, now_minute,
                        preferences.clock_24h != 0u);
    mosdesk_format_date(date_text, now_year, now_month, now_day,
                        preferences.date_format);
    line[0] = '\0';
    append(line, sizeof line, "Now ");
    append(line, sizeof line, time_text);
    append(line, sizeof line, ", ");
    append(line, sizeof line, date_text);
    draw_text(left + 224, TIME_CLOCK_Y + 36 - s, line, 0xFF667680u, false);

    draw_text(left, TIME_DATE_Y - s, "Date format", 0xFF34434Cu, true);
    for (uint32_t i = 0; i < MOSDESK_DATE_FORMAT_COUNT; i++) {
        mosdesk_format_date(date_text, now_year, now_month, now_day, i);
        draw_button(left + (int32_t)i * 94, TIME_DATE_Y + 26 - s, 88,
                    date_text, preferences.date_format == i);
    }

    draw_text(left, TIME_ZONE_Y - s, "Time zone", 0xFF34434Cu, true);
    draw_button(left, TIME_ZONE_Y + 26 - s, 30, "-", false);
    char offset[10];
    mosdesk_format_utc_offset(offset, preferences.utc_offset_minutes);
    draw_text(left + 44, TIME_ZONE_Y + 36 - s, offset, 0xFF34434Cu, false);
    draw_button(left + 124, TIME_ZONE_Y + 26 - s, 30, "+", false);
    draw_text(left + 170, TIME_ZONE_Y + 36 - s,
              "Scroll or click to change.", 0xFF667680u, false);

    draw_text(left, TIME_SYNC_Y - s, "Internet time", 0xFF34434Cu, true);
    draw_button(left, TIME_SYNC_Y + 26 - s, 100,
                preferences.time_sync_enabled ? "On" : "Off",
                preferences.time_sync_enabled != 0u);
    draw_text(left + 116, TIME_SYNC_Y + 36 - s,
              "Sets the clock from a time server.", 0xFF667680u, false);

    draw_text(left, TIME_URL_Y - s,
              "Server address (answers with Unix time in ms)",
              0xFF34434Cu, false);
    draw_url_field(left, TIME_URL_Y + 18 - s);
    draw_button(left + url_field_width() + 8, TIME_URL_Y + 20 - s, 70,
                "Default", false);

    line[0] = '\0';
    append(line, sizeof line, "Check every ");
    append_number(line, sizeof line, preferences.time_sync_interval);
    append(line, sizeof line, " seconds");
    draw_text(left, TIME_POLL_Y - s, line, 0xFF34434Cu, false);
    int32_t track_x = left + 6, track_y = TIME_POLL_Y + 28 - s;
    int32_t track_width = poll_track_width();
    int32_t marker = track_width *
        (int32_t)(preferences.time_sync_interval - MOSDESK_TIME_POLL_MIN) /
        (int32_t)(MOSDESK_TIME_POLL_MAX - MOSDESK_TIME_POLL_MIN);
    fill_round(track_x, track_y, track_width, 5, 2, 0xFFBCC6CDu);
    fill_round(track_x, track_y, marker, 5, 2, preferences.accent_color);
    fill_disc(track_x + marker, track_y + 2, 9, preferences.accent_color);
    fill_disc(track_x + marker, track_y + 2, 4, 0xFFFFFFFFu);

    syscall_timesync_t status;
    uint32_t status_color = 0xFF667680u;
    if (!mosdesk_timesync_status(&status)) {
        strcpy(line, "This kernel has no internet time support.");
        status_color = 0xFFB43A32u;
    } else if (!preferences.time_sync_enabled) {
        strcpy(line, "Internet time is off.");
    } else if (status.error[0]) {
        strcpy(line, "Last attempt failed: ");
        append(line, sizeof line, status.error);
        status_color = 0xFFB43A32u;
    } else if (status.synced) {
        strcpy(line, "Synced ");
        append_number(line, sizeof line, status.last_sync_age_ms / 1000u);
        append(line, sizeof line, " s ago.");
        status_color = 0xFF2E7D4Fu;
    } else {
        strcpy(line, "Waiting for the first answer...");
    }
    draw_text(left, TIME_STATUS_Y - s, line, status_color, false);
    draw_page_scrollbar();
}

static void save_time_settings(const mosdesk_settings_t* previous) {
    save_preferences(previous);
    /* mosWM passes this on too; doing it here makes it take effect now. */
    mosdesk_timesync_apply(&preferences);
    time_ui_generation++;
}

static void url_entry_end(void) {
    memset(&url_entry, 0, sizeof(url_entry));
    time_ui_generation++;
}

static void set_poll_interval(int32_t seconds) {
    if (seconds < (int32_t)MOSDESK_TIME_POLL_MIN)
        seconds = (int32_t)MOSDESK_TIME_POLL_MIN;
    if (seconds > (int32_t)MOSDESK_TIME_POLL_MAX)
        seconds = (int32_t)MOSDESK_TIME_POLL_MAX;
    if ((uint32_t)seconds == preferences.time_sync_interval) return;
    mosdesk_settings_t previous = preferences;
    preferences.time_sync_interval = (uint32_t)seconds;
    save_time_settings(&previous);
}

static void set_utc_offset(int32_t minutes) {
    if (minutes < MOSDESK_UTC_OFFSET_MIN || minutes > MOSDESK_UTC_OFFSET_MAX)
        return;
    mosdesk_settings_t previous = preferences;
    preferences.utc_offset_minutes = minutes;
    save_time_settings(&previous);
}

static void time_page_mouse(int32_t x, int32_t y, bool pressed) {
    if (x < (int32_t)NAV_WIDTH) {
        poll_dragging = false;
        return;
    }
    int32_t left = content_left();
    int32_t py = y + time_scroll;
    /* The interval slider follows a held button. */
    if (pressed && y >= CONTENT_TOP)
        poll_dragging = inside(x, py, left - 6, TIME_POLL_Y + 14,
                               poll_track_width() + 24, 30);
    if (poll_dragging) {
        int32_t relative = x - left - 6, track_width = poll_track_width();
        if (relative < 0) relative = 0;
        if (relative > track_width) relative = track_width;
        set_poll_interval((int32_t)MOSDESK_TIME_POLL_MIN +
            (relative * (int32_t)(MOSDESK_TIME_POLL_MAX - MOSDESK_TIME_POLL_MIN) +
             track_width / 2) / track_width);
        return;
    }
    if (!pressed || y < CONTENT_TOP) return;
    bool on_field = inside(x, py, left, TIME_URL_Y + 18, url_field_width(), 34);
    if (url_entry.active && !on_field)
        url_entry_end();        /* clicking elsewhere drops the unsaved edit */
    mosdesk_settings_t previous = preferences;
    if (inside(x, py, left, TIME_CLOCK_Y + 26, 208, TIME_BUTTON_H)) {
        preferences.clock_24h = x < left + 104 ? 1u : 0u;
    } else if (inside(x, py, left, TIME_DATE_Y + 26,
                      (int32_t)MOSDESK_DATE_FORMAT_COUNT * 94, TIME_BUTTON_H)) {
        uint32_t format = (uint32_t)((x - left) / 94);
        if (format >= MOSDESK_DATE_FORMAT_COUNT) return;
        preferences.date_format = format;
    } else if (inside(x, py, left, TIME_ZONE_Y + 26, 30, TIME_BUTTON_H)) {
        set_utc_offset(preferences.utc_offset_minutes - 30);
        return;
    } else if (inside(x, py, left + 124, TIME_ZONE_Y + 26, 30, TIME_BUTTON_H)) {
        set_utc_offset(preferences.utc_offset_minutes + 30);
        return;
    } else if (inside(x, py, left, TIME_SYNC_Y + 26, 100, TIME_BUTTON_H)) {
        preferences.time_sync_enabled = !preferences.time_sync_enabled;
    } else if (on_field) {
        if (!url_entry.active) {
            memset(&url_entry, 0, sizeof(url_entry));
            url_entry.active = true;
            while (preferences.time_sync_url[url_entry.length] &&
                   url_entry.length + 1u < sizeof(url_entry.text)) {
                url_entry.text[url_entry.length] =
                    preferences.time_sync_url[url_entry.length];
                url_entry.length++;
            }
            settings_message[0] = '\0';
            time_ui_generation++;
        }
        return;
    } else if (inside(x, py, left + url_field_width() + 8, TIME_URL_Y + 20,
                      70, TIME_BUTTON_H)) {
        static const char url[] = MOSDESK_TIME_DEFAULT_URL;
        memset(preferences.time_sync_url, 0, sizeof(preferences.time_sync_url));
        memcpy(preferences.time_sync_url, url, sizeof(url));
        url_entry_end();
    } else {
        return;
    }
    save_time_settings(&previous);
}

/* The wheel changes the time zone or the interval when it is over them.
 * Returns false when the page should scroll instead. */
static bool time_page_wheel(int32_t x, int32_t y, int32_t wheel) {
    int32_t py = y + time_scroll, left = content_left();
    int32_t step = wheel > 0 ? 1 : -1;
    if (y < CONTENT_TOP || x < left - 6) return false;
    if (inside(x, py, left - 6, TIME_ZONE_Y + 20, 170, 42)) {
        set_utc_offset(preferences.utc_offset_minutes + step * 30);
        return true;
    }
    if (inside(x, py, left - 6, TIME_POLL_Y + 14, poll_track_width() + 24, 30)) {
        set_poll_interval((int32_t)preferences.time_sync_interval + step * 5);
        return true;
    }
    return false;
}

static void time_page_key(const syscall_window_event_t* event) {
    if (!url_entry.active || !event->buttons) return;
    time_ui_generation++;
    if (event->key == 40u) {            /* Enter */
        if (strncmp(url_entry.text, "http://", 7) != 0 &&
            strncmp(url_entry.text, "https://", 8) != 0) {
            strcpy(settings_message, "Start the address with https://");
            return;
        }
        mosdesk_settings_t previous = preferences;
        memset(preferences.time_sync_url, 0, sizeof(preferences.time_sync_url));
        memcpy(preferences.time_sync_url, url_entry.text, url_entry.length);
        url_entry_end();
        save_time_settings(&previous);
        return;
    }
    if (event->key == 41u) {            /* Esc */
        url_entry_end();
        settings_message[0] = '\0';
        return;
    }
    if (event->key == 42u) {            /* Backspace */
        if (url_entry.length) url_entry.text[--url_entry.length] = '\0';
        settings_message[0] = '\0';
        return;
    }
    char character = (char)mos_syscall(SYS_USB,
        SYS_USB_KEY_TO_ASCII, event->key,
        mosdesk_usb_modifiers(event->mods));
    if (character < 33 || character > 126) return;
    if (url_entry.length + 1u >= sizeof(url_entry.text)) return;
    url_entry.text[url_entry.length++] = character;
    url_entry.text[url_entry.length] = '\0';
    settings_message[0] = '\0';
}

/* ------------------------------------------------------------ animations */
#define ANIM_OPEN_Y 60
#define ANIM_CLOSE_Y 134
#define ANIM_SPEED_Y 208
#define ANIM_UI_Y 282
#define ANIM_PREVIEW_Y 352
#define ANIM_BUTTON_W 88
#define ANIM_BUTTON_PITCH 94
#define PREVIEW_WIDTH 320u
#define PREVIEW_HEIGHT 190u

static const char* const open_names[] = {"None", "Fade in", "Blocks",
                                         "Matrix"};
static const char* const close_names[] = {"None", "Fade out", "Katana",
                                          "Matrix"};
static const char* const speed_names[] = {"Slow", "Normal", "Fast"};
static uint32_t preview_id;
static uint32_t* preview_pixels;
static uint64_t preview_open_at;
static uint64_t preview_close_at;
static uint64_t last_save_ms;

static int32_t animations_page_height(void) { return ANIM_PREVIEW_Y + 64; }

static void draw_animations_page(void) {
    int32_t left = content_left();
    int32_t s = animations_scroll;
    draw_text(left, ANIM_OPEN_Y - s, "Opening a window", 0xFF34434Cu, true);
    for (uint32_t i = 0; i < 4u; i++)
        draw_button(left + (int32_t)i * ANIM_BUTTON_PITCH,
                    ANIM_OPEN_Y + 26 - s, ANIM_BUTTON_W, open_names[i],
                    preferences.anim_open == i);
    draw_text(left, ANIM_CLOSE_Y - s, "Closing a window", 0xFF34434Cu, true);
    for (uint32_t i = 0; i < 4u; i++)
        draw_button(left + (int32_t)i * ANIM_BUTTON_PITCH,
                    ANIM_CLOSE_Y + 26 - s, ANIM_BUTTON_W, close_names[i],
                    preferences.anim_close == i);
    draw_text(left, ANIM_SPEED_Y - s, "Speed", 0xFF34434Cu, true);
    for (uint32_t i = 0; i < 3u; i++)
        draw_button(left + (int32_t)i * ANIM_BUTTON_PITCH,
                    ANIM_SPEED_Y + 26 - s, ANIM_BUTTON_W, speed_names[i],
                    preferences.anim_speed == i);
    draw_text(left, ANIM_UI_Y - s, "Interface animations", 0xFF34434Cu,
              true);
    draw_switch(left, ANIM_UI_Y + 28 - s, preferences.anim_interface != 0u);
    draw_text(left + 110, ANIM_UI_Y + 34 - s,
              "Buttons, switches, menus and hover.", 0xFF667680u, false);
    draw_button(left, ANIM_PREVIEW_Y - s, 120, preview_id ? "Playing..."
                                                          : "Preview",
                preview_id != 0u);
    draw_text(left + 134, ANIM_PREVIEW_Y + 10 - s,
              "Opens a test window, then closes it.", 0xFF667680u, false);
    draw_page_scrollbar();
}

/* The test window: the accent colour fading to dark, with a title. */
static void paint_preview(void) {
    settings_surface_t saved = surface;
    surface = (settings_surface_t){PREVIEW_WIDTH, PREVIEW_HEIGHT,
                                   preview_pixels};
    for (uint32_t y = 0; y < PREVIEW_HEIGHT; y++)
        for (uint32_t x = 0; x < PREVIEW_WIDTH; x++)
            preview_pixels[y * PREVIEW_WIDTH + x] = mix_rgb(
                preferences.accent_color, 0xFF1B2A36u,
                (x + y) * 200u / (PREVIEW_WIDTH + PREVIEW_HEIGHT));
    for (uint32_t i = 0; i < 5u; i++)
        fill_round(24 + (int32_t)i * 56, 112, 44, 44, 10,
                   mix_rgb(0xFFFFFFFFu, preferences.accent_color,
                           60u + i * 30u));
    draw_text(24, 32, "Animation preview", 0xFFFFFFFFu, true);
    draw_text(24, 62, "This window closes by itself.", 0xFFE4ECF2u, false);
    surface = saved;
}

static void preview_request(void) {
    if (preview_id || preview_open_at) return;
    /* mosWM reads the settings about twice a second: give a change made
     * just now time to arrive, so the preview shows it. */
    uint64_t now = ui_uptime();
    preview_open_at = last_save_ms + 700u > now ? last_save_ms + 700u : now;
}

static void preview_tick(void) {
    uint64_t now = ui_uptime();
    if (preview_open_at && now >= preview_open_at) {
        preview_open_at = 0;
        if (!preview_pixels)
            preview_pixels = malloc(PREVIEW_WIDTH * PREVIEW_HEIGHT * 4u);
        syscall_window_info_t info = {0};
        mos_window_get_info(window_id, &info);
        if (preview_pixels)
            preview_id = mos_window_create(0, (int32_t)info.x + 170,
                                           (int32_t)info.y + 90,
                                           PREVIEW_WIDTH, PREVIEW_HEIGHT,
                                           "Animation preview");
        if (!preview_id) {
            strcpy(settings_message, "Could not open the preview.");
        } else {
            paint_preview();
            mos_window_present(preview_id, preview_pixels,
                               PREVIEW_WIDTH * sizeof(uint32_t), 0, 0,
                               PREVIEW_WIDTH, PREVIEW_HEIGHT);
            /* Long enough to see the opening finish, even when slow. */
            preview_close_at = now + 2200u;
        }
        needs_redraw = true;
    }
    if (!preview_id) return;
    syscall_window_event_t event = {0};
    bool close = now >= preview_close_at;
    while (mos_window_next_event(preview_id, &event) == SYS_SUCCESS)
        if (event.type == SYSCALL_WINDOW_EVENT_CLOSE_REQUEST) close = true;
    if (close) {
        mos_window_close(preview_id);
        preview_id = 0;
        needs_redraw = true;
    }
}

static void animations_page_mouse(int32_t x, int32_t y, bool pressed) {
    if (!pressed || y < CONTENT_TOP || x < (int32_t)NAV_WIDTH) return;
    int32_t left = content_left();
    int32_t py = y + animations_scroll;
    mosdesk_settings_t previous = preferences;
    int32_t column = (x - left) / ANIM_BUTTON_PITCH;
    bool on_column = x >= left &&
        (x - left) % ANIM_BUTTON_PITCH < ANIM_BUTTON_W;
    if (on_column && column < 4 &&
        inside(x, py, left, ANIM_OPEN_Y + 26, 4 * ANIM_BUTTON_PITCH,
               TIME_BUTTON_H)) {
        preferences.anim_open = (uint32_t)column;
    } else if (on_column && column < 4 &&
               inside(x, py, left, ANIM_CLOSE_Y + 26, 4 * ANIM_BUTTON_PITCH,
                      TIME_BUTTON_H)) {
        preferences.anim_close = (uint32_t)column;
    } else if (on_column && column < 3 &&
               inside(x, py, left, ANIM_SPEED_Y + 26, 3 * ANIM_BUTTON_PITCH,
                      TIME_BUTTON_H)) {
        preferences.anim_speed = (uint32_t)column;
    } else if (inside(x, py, left - 6, ANIM_UI_Y + 22, 100, 36)) {
        preferences.anim_interface = !preferences.anim_interface;
    } else if (inside(x, py, left, ANIM_PREVIEW_Y, 120, TIME_BUTTON_H)) {
        preview_request();
        return;
    } else {
        return;
    }
    if (!memcmp(&previous, &preferences, sizeof(previous))) return;
    save_preferences(&previous);
    last_save_ms = ui_uptime();
}

#include "display_page.h"

static void handle_wheel(const syscall_window_event_t* event) {
    int32_t step = event->wheel < 0 ? 44 : -44;
    /* Over the pointer-speed slider the wheel moves the slider. */
    if (category == 1u && event->x >= (int32_t)NAV_WIDTH &&
        event->y >= 80 && event->y < 132) {
        mosdesk_settings_t previous = preferences;
        int32_t speed = (int32_t)preferences.mouse_speed +
                        (event->wheel > 0 ? 10 : -10);
        if (speed < 50) speed = 50;
        if (speed > 200) speed = 200;
        preferences.mouse_speed = (uint32_t)speed;
        save_preferences(&previous);
        return;
    }
    if (category == PAGE_DISPLAY && display_open) {
        display_list_wheel(event->wheel);
        return;
    }
    if (event->x < (int32_t)NAV_WIDTH) {
        nav_scroll += step;
        if (nav_scroll < 0) nav_scroll = 0;
        if (nav_scroll > nav_max_scroll()) nav_scroll = nav_max_scroll();
    } else if (category == PAGE_TIME) {
        if (!time_page_wheel(event->x, event->y, event->wheel))
            scroll_page_by(step);
    } else if (category == PAGE_APPEARANCE ||
               category == PAGE_ANIMATIONS || category == PAGE_DISPLAY) {
        scroll_page_by(step);
    }
}

static void handle_mouse(const syscall_window_event_t* event) {
    bool left_down = (event->buttons & SYSCALL_MOUSE_BTN_LEFT) != 0;
    bool pressed = left_down && !left_was_down;
    left_was_down = left_down;
    if (category == PAGE_DISPLAY &&
        display_list_mouse(event->x, event->y, pressed)) {
        nav_hover = UINT32_MAX;
        return;
    }
    nav_hover = nav_row_at(event->x, event->y);
    if (!left_down) {
        scroll_dragging = false;
        return;
    }
    mosdesk_settings_t previous = preferences;
    int32_t x = event->x;
    int32_t y = event->y;
    if (pressed) ui_press(x, y);
    if ((category == PAGE_APPEARANCE || category == PAGE_TIME ||
         category == PAGE_ANIMATIONS || category == PAGE_DISPLAY) &&
        page_scroll_drag(x, y, pressed))
        return;
    if (category == PAGE_TIME) {
        time_page_mouse(x, y, pressed);
        if (x >= (int32_t)NAV_WIDTH) return;
    }
    if (category == PAGE_DISPLAY) {
        display_page_mouse(x, y, pressed);
        if (x >= (int32_t)NAV_WIDTH) return;
    }
    if (category == PAGE_ANIMATIONS) {
        animations_page_mouse(x, y, pressed);
        if (x >= (int32_t)NAV_WIDTH) return;
    }
    /* Only the pointer-speed slider follows a held button; everything else
     * acts once per click. */
    if (!pressed && !(category == 1u && x >= (int32_t)NAV_WIDTH)) return;
    if (x < (int32_t)NAV_WIDTH) {
        uint32_t row = nav_row_at(x, y);
        if (row == UINT32_MAX) return;
        category = nav_order[row];
        password_editing = false;
        settings_message[0] = '\0';
        return;
    } else if (category == PAGE_APPEARANCE) {
        if (!appearance_page_click(x, y)) return;
    } else if (category == PAGE_ABOUT) {
        return;
    } else if (category == 1u && y >= 94 && y < 118) {
        int32_t track_x = (int32_t)NAV_WIDTH + 22;
        int32_t track_width = (int32_t)surface.width - track_x - 24;
        if (track_width < 1) return;
        int32_t relative = x - track_x;
        if (relative < 0) relative = 0;
        if (relative > track_width) relative = track_width;
        preferences.mouse_speed = 50u +
            (uint32_t)(relative * 150 / track_width);
    } else if (category == 2u && y >= 102 && y < 138) {
        int32_t index = (x - (int32_t)NAV_WIDTH - 22) / 37;
        if (index < 0 || index >= 4) return;
        preferences.cursor_fill = cursor_colors[index];
    } else if (category == 2u && y >= 188 && y < 222) {
        preferences.cursor_scale = x < (int32_t)NAV_WIDTH + 74 ? 1u : 2u;
    } else if (category == 2u && y >= 234 && y < 262) {
        if (x >= (int32_t)NAV_WIDTH + 22 &&
            x < (int32_t)NAV_WIDTH + 106)
            preferences.cursor_pack = MOSDESK_CURSOR_PACK_POSY;
        else if (x >= (int32_t)NAV_WIDTH + 116 &&
                 x < (int32_t)NAV_WIDTH + 200)
            preferences.cursor_pack = MOSDESK_CURSOR_PACK_CLASSIC;
        else
            return;
    } else if (category == 3u && !password_editing &&
               y >= 104 && y < 144 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        password_editing = true;
        password_entry_length = 0;
        memset(password_entry, 0, sizeof(password_entry));
        settings_message[0] = '\0';
        return;
    } else if (category == 3u && preferences.login_enabled &&
               !password_editing && y >= 149 && y < 189 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        preferences.login_enabled = 0u;
        memset(preferences.password_salt, 0,
               sizeof(preferences.password_salt));
        memset(preferences.password_hash, 0,
               sizeof(preferences.password_hash));
    } else if (category == 4u && y >= 104 && y < 144 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        preferences.click_once_open = !preferences.click_once_open;
    } else if (category == 4u && y >= 227 && y < 267 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        preferences.grid_enabled = !preferences.grid_enabled;
    } else if (category == PAGE_DEBUG && y >= 104 && y < 144 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        preferences.debug_fps = !preferences.debug_fps;
    } else if (category == PAGE_DEBUG && y >= 227 && y < 267 &&
               x >= (int32_t)NAV_WIDTH + 22 &&
               x < (int32_t)NAV_WIDTH + 182) {
        preferences.debug_profiler = !preferences.debug_profiler;
    } else {
        return;
    }
    save_preferences(&previous);
}

/* The pointer crosses the window far more often than it changes anything in
 * it. Reports whether this event did, so the window is redrawn (and the
 * compositor made to repaint the scene) only then. */
static bool mouse_changed_window(const syscall_window_event_t* event) {
    mosdesk_settings_t settings_before = preferences;
    char message_before[sizeof(settings_message)];
    memcpy(message_before, settings_message, sizeof(message_before));
    uint32_t hover_before = nav_hover, page_before = category;
    int32_t scroll_before = appearance_scroll, time_scroll_before = time_scroll;
    uint32_t time_ui_before = time_ui_generation;
    bool dragging_before = scroll_dragging, editing_before = password_editing;
    uint64_t press_before = press_ms;
    int32_t animations_before = animations_scroll;
    int32_t display_before = display_scroll;
    uint32_t display_ui_before = display_ui_generation;
    uint64_t preview_before = preview_open_at;
    handle_mouse(event);
    return hover_before != nav_hover || page_before != category ||
           press_before != press_ms || animations_before != animations_scroll ||
           preview_before != preview_open_at ||
           display_before != display_scroll ||
           display_ui_before != display_ui_generation ||
           scroll_before != appearance_scroll ||
           time_scroll_before != time_scroll ||
           time_ui_before != time_ui_generation ||
           dragging_before != scroll_dragging ||
           editing_before != password_editing ||
           memcmp(message_before, settings_message, sizeof(message_before)) ||
           memcmp(&settings_before, &preferences, sizeof(settings_before));
}

static void handle_key(const syscall_window_event_t* event) {
    if (category == PAGE_TIME) {
        time_page_key(event);
        return;
    }
    if (category == PAGE_DISPLAY) {
        display_page_key(event);
        return;
    }
    if (category != 3u || !password_editing || !event->buttons) return;
    if (event->key == 40u) {
        save_login_password();
        return;
    }
    if (event->key == 41u) {
        password_editing = false;
        password_entry_length = 0;
        memset(password_entry, 0, sizeof(password_entry));
        settings_message[0] = '\0';
        return;
    }
    if (event->key == 42u) {
        if (password_entry_length)
            password_entry[--password_entry_length] = '\0';
        settings_message[0] = '\0';
        return;
    }
    char character = (char)mos_syscall(SYS_USB,
        SYS_USB_KEY_TO_ASCII, event->key,
        mosdesk_usb_modifiers(event->mods));
    if (character >= 32 && character <= 126 &&
        password_entry_length < PASSWORD_MAX_LENGTH) {
        password_entry[password_entry_length++] = character;
        password_entry[password_entry_length] = '\0';
        settings_message[0] = '\0';
    }
}

static void close_requested(uint32_t id) {
    mos_window_close(id);
    free(surface.pixels);
    surface.pixels = NULL;
    mos_exit(0);
}

static void load_fonts(void) {
    /* Prefer smooth OpenType text (Inter); fall back to the bitmap font.
     * For outline fonts ttrend_draw_text() puts y at the top of capitals, so
     * the layout below is the same for both. */
    if (ttrend_font_load_path(&loaded_font,
            "0:/programs/mosdesk/fonts/Inter-Regular.otf", 12u) == 0) {
        small_font = loaded_font;
        small_font.tracking = 0u;
        if (ttrend_font_load_path(&loaded_large_font,
                "0:/programs/mosdesk/fonts/Inter-Medium.otf", 16u) == 0) {
            large_font = loaded_large_font;
        } else {
            large_font = loaded_font;
            large_font.pixel_size = 16u;
        }
        large_font.tracking = 0u;
    } else if (ttrend_font_load_path(&loaded_font,
            "0:/programs/mosdesk/fonts/default.font", 1u) == 0) {
        small_font = loaded_font;
        large_font = loaded_font;
        large_font.scale = 2u;
        large_font.pixel_size = 2u;
        large_font.tracking = 1u;
        large_font.bold = 1u;
    }
}

int main(int argc, char** argv) {
    preferences = mosdesk_settings_load();
    load_fonts();
    for (int i = 1; i < argc; i++)
        if (argv[i] && !strcmp(argv[i], "wallpaper")) {
            /* The gallery is the second section of Appearance; draw_window()
             * clamps this once the surface exists. */
            category = PAGE_APPEARANCE;
            appearance_scroll = wallpaper_themes_y() - 45 - CONTENT_TOP;
        } else if (argv[i] && !strcmp(argv[i], "time")) {
            /* Right-clicking the panel clock opens this page. */
            category = PAGE_TIME;
        } else if (argv[i] && !strcmp(argv[i], "display")) {
            /* Right-clicking the desktop offers this page. */
            category = PAGE_DISPLAY;
        }
    display_refresh();

    window_id = mos_window_create(0, 72, 56, SETTINGS_WIDTH, SETTINGS_HEIGHT,
                                  "Settings");
    if (!window_id || !resize_surface(SETTINGS_WIDTH, SETTINGS_HEIGHT)) {
        if (window_id) mos_window_close(window_id);
        return 1;
    }
    mos_window_set_resizable(window_id, true);

    uint64_t next_look = 0;
    for (;;) {
        syscall_window_event_t event = {0};
        while (mos_window_next_event(window_id, &event) == SYS_SUCCESS) {
            if (event.type == SYSCALL_WINDOW_EVENT_CLOSE_REQUEST) {
                close_requested(window_id);
                return 0;
            }
            if (event.type == SYSCALL_WINDOW_EVENT_RESIZED &&
                event.width && event.height)
                resize_surface((uint32_t)event.width,
                               (uint32_t)event.height);
            if (event.type == SYSCALL_WINDOW_EVENT_MOUSE) {
                if (mouse_changed_window(&event)) needs_redraw = true;
                continue;
            }
            if (event.type == SYSCALL_WINDOW_EVENT_MOUSE_WHEEL)
                handle_wheel(&event);
            if (event.type == SYSCALL_WINDOW_EVENT_KEY) handle_key(&event);
            needs_redraw = true;
        }
        syscall_window_info_t info = {0};
        if (mos_window_get_info(window_id, &info) != SYS_SUCCESS) {
            free(surface.pixels);
            return 1;
        }
        if (surface.width != info.width || surface.height != info.height) {
            resize_surface(info.width, info.height);
            needs_redraw = true;
        }
        /* The clock and the internet time status change while the Time
         * page is open. */
        uint64_t now = ui_uptime();
        if (now >= next_look) {
            next_look = now + (category == PAGE_DISPLAY ? 400u : 1000u);
            if (category == PAGE_TIME) needs_redraw = true;
            if (category == PAGE_DISPLAY && display_refresh())
                needs_redraw = true;
        }
        /* Drawing and presenting only when something changed keeps the
         * compositor from recompositing this window every frame. */
        preview_tick();
        /* Keep drawing while a control is still moving. */
        if (ui_animating) needs_redraw = true;
        if (needs_redraw) {
            needs_redraw = false;
            draw_window();
            ui_was_animating = ui_animating;
            mos_window_present(window_id, surface.pixels,
                surface.width * sizeof(uint32_t), 0, 0,
                surface.width, surface.height);
            mos_sleep(16);
            continue;
        }
        /* Nothing moves: sleep until something happens in one of the
         * windows, or until the page shown has to look again. */
        mos_window_wait_event(0, preview_id || preview_open_at ? 50u
            : category == PAGE_DISPLAY ? 400u
            : category == PAGE_TIME ? 1000u : 60000u);
    }
}
