#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "graphics.h"
#include "display.h"
#include "string.h"
#include "window.h"
#include "clipboard.h"
#include "file_icons.h"
#include "wm_text.h"
#include "wm_panel_icons.h"
#include "wm_taskbar.h"
#include "wm_screens.h"
#include "net.h"

/* SYS_POWER, as in the kernel's x86_64/syscall.h (an older SDK copy may
 * not have it). */
#ifndef SYS_POWER
#define SYS_POWER 44
#define SYS_POWER_SHUTDOWN 1u
#define SYS_POWER_REBOOT   2u
#endif
#if defined(__has_include)
#if __has_include("mosmedia.h")
#include "mosmedia.h"       /* .img wallpapers */
#define MOSWM_HAS_MEDIA 1
#endif
#endif
#define MOSDESK_SYSCALL mos_syscall3
#include "../mosdesk/settings.h"
#include "../mosdesk/password_hash.h"
#include "../mosdesk/input.h"

#ifndef SYSCALL_WINDOW_ICON_PIXELS
#define SYSCALL_WINDOW_ICON_SIZE 32u
#define SYSCALL_WINDOW_ICON_PIXELS \
    (SYSCALL_WINDOW_ICON_SIZE * SYSCALL_WINDOW_ICON_SIZE)
static uint64_t mos_window_get_icon(uint32_t id, uint32_t* pixels) {
    (void)id;
    (void)pixels;
    return (uint64_t)-4;
}
#endif

#ifndef SYS_EXEC
#define SYS_EXEC 33u
#endif

/* The text editor shipped with MOSdesk (mosdesk/apps/edit.c). */
#define MOSDESK_EDITOR_PATH "0:/programs/mos_edit.run"
#define MOSDESK_PLAYER_PATH "0:/programs/mos_player.run"
#define MOSDESK_VIDEO_PATH "0:/programs/mos_video.run"
#define MOSDESK_PHOTOS_PATH "0:/programs/mos_photos.run"
#define MOSDESK_ARCHIVES_PATH "0:/programs/mos_archives.run"
#define MOSDESK_CODE_PATH "0:/programs/mos_code.run"
#define MOSDESK_TASKS_PATH "0:/programs/mos_tasks.run"
#define MOSDESK_TERMINAL_PATH "0:/programs/mos_terminal.run"

#define SYS_HEAP_ALLOC 1u
#define SYS_HEAP_FREE 2u
#define MAX_WINDOWS SYSCALL_WINDOW_MAX_WINDOWS
#define TASKBAR_HEIGHT 48u
#define TITLE_HEIGHT 28u
#define CORNER_RADIUS 9u
#define SNAP_DISTANCE 24
#define CURSOR_MAX_SIZE 32u
#define DRAG_NONE 0u
#define DRAG_MOVE 1u
#define DRAG_RESIZE 2u
#define CURSOR_MAX_FRAMES 80u
#define CURSOR_MAX_FILE_SIZE (8u * 1024u * 1024u)
#define MAX_DESKTOP_APPS 32u
#define MAX_DESKTOP_FILES 32u
#define DESKTOP_APP_PATH_SIZE 192u
#define DESKTOP_APP_NAME_SIZE 48u
#define DESKTOP_DIR_ENTRIES 1024u     /* the most a folder holds */
#define BROWSER_MAX_ENTRIES 512u
#define BROWSER_PATH_SIZE 192u
#define BROWSER_ROW_HEIGHT 28u
#define DESKTOP_ICON_SIZE SYSCALL_WINDOW_ICON_SIZE
#define DESKTOP_ICON_PIXELS SYSCALL_WINDOW_ICON_PIXELS
#define RUN_ICON_MAX_SIZE (1024u * 1024u)
#define WALLPAPER_MAX_FILE_SIZE (20u * 1024u * 1024u)
#define WALLPAPER_MAX_PIXELS (1600u * 1600u)
#define MODE_NORMAL 0u
#define MODE_MAXIMIZED 1u
#define MODE_FULLSCREEN 2u
#define MODE_MINIMIZED 3u
#define AUTH_NONE 0u
#define AUTH_FIRST_CHOICE 1u
#define AUTH_FIRST_PASSWORD 2u
#define AUTH_LOGIN 3u
#define AUTH_USERNAME 4u
#define AUTH_PASSWORD_MAX 63u
#define BROWSER_HEADER_HEIGHT 50u
#define BROWSER_FOOTER_HEIGHT 26u
#define BROWSER_TOOL_COUNT 5u
#define CURSOR_PATCH_SIZE (CURSOR_MAX_SIZE * 2u)
#define SETTINGS_PROGRAM "0:/programs/mosdesk/mosdesk.run"
#define MENU_MAX_ITEMS (MAX_WINDOWS > 14u ? MAX_WINDOWS : 14u)
#define MENU_WIDTH 204
#define MENU_ITEM_HEIGHT 30
#define SHORTCUT_EXTENSION ".lnk"
#define FILE_TREE_MAX_DEPTH 6u
#define FILE_COPY_CHUNK (64u * 1024u)
/* Frames are paced at 60 per second, the refresh rate of nearly every
 * display: 16 2/3 ms, kept in thirds of a millisecond. A whole 16 ms
 * (62.5 Hz) drifted against a 60 Hz screen and showed a frame twice or
 * skipped one every 0.4 s - a visible hitch in anything moving. */
#define FRAME_INTERVAL_THIRDS 50u
#define DAMAGE_MAX_RECTS 8u
#define WINDOW_SHADOW_MARGIN 10

#ifndef SYSCALL_CURSOR_COUNT
/* This SDK does not expose per-window cursor state; keep the shell cursor local. */
#define SYSCALL_CURSOR_COUNT 14u
#define SYSCALL_CURSOR_ARROW 0u
#define SYSCALL_CURSOR_MOVE 7u
#define SYSCALL_CURSOR_HAND 4u
#define SYSCALL_CURSOR_RESIZE_NWSE 11u
#define SYSCALL_CURSOR_PACK_PATH_SIZE 128u
typedef struct {
    uint32_t status;
    char pack[SYSCALL_CURSOR_PACK_PATH_SIZE];
} moswm_cursor_state_t;
#else
typedef syscall_cursor_state_t moswm_cursor_state_t;
#endif

typedef struct {
    uint32_t id;
    uint32_t frame_version;
    uint32_t width;
    uint32_t height;
    uint32_t* pixels;
    uint32_t last_mode;
    uint32_t saved_x;
    uint32_t saved_y;
    uint32_t saved_width;
    uint32_t saved_height;
    bool icon_checked;
    bool has_icon;
    bool announced;
    uint32_t read_failures;         /* refresh_frame() in a row */
    /* Where, and with which frame, the window was last drawn in the scene. */
    int32_t drawn_x;
    int32_t drawn_y;
    uint32_t drawn_width;
    uint32_t drawn_height;
    uint32_t drawn_version;
    /* No translucent pixels in the current frame: it can be copied in. */
    bool opaque;
    /* Shared frames (SYS_WINDOW_MAP_FRAME): the window's two buffers mapped
     * read-only; `view` is the one last presented and is composited from
     * directly, with no private copy (then `pixels` is NULL). */
    const uint32_t* view;
    uint8_t* map_base;
    size_t map_len;
    uint32_t map_stride;
    uint32_t map_generation;
    /* Changed since the window was last drawn (window coordinates), from
     * the kernel's damage rectangle; valid only while `damage_w` > 0. */
    uint32_t damage_x, damage_y, damage_w, damage_h;
    /* The window was shown in the last repaint, at the size it has now. */
    bool drawn_shown;
    uint32_t icon_sum;
    uint32_t program_icon;          /* PROGRAM_ICON_*: used without its own */
    uint32_t icon_pixels[SYSCALL_WINDOW_ICON_PIXELS];
    /* The window as last listed, kept so it can still be drawn (as a
     * closing "ghost") after its program has gone. */
    syscall_window_info_t last_info;
    bool last_focused;
    /* An opening or restoring animation (ANIM_KIND_*), 0 for none. */
    uint32_t anim_kind;
    uint32_t anim_effect;
    uint64_t anim_start;
    uint32_t anim_duration;
} cached_window_t;

/* What to composite for a window: the shared front buffer, or the copy
 * of its frame. */
#define ENTRY_PIXELS(e) ((e)->view ? (e)->view : (e)->pixels)

typedef struct {
    char path[DESKTOP_APP_PATH_SIZE];
    char name[DESKTOP_APP_NAME_SIZE];
    bool has_icon;
    uint32_t icon_pixels[DESKTOP_ICON_PIXELS];
} desktop_app_t;

/* A file or folder inside the user's Desktop folder. A shortcut (a .lnk
 * file holding the path of what it opens) shows its target's icon. */
typedef struct {
    char path[DESKTOP_APP_PATH_SIZE];
    char name[DESKTOP_APP_NAME_SIZE];
    char label[DESKTOP_APP_NAME_SIZE];
    char target[DESKTOP_APP_PATH_SIZE];
    uint32_t type;
    uint32_t target_type;
    bool has_icon;
    uint32_t icon_pixels[DESKTOP_ICON_PIXELS];
} desktop_file_t;

typedef enum {
    CLICK_ACTION_NONE,
    CLICK_ACTION_HOME,
    CLICK_ACTION_SYSTEM,
    CLICK_ACTION_APPLICATION,
    CLICK_ACTION_BROWSER_ENTRY,
    CLICK_ACTION_DESKTOP_FILE
} click_action_t;

typedef enum {
    MENU_ACTION_NONE,
    MENU_ACTION_OPEN,
    MENU_ACTION_SHOW_IN_FILES,
    MENU_ACTION_SET_WALLPAPER,
    MENU_ACTION_COPY,
    MENU_ACTION_PASTE,
    MENU_ACTION_RENAME,
    MENU_ACTION_DELETE,
    MENU_ACTION_NEW_FOLDER,
    MENU_ACTION_REFRESH,
    MENU_ACTION_FILES,
    MENU_ACTION_WALLPAPERS,
    MENU_ACTION_SETTINGS,
    MENU_ACTION_DISPLAY_SETTINGS,
    MENU_ACTION_TIME_SETTINGS,
    MENU_ACTION_ADD_TO_DESKTOP,
    MENU_ACTION_COPY_TO,
    MENU_ACTION_MOVE_TO,
    MENU_ACTION_SHUTDOWN,
    MENU_ACTION_RESTART,
    MENU_ACTION_CUT,
    MENU_ACTION_OPEN_CODE,
    MENU_ACTION_COMPRESS,
    MENU_ACTION_TERMINAL_HERE,
    MENU_ACTION_TOGGLE_HIDDEN,
    MENU_ACTION_WINDOW,          /* and up: a window behind the panel's "+N" */
    MENU_ACTION_WINDOW_LAST = MENU_ACTION_WINDOW + MAX_WINDOWS
} menu_action_t;

typedef struct {
    menu_action_t action;
    const char* label;
    moswm_file_icon_t icon;
    bool separator_before;
    bool enabled;
} menu_item_t;

typedef enum {
    DIALOG_NONE,
    DIALOG_RENAME,
    DIALOG_NEW_FOLDER,
    DIALOG_DELETE,
    DIALOG_PICK_FOLDER,
    DIALOG_DISPLAY
} dialog_kind_t;

typedef struct {
    bool valid;
    uint32_t width;
    uint32_t height;
    uint32_t hotspot_x;
    uint32_t hotspot_y;
    uint32_t pixels[CURSOR_MAX_SIZE * CURSOR_MAX_SIZE];
} cached_cursor_t;

static syscall_graphics_info_t display;     /* the desktop: all screens */
static uint32_t* canvas;
/* While render() repaints just the damaged part of the scene, everything
 * that draws into the canvas is confined to this rectangle. All zero (the
 * usual state) means no clipping. */
static rect_t clip;

/* The main screen (wm_screens.h) and the taskbar on it. */
static int32_t desk_width(void) { return desk.right - desk.left; }
static int32_t desk_height(void) { return desk.bottom - desk.top; }
static int32_t panel_top(void) {
    return desk.bottom - (int32_t)TASKBAR_HEIGHT;
}
static bool on_panel(int32_t x, int32_t y) {
    return rect_has(&desk, x, y) && y >= panel_top();
}
/* The part of a screen that windows may fill. */
static rect_t work_area(const screen_t* screen) {
    rect_t area = screen->area;
    if (screen == &screens[0]) area.bottom = panel_top();
    return area;
}
static cached_window_t cache[MAX_WINDOWS];
static desktop_app_t desktop_apps[MAX_DESKTOP_APPS];
static uint32_t desktop_app_count;
static desktop_file_t desktop_files[MAX_DESKTOP_FILES];
static uint32_t desktop_file_count;
static uint64_t desktop_files_signature;
/* 0:/users/<username> and its Desktop folder; the home is 0:/users and the
 * Desktop folder empty until a username has been chosen. */
static char user_home[BROWSER_PATH_SIZE] = MOSDESK_USERS_PATH;
static char user_desktop[BROWSER_PATH_SIZE];
static syscall_dirent_t browser_entries[BROWSER_MAX_ENTRIES];
static uint32_t browser_entry_count;
static uint32_t browser_selected = UINT32_MAX;
static uint32_t browser_scroll;
static uint32_t browser_window_id;
static uint32_t* browser_pixels;
static uint32_t browser_width;
static uint32_t browser_height;
static char browser_path[BROWSER_PATH_SIZE];
static char browser_message[64];
static click_action_t pending_click_action;
static char pending_click_path[BROWSER_PATH_SIZE];
static int32_t pending_click_x;
static int32_t pending_click_y;
static click_action_t last_click_action;
static char last_click_path[BROWSER_PATH_SIZE];
static uint32_t last_click_time;
static bool last_click_valid;
static int32_t cursor_x;
static int32_t cursor_y;
static int32_t mouse_remainder_x;
static int32_t mouse_remainder_y;
static uint32_t focused_id;
#define FOCUS_HISTORY MAX_WINDOWS
static uint32_t focus_history[FOCUS_HISTORY];   /* window ids, newest first */
/* Key repeat: the kernel sends one KEY_DOWN per press, so mosWM repeats a
 * held key for the focused window itself (the first repeat after
 * KEY_REPEAT_DELAY_MS, then one every KEY_REPEAT_RATE_MS). Repeated
 * events are ordinary key-downs with reserved[0] set to 1, so programs
 * that only want presses can skip them (SYSCALL_WINDOW_KEY_IS_REPEAT). */
#define KEY_REPEAT_DELAY_MS 420u
#define KEY_REPEAT_RATE_MS 33u
#define REPEAT_DIALOG UINT32_MAX
static uint8_t repeat_key;
static uint8_t repeat_mods;
static uint32_t repeat_window;
static uint64_t repeat_next_ms;
static uint32_t cursor_pixels[CURSOR_MAX_SIZE * CURSOR_MAX_SIZE];
static uint32_t* cursor_animation_pixels;
static uint32_t cursor_animation_frame_count;
static uint32_t cursor_animation_frame_delay_ms;
static uint64_t cursor_animation_elapsed_ms;
static uint32_t cursor_width;
static uint32_t cursor_height;
static uint32_t cursor_hotspot_x;
static uint32_t cursor_hotspot_y;
static uint32_t cached_cursor_status = UINT32_MAX;
static char cached_cursor_pack[SYSCALL_CURSOR_PACK_PATH_SIZE];
static uint32_t cursor_fill_color = 0xFFFFFFFFu;
static uint32_t cursor_scale = 1u;
static uint32_t cursor_pack = MOSDESK_CURSOR_PACK_POSY;
static uint32_t mouse_speed = 100u;
static uint32_t accent_color = 0xFF3DAEE9u;
/* MOSDESK_UI_STYLE_MODERN, or MOSDESK_UI_STYLE_AERO for the glass look. */
static uint32_t ui_style;
static uint32_t window_background;     /* MOSDESK_WINDOW_BG_* */
static bool liquid_style(void) { return ui_style == MOSDESK_UI_STYLE_LIQUID; }
static uint32_t wallpaper_style;
static uint32_t wallpaper_mode;
static uint32_t wallpaper_rotation;
static uint32_t painted_wallpaper_style = UINT32_MAX;
static uint32_t auth_state;
static mosdesk_settings_t desktop_settings;
static char auth_password[AUTH_PASSWORD_MAX + 1u];
static uint32_t auth_password_length;
static char auth_message[64];
static char auth_username[MOSDESK_USERNAME_SIZE];
static uint32_t auth_username_length;
static uint32_t dragging_id;
static uint32_t drag_mode;
static uint32_t drag_edges;     /* RESIZE_EDGE_* being dragged */
static uint32_t drag_start_x;
static uint32_t drag_start_y;
static uint32_t drag_start_width;
static uint32_t drag_start_height;
static uint32_t drag_start_window_x;
static uint32_t drag_start_window_y;
static uint32_t desktop_icon_drag_index = UINT32_MAX;
static int32_t desktop_icon_drag_start_x;
static int32_t desktop_icon_drag_start_y;
static int32_t desktop_icon_drag_origin_x;
static int32_t desktop_icon_drag_origin_y;
static uint32_t desktop_icon_saved_x;
static uint32_t desktop_icon_saved_y;
static bool desktop_icon_drag_moved;
static uint8_t previous_buttons;
static bool start_menu_open;
static char status_message[64];
static bool screen_owned;
static uint32_t settings_poll_frames;
static uint32_t icon_poll_frames;
static uint32_t* wallpaper_source;
static uint32_t wallpaper_source_width;
static uint32_t wallpaper_source_height;

/* Compositor caches: the desktop (wallpaper + icons) and the finished scene
 * are only repainted when something they show changes; the pointer is drawn
 * as a small patch on top, so moving the mouse costs almost nothing. */
static uint32_t* desktop_layer;
static uint64_t desktop_layer_signature;
static uint32_t wallpaper_generation;
static uint32_t desktop_apps_generation;
static uint64_t scene_signature;
static bool scene_valid;
static uint32_t cursor_patch[CURSOR_PATCH_SIZE * CURSOR_PATCH_SIZE];
#ifndef SYSCALL_WINDOW_POINTER_LOCK         /* built against an older SDK */
#define SYSCALL_WINDOW_POINTER_LOCK (1u << 6)
#define SYSCALL_WINDOW_EVENT_MOUSE_RELATIVE (SYSCALL_WINDOW_EVENT_MOUSE_WHEEL + 1)
#endif
#ifndef SYSCALL_WINDOW_HIDE_CURSOR
#define SYSCALL_WINDOW_HIDE_CURSOR (1u << 7)
#endif
static bool cursor_drawn;
/* The cursor is over the content of the focused window, which has
 * SYSCALL_WINDOW_HIDE_CURSOR (it draws its own). Set for every frame. */
static bool cursor_hidden;
/* Pointer lock: the focused window has SYSCALL_WINDOW_POINTER_LOCK (a
 * game). The cursor is hidden and stays where it is; the window gets the
 * mouse's own movement as SYSCALL_WINDOW_EVENT_MOUSE_RELATIVE. It ends
 * when the window drops the flag, loses focus, or a menu or dialog of
 * mosWM's opens. */
static bool pointer_locked;
static int32_t lock_dx, lock_dy;    /* movement not delivered yet (queue full) */
static int32_t cursor_drawn_x;
static int32_t cursor_drawn_y;
static int32_t cursor_drawn_width;
static int32_t cursor_drawn_height;
static uint64_t cursor_drawn_signature;
static cached_cursor_t cursor_cache[SYSCALL_CURSOR_COUNT];
static char cursor_cache_pack[SYSCALL_CURSOR_PACK_PATH_SIZE];
static uint32_t hover_desktop_icon = UINT32_MAX;
static uint32_t hover_taskbar = UINT32_MAX;
static uint32_t hover_start_row = UINT32_MAX;

/* ------------------------------------------------------------- animation
 * Time for every animation comes from SYS_UPTIME, read once a frame. */
#define ANIM_KIND_OPEN 1u
#define ANIM_KIND_CLOSE 2u
#define ANIM_KIND_MINIMIZE 3u
#define ANIM_KIND_RESTORE 4u
/* Progress and easing are fixed point: 0..ANIM_ONE. */
#define ANIM_ONE 1024
static uint64_t anim_now;

static bool interface_animations(void) {
    return desktop_settings.anim_interface != 0u;
}

/* `base_ms` at the normal speed, scaled for Settings > Animations > Speed. */
static uint32_t anim_duration(uint32_t base_ms) {
    if (desktop_settings.anim_speed == MOSDESK_ANIM_SPEED_SLOW)
        return base_ms * 8u / 5u;
    if (desktop_settings.anim_speed == MOSDESK_ANIM_SPEED_FAST)
        return base_ms * 3u / 5u;
    return base_ms;
}

/* 0..ANIM_ONE through an animation that started at `start`. */
static int32_t anim_progress(uint64_t start, uint32_t duration) {
    if (!duration || anim_now <= start) return anim_now > start ? ANIM_ONE : 0;
    uint64_t elapsed = anim_now - start;
    if (elapsed >= duration) return ANIM_ONE;
    return (int32_t)(elapsed * ANIM_ONE / duration);
}

static int32_t ease_out(int32_t t) {          /* cubic */
    int64_t u = ANIM_ONE - t;
    return ANIM_ONE - (int32_t)(u * u * u / ((int64_t)ANIM_ONE * ANIM_ONE));
}

static int32_t ease_in(int32_t t) {           /* quadratic */
    return (int32_t)((int64_t)t * t / ANIM_ONE);
}

static int32_t ease_in_out(int32_t t) {       /* smoothstep */
    int64_t v = (int64_t)t * t * (3 * ANIM_ONE - 2 * t);
    return (int32_t)(v / ((int64_t)ANIM_ONE * ANIM_ONE));
}

/* `t` mapped from [from, to] to [0, ANIM_ONE], clamped. */
static int32_t anim_span(int32_t t, int32_t from, int32_t to) {
    if (t <= from) return 0;
    if (t >= to) return ANIM_ONE;
    return (int32_t)((int64_t)(t - from) * ANIM_ONE / (to - from));
}

/* Hover highlights fade in and out instead of switching. Each frame
 * update_hover() names what is under the pointer (hover_track) and
 * hover_tick() moves every highlight towards its target; the drawing code
 * asks hover_amount() how lit something is (0-255). */
#define HOVER_SLOTS 12u
#define HOVER_FADE_IN_MS 90u
#define HOVER_FADE_OUT_MS 220u
#define HOVER_KEY_TASKBAR (1ull << 60)
#define HOVER_KEY_START_ROW (2ull << 60)
#define HOVER_KEY_CAPTION (3ull << 60)
#define HOVER_KEY_MENU (4ull << 60)
typedef struct {
    uint64_t key;               /* 0: free */
    uint32_t level;             /* 0..ANIM_ONE */
    bool target;
    bool seen;                  /* named by hover_track this frame */
    rect_t area;                /* what to repaint while it changes */
} hover_slot_t;

static hover_slot_t hover_slots[HOVER_SLOTS];
static uint64_t hover_tick_ms;

static void hover_track(uint64_t key, rect_t area) {
    hover_slot_t* free_slot = NULL;
    hover_slot_t* dimmest = NULL;
    for (uint32_t i = 0; i < HOVER_SLOTS; i++) {
        hover_slot_t* slot = &hover_slots[i];
        if (slot->key == key) {
            slot->seen = true;
            slot->area = area;
            return;
        }
        if (!slot->key && !free_slot) free_slot = slot;
        if (slot->key && !slot->target &&
            (!dimmest || slot->level < dimmest->level))
            dimmest = slot;
    }
    hover_slot_t* slot = free_slot ? free_slot : dimmest;
    if (!slot) return;
    *slot = (hover_slot_t){.key = key, .seen = true, .area = area};
}

/* Keys carry where the item is, so an item that moves (a menu opened
 * elsewhere, a scrolled list, a dragged window) starts a fresh highlight
 * instead of carrying a fading one to a place that is not repainted. */
static uint64_t caption_hover_key(const syscall_window_info_t* info,
                                  uint32_t button) {
    return HOVER_KEY_CAPTION | ((uint64_t)(info->id & 0x3FFFFFFu) << 34) |
           ((uint64_t)((uint32_t)info->x & 0xFFFFu) << 18) |
           ((uint64_t)((uint32_t)info->y & 0xFFFFu) << 2) | button;
}

static uint64_t positioned_hover_key(uint64_t kind, int32_t x, int32_t y,
                                     uint32_t index) {
    return kind | ((uint64_t)((uint32_t)x & 0xFFFFFu) << 36) |
           ((uint64_t)((uint32_t)y & 0xFFFFFu) << 16) | (index & 0xFFFFu);
}

static uint32_t hover_amount(uint64_t key) {
    for (uint32_t i = 0; i < HOVER_SLOTS; i++)
        if (hover_slots[i].key == key)
            return (uint32_t)(hover_slots[i].level * 255u / ANIM_ONE);
    return 0u;
}

/* Scales the alpha of `color` by a hover amount. */
static uint32_t hover_alpha(uint32_t color, uint32_t amount) {
    return (((color >> 24) * amount / 255u) << 24) | (color & 0x00FFFFFFu);
}

/* Blends two colours, alpha included (amount 0-255). */
static uint32_t hover_mix(uint32_t from, uint32_t to, uint32_t amount) {
    uint32_t result = 0;
    for (uint32_t shift = 0; shift < 32u; shift += 8u) {
        uint32_t a = (from >> shift) & 255u, b = (to >> shift) & 255u;
        result |= ((a * (255u - amount) + b * amount) / 255u) << shift;
    }
    return result;
}

static void start_open_animation(cached_window_t* entry);
static bool start_close_animation(cached_window_t* entry);
static void start_minimize_animation(const syscall_window_info_t* info,
                                     cached_window_t* entry);
static void start_restore_animation(cached_window_t* entry);
#define POPUP_START 0u
#define POPUP_SOUND 1u
#define POPUP_NET 2u
#define POPUP_CONTEXT 3u
#define POPUP_COUNT 4u
static void popup_layer_begin(uint32_t popup);
static void popup_layer_end(uint32_t popup);

/* Debug overlay (Settings > Debug): a frame-rate meter and a per-stage
 * stopwatch for the main loop. Nothing is counted or timed while both are
 * off, and the figures on screen change once a second, so showing them costs
 * one scene repaint a second. */
typedef enum {
    PROFILE_SETTINGS,
    PROFILE_FILES,
    PROFILE_WINDOWS,
    PROFILE_INPUT,
    PROFILE_POINTER,
    PROFILE_DESKTOP,
    PROFILE_WINDOW_DRAW,
    PROFILE_PANEL,
    PROFILE_PRESENT,
    PROFILE_SLEEP,
    PROFILE_STAGES
} profile_stage_t;

typedef struct {
    bool valid;
    uint32_t fps_tenths;
    uint32_t frame_us;
    uint32_t pointer_per_second;
    uint32_t mouse_per_second;
    uint32_t repaints_per_second;
    uint32_t partial_per_second;
    uint32_t average_us[PROFILE_STAGES];
    uint32_t peak_us[PROFILE_STAGES];
} debug_report_t;

static bool debug_fps;
static bool debug_profiler;
static bool debug_window_open;
static uint64_t debug_window_start_ms;
static uint64_t debug_window_start_ticks;
static uint64_t debug_lap_ticks;
static uint64_t debug_stage_ticks[PROFILE_STAGES];
static uint64_t debug_stage_peak[PROFILE_STAGES];
static uint32_t debug_frames;
static uint32_t debug_pointer_draws;
static uint32_t debug_mouse_events;
static uint32_t debug_repaints;
static uint32_t debug_partial_repaints;
static debug_report_t debug_report;
static uint32_t debug_generation;

/* Right-click menu, the small dialogs it opens, and the file clipboard. */
static menu_item_t menu_items[MENU_MAX_ITEMS];
static uint32_t menu_item_count;
static bool menu_open;
static int32_t menu_x;
static int32_t menu_y;
static uint32_t menu_hover = UINT32_MAX;
static click_action_t menu_target;
static char menu_path[BROWSER_PATH_SIZE];
static dialog_kind_t dialog_kind;
static char dialog_path[BROWSER_PATH_SIZE];
static char dialog_text[SYSCALL_DIRENT_NAME_SIZE];
static uint32_t dialog_length;
static char dialog_error[56];
static char clipboard_path[BROWSER_PATH_SIZE];
static uint32_t browser_generation;
static uint32_t browser_hover = UINT32_MAX;
static uint32_t browser_tool_hover = UINT32_MAX;
static uint64_t browser_drawn_signature;
static bool browser_message_is_error;

static uint8_t* wm_read_file(const char* path, size_t max_size, size_t* size);
static void paint_wallpaper(uint32_t* target);
static void load_wallpaper_image(const char* path);
static void log_message(const char* message);
static void browser_close(void);
static void browser_open(const char* path);
static void browser_render(void);
static void browser_key(uint8_t key, uint8_t mods);
static void browser_mouse_down(int32_t x, int32_t y,
                               const syscall_window_info_t* info);
static void activate_pending_click(uint32_t time_ms);
static void focus_window(syscall_window_info_t* info);
static cached_window_t* cache_for(uint32_t id);
static bool set_window_mode(const syscall_window_info_t* info,
                            cached_window_t* entry, uint32_t mode);
static void post_simple_event(uint32_t id, uint32_t type);
static void fill_rounded_rect(int32_t x, int32_t y, int32_t width,
                              int32_t height, uint32_t radius,
                              uint32_t color);
static void fill_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                      uint32_t color);
static void reload_desktop_apps(void);
static bool reload_desktop_files(void);
static void update_user_paths(void);
static void open_settings(const char* page);
static void run_menu_action(menu_action_t action);
static void close_dialog(void);
static void draw_display_question(void);
static void display_answer(bool yes);
static void activate_window(syscall_window_info_t* info);
static uint32_t menu_window_ids[MAX_WINDOWS];       /* MENU_ACTION_WINDOW */
static const cached_window_t* menu_window_entry(menu_action_t action);

static void copy_pixels(uint32_t* destination, const uint32_t* source,
                        size_t count) {
    __asm__ volatile("rep movsl"
                     : "+D"(destination), "+S"(source), "+c"(count)
                     : : "memory");
}

static uint64_t hash_bytes(uint64_t hash, const void* data, size_t size) {
    const uint8_t* bytes = (const uint8_t*)data;
    for (size_t i = 0; i < size; i++)
        hash = (hash ^ bytes[i]) * 0x100000001B3ull;
    return hash;
}

static uint64_t hash_u64(uint64_t hash, uint64_t value) {
    return hash_bytes(hash, &value, sizeof(value));
}

static uint64_t hash_text(uint64_t hash, const char* text) {
    return hash_bytes(hash, text, strlen(text) + 1u);
}

static void* wm_malloc(size_t size) {
    uint64_t result = mos_syscall3(SYS_HEAP, SYS_HEAP_ALLOC, 0, size);
    int64_t signed_result = (int64_t)result;
    if (signed_result < 0 && signed_result >= -16) return NULL;
    return (void*)(uintptr_t)result;
}

static void wm_free(void* pointer) {
    if (pointer)
        mos_syscall3(SYS_HEAP, SYS_HEAP_FREE,
                     (uint64_t)(uintptr_t)pointer, 0);
}

/* Gives the kernel the internet time settings whenever they change. */
static void apply_time_sync(void) {
    static bool applied;
    static uint32_t applied_enabled, applied_interval;
    static char applied_url[MOSDESK_TIME_URL_SIZE];
    if (applied && applied_enabled == desktop_settings.time_sync_enabled &&
        applied_interval == desktop_settings.time_sync_interval &&
        !strcmp(applied_url, desktop_settings.time_sync_url))
        return;
    if (!mosdesk_timesync_apply(&desktop_settings))
        log_message("mosWM: internet time is not available\n");
    applied = true;
    applied_enabled = desktop_settings.time_sync_enabled;
    applied_interval = desktop_settings.time_sync_interval;
    strcpy(applied_url, desktop_settings.time_sync_url);
}

static void load_desktop_settings(void) {
    mosdesk_settings_t settings = mosdesk_settings_load();
    bool wallpaper_changed = strcmp(settings.wallpaper_path,
                                     desktop_settings.wallpaper_path) != 0;
    if (wallpaper_changed)
        load_wallpaper_image(settings.wallpaper_path);
    if (wallpaper_changed || settings.wallpaper != desktop_settings.wallpaper ||
        settings.wallpaper_mode != desktop_settings.wallpaper_mode ||
        settings.wallpaper_rotation != desktop_settings.wallpaper_rotation)
        painted_wallpaper_style = UINT32_MAX;
    bool user_changed = strcmp(settings.username,
                               desktop_settings.username) != 0;
    desktop_settings = settings;
    if (user_changed) update_user_paths();
    mouse_speed = settings.mouse_speed;
    accent_color = settings.accent_color;
    ui_style = settings.ui_style;
    window_background = settings.window_background;
    cursor_fill_color = settings.cursor_fill;
    cursor_scale = settings.cursor_scale;
    cursor_pack = settings.cursor_pack;
    wallpaper_style = settings.wallpaper;
    wallpaper_mode = settings.wallpaper_mode;
    wallpaper_rotation = settings.wallpaper_rotation;
    debug_fps = settings.debug_fps != 0u;
    debug_profiler = settings.debug_profiler != 0u;
    apply_time_sync();
}

static uint16_t read_u16le(const uint8_t* bytes) {
    return (uint16_t)bytes[0] | (uint16_t)((uint16_t)bytes[1] << 8u);
}

static uint32_t read_u32le(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) |
           ((uint32_t)bytes[2] << 16u) | ((uint32_t)bytes[3] << 24u);
}

static bool decode_cursor(const uint8_t* data, size_t size,
                          uint32_t* pixels, uint32_t* width,
                          uint32_t* height, uint32_t* hotspot_x,
                          uint32_t* hotspot_y) {
    if (size < 22u || read_u16le(data) != 0u ||
        read_u16le(data + 2u) != 2u)
        return false;
    uint16_t count = read_u16le(data + 4u);
    if (!count || count > (size - 6u) / 16u) return false;

    uint32_t best_offset = 0;
    uint32_t best_size = 0;
    uint32_t best_width = 0;
    uint32_t best_height = 0;
    uint32_t best_hotspot_x = 0;
    uint32_t best_hotspot_y = 0;
    uint32_t best_distance = UINT32_MAX;
    for (uint32_t i = 0; i < count; i++) {
        size_t entry_offset = 6u + (size_t)i * 16u;
        uint32_t image_width = data[entry_offset]
            ? data[entry_offset] : 256u;
        uint32_t image_height = data[entry_offset + 1u]
            ? data[entry_offset + 1u] : 256u;
        uint32_t resource_size = read_u32le(data + entry_offset + 8u);
        uint32_t image_offset = read_u32le(data + entry_offset + 12u);
        if (!image_width || !image_height ||
            image_width > CURSOR_MAX_SIZE ||
            image_height > CURSOR_MAX_SIZE ||
            image_offset > size || resource_size > size - image_offset ||
            resource_size < 40u)
            continue;
        uint32_t distance = CURSOR_MAX_SIZE - image_width +
                            CURSOR_MAX_SIZE - image_height;
        if (distance < best_distance) {
            best_distance = distance;
            best_offset = image_offset;
            best_size = resource_size;
            best_width = image_width;
            best_height = image_height;
            best_hotspot_x = read_u16le(data + entry_offset + 4u);
            best_hotspot_y = read_u16le(data + entry_offset + 6u);
        }
    }
    if (!best_offset) return false;

    const uint8_t* dib = data + best_offset;
    uint32_t header_size = read_u32le(dib);
    int32_t dib_width = (int32_t)read_u32le(dib + 4u);
    int32_t dib_height = (int32_t)read_u32le(dib + 8u);
    uint16_t bits_per_pixel = read_u16le(dib + 14u);
    uint32_t compression = read_u32le(dib + 16u);
    size_t pixel_bytes = (size_t)best_width * best_height * 4u;
    if (header_size < 40u || dib_width != (int32_t)best_width ||
        dib_height != (int32_t)(best_height * 2u) ||
        bits_per_pixel != 32u || compression != 0u ||
        header_size > best_size || pixel_bytes > best_size - header_size)
        return false;

    memset(pixels, 0, CURSOR_MAX_SIZE * CURSOR_MAX_SIZE * sizeof(uint32_t));
    const uint8_t* source = dib + header_size;
    for (uint32_t y = 0; y < best_height; y++) {
        uint32_t source_y = best_height - 1u - y;
        for (uint32_t x = 0; x < best_width; x++) {
            size_t source_index =
                ((size_t)source_y * best_width + x) * 4u;
            uint8_t blue = source[source_index];
            uint8_t green = source[source_index + 1u];
            uint8_t red = source[source_index + 2u];
            uint8_t alpha = source[source_index + 3u];
            pixels[(size_t)y * CURSOR_MAX_SIZE + x] =
                ((uint32_t)alpha << 24u) | ((uint32_t)red << 16u) |
                ((uint32_t)green << 8u) | blue;
        }
    }
    *width = best_width;
    *height = best_height;
    *hotspot_x = best_hotspot_x < best_width ? best_hotspot_x : 0u;
    *hotspot_y = best_hotspot_y < best_height ? best_hotspot_y : 0u;
    return true;
}

static bool decode_animated_cursor(const uint8_t* data, size_t size) {
    if (size < 20u || memcmp(data, "RIFF", 4u) ||
        memcmp(data + 8u, "ACON", 4u))
        return false;
    uint32_t riff_size = read_u32le(data + 4u);
    if (riff_size > size - 8u) return false;
    size_t riff_end = 8u + riff_size;
    uint32_t declared_frames = 0;
    uint32_t frame_delay = 6u;
    size_t frames_start = 0;
    size_t frames_end = 0;
    for (size_t offset = 12u; offset + 8u <= riff_end;) {
        const uint8_t* chunk = data + offset;
        uint32_t chunk_size = read_u32le(chunk + 4u);
        size_t chunk_data = offset + 8u;
        if (chunk_size > riff_end - chunk_data) return false;
        if (!memcmp(chunk, "anih", 4u)) {
            if (chunk_size < 36u) return false;
            declared_frames = read_u32le(data + chunk_data + 4u);
            uint32_t rate = read_u32le(data + chunk_data + 28u);
            if (rate)
                frame_delay = rate > UINT32_MAX / 10u
                    ? UINT32_MAX : rate * 10u;
        } else if (!memcmp(chunk, "LIST", 4u) && chunk_size >= 4u &&
                   !memcmp(data + chunk_data, "fram", 4u)) {
            frames_start = chunk_data + 4u;
            frames_end = chunk_data + chunk_size;
        }
        offset = chunk_data + chunk_size + (chunk_size & 1u);
    }
    if (!declared_frames || declared_frames > CURSOR_MAX_FRAMES ||
        !frames_start || frames_end < frames_start)
        return false;
    uint32_t* frames = wm_malloc((size_t)declared_frames *
        CURSOR_MAX_SIZE * CURSOR_MAX_SIZE * sizeof(uint32_t));
    if (!frames) return false;
    memset(frames, 0, (size_t)declared_frames * CURSOR_MAX_SIZE *
           CURSOR_MAX_SIZE * sizeof(uint32_t));

    uint32_t loaded_frames = 0;
    uint32_t frame_width = 0;
    uint32_t frame_height = 0;
    uint32_t hotspot_x = 0;
    uint32_t hotspot_y = 0;
    for (size_t offset = frames_start; offset + 8u <= frames_end;) {
        const uint8_t* chunk = data + offset;
        uint32_t chunk_size = read_u32le(chunk + 4u);
        size_t chunk_data = offset + 8u;
        if (chunk_size > frames_end - chunk_data) {
            wm_free(frames);
            return false;
        }
        if (!memcmp(chunk, "icon", 4u)) {
            if (loaded_frames >= declared_frames) {
                wm_free(frames);
                return false;
            }
            uint32_t width, height, hot_x, hot_y;
            uint32_t* target = frames + (size_t)loaded_frames *
                CURSOR_MAX_SIZE * CURSOR_MAX_SIZE;
            if (!decode_cursor(data + chunk_data, chunk_size, target,
                    &width, &height, &hot_x, &hot_y) ||
                (loaded_frames && (width != frame_width ||
                                   height != frame_height ||
                                   hot_x != hotspot_x || hot_y != hotspot_y))) {
                wm_free(frames);
                return false;
            }
            frame_width = width;
            frame_height = height;
            hotspot_x = hot_x;
            hotspot_y = hot_y;
            loaded_frames++;
        }
        offset = chunk_data + chunk_size + (chunk_size & 1u);
    }
    if (loaded_frames != declared_frames) {
        wm_free(frames);
        return false;
    }
    cursor_animation_pixels = frames;
    cursor_animation_frame_count = loaded_frames;
    cursor_animation_frame_delay_ms = frame_delay ? frame_delay : 60u;
    cursor_width = frame_width;
    cursor_height = frame_height;
    cursor_hotspot_x = hotspot_x;
    cursor_hotspot_y = hotspot_y;
    cursor_animation_elapsed_ms = 0;
    return true;
}

static bool path_has_suffix(const char* path, const char* suffix) {
    size_t path_length = strlen(path);
    size_t suffix_length = strlen(suffix);
    return path_length >= suffix_length &&
        !strcmp(path + path_length - suffix_length, suffix);
}

static bool load_cursor_resource(const char* path) {
    wm_free(cursor_animation_pixels);
    cursor_animation_pixels = NULL;
    cursor_animation_frame_count = 0;
    cursor_width = 0;
    cursor_height = 0;
    cursor_hotspot_x = 0;
    cursor_hotspot_y = 0;
    size_t size = 0;
    uint8_t* data = wm_read_file(path, CURSOR_MAX_FILE_SIZE, &size);
    if (!data) return false;
    bool loaded;
    if (path_has_suffix(path, ".ani")) {
        loaded = decode_animated_cursor(data, size);
    } else {
        loaded = decode_cursor(data, size, cursor_pixels, &cursor_width,
            &cursor_height, &cursor_hotspot_x, &cursor_hotspot_y);
    }
    wm_free(data);
    return loaded;
}

static bool join_cursor_path(char* output, size_t capacity,
                             const char* pack_path, const char* filename) {
    size_t used = 0;
    while (pack_path[used] && used + 1u < capacity) {
        output[used] = pack_path[used];
        used++;
    }
    if (pack_path[used]) return false;
    if (!used || output[used - 1u] != '/') {
        if (used + 1u >= capacity) return false;
        output[used++] = '/';
    }
    for (size_t i = 0; filename[i]; i++) {
        if (used + 1u >= capacity) return false;
        output[used++] = filename[i];
    }
    output[used] = '\0';
    return true;
}

static const char* cursor_filename(uint32_t status) {
    static const char* const filenames[SYSCALL_CURSOR_COUNT] = {
        "arrow.cur", "busy.ani", "working.ani", "text.cur",
        "hand.cur", "help.cur", "forbidden.cur", "move.cur",
        "resize-ew.cur", "resize-nesw.cur", "resize-ns.cur",
        "resize-nwse.cur", "precise.cur", "pen.cur"
    };
    return status < SYSCALL_CURSOR_COUNT ? filenames[status] : filenames[0];
}

static bool try_cursor_from_pack(const char* pack_path, uint32_t status) {
    char path[SYSCALL_CURSOR_PACK_PATH_SIZE + 32u];
    if (join_cursor_path(path, sizeof(path), pack_path,
                         cursor_filename(status)) &&
        load_cursor_resource(path))
        return true;
    if (status && join_cursor_path(path, sizeof(path), pack_path,
                                   "arrow.cur") &&
        load_cursor_resource(path))
        return true;
    return false;
}

static const char* default_cursor_pack(void) {
    return cursor_pack == MOSDESK_CURSOR_PACK_CLASSIC
        ? "0:/programs/mosWM/assets/cursors/Classic"
        : "0:/programs/mosWM/assets/cursors/Posy";
}

static void ensure_cursor_loaded(const moswm_cursor_state_t* cursor_state,
                                 uint32_t status) {
    const char* system_pack = default_cursor_pack();
    const char* requested_pack = cursor_state && cursor_state->pack[0]
        ? cursor_state->pack : system_pack;
    if (status >= SYSCALL_CURSOR_COUNT) status = SYSCALL_CURSOR_ARROW;
    if (cached_cursor_status == status &&
        !strcmp(cached_cursor_pack, requested_pack))
        return;

    /* Shapes from the system pack are decoded once and kept, so crossing a
     * title bar does not read a cursor file from disk every time. */
    bool system_shape = !strcmp(requested_pack, system_pack);
    if (strcmp(cursor_cache_pack, system_pack)) {
        memset(cursor_cache, 0, sizeof(cursor_cache));
        strcpy(cursor_cache_pack, system_pack);
    }
    if (system_shape && cursor_cache[status].valid) {
        wm_free(cursor_animation_pixels);
        cursor_animation_pixels = NULL;
        cursor_animation_frame_count = 0;
        memcpy(cursor_pixels, cursor_cache[status].pixels,
               sizeof(cursor_pixels));
        cursor_width = cursor_cache[status].width;
        cursor_height = cursor_cache[status].height;
        cursor_hotspot_x = cursor_cache[status].hotspot_x;
        cursor_hotspot_y = cursor_cache[status].hotspot_y;
        cached_cursor_status = status;
        strcpy(cached_cursor_pack, requested_pack);
        return;
    }

    bool loaded = try_cursor_from_pack(requested_pack, status);
    if (!loaded && strcmp(requested_pack, system_pack)) {
        strcpy(status_message, "Cursor pack could not be loaded");
        loaded = try_cursor_from_pack(system_pack, status);
    }
    if (!loaded && status != SYSCALL_CURSOR_ARROW)
        loaded = try_cursor_from_pack(system_pack, SYSCALL_CURSOR_ARROW);
    if (!loaded) {
        cursor_width = 0;
        cursor_height = 0;
        strcpy(status_message, "Cursor resource could not be loaded");
    }
    if (loaded && system_shape && !cursor_animation_pixels) {
        cached_cursor_t* slot = &cursor_cache[status];
        memcpy(slot->pixels, cursor_pixels, sizeof(slot->pixels));
        slot->width = cursor_width;
        slot->height = cursor_height;
        slot->hotspot_x = cursor_hotspot_x;
        slot->hotspot_y = cursor_hotspot_y;
        slot->valid = true;
    }
    strcpy(cached_cursor_pack, requested_pack);
    cached_cursor_status = status;
}

/* Reads a whole file into a wm_malloc'd buffer (caller wm_free()s it). */
static uint8_t* wm_read_file(const char* path, size_t max_size, size_t* size) {
    long fd = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)path,
                                 SYS_O_RDONLY, 0);
    if (fd < 0) return NULL;
    long file_size = (long)mos_syscall3(SYS_SIZE, (uint64_t)fd, 0, 0);
    if (file_size <= 0 || (size_t)file_size > max_size) {
        mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return NULL;
    }
    uint8_t* data = (uint8_t*)wm_malloc((size_t)file_size);
    if (!data) {
        mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return NULL;
    }
    size_t total = 0;
    while (total < (size_t)file_size) {
        long got = (long)mos_syscall3(SYS_READ, (uint64_t)fd,
            (uint64_t)(uintptr_t)(data + total),
            (uint64_t)((size_t)file_size - total));
        if (got <= 0) break;
        total += (size_t)got;
    }
    mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
    if (total != (size_t)file_size) {
        wm_free(data);
        return NULL;
    }
    *size = total;
    return data;
}

static uint32_t read_u32be(const uint8_t* bytes) {
    return ((uint32_t)bytes[0] << 24u) | ((uint32_t)bytes[1] << 16u) |
           ((uint32_t)bytes[2] << 8u) | (uint32_t)bytes[3];
}

static void load_wallpaper_image(const char* path) {
    wm_free(wallpaper_source);
    wallpaper_source = NULL;
    wallpaper_source_width = 0;
    wallpaper_source_height = 0;
    if (!path[0]) return;

    size_t file_size = 0;
    uint8_t* data = wm_read_file(path, WALLPAPER_MAX_FILE_SIZE, &file_size);
#ifdef MOSWM_HAS_MEDIA
    mimg_info_t img;
    if (data && mimg_info(data, file_size, &img)) {
        /* A Minimal-OS .img picture. */
        uint32_t* pixels = NULL;
        if (img.width <= 1600u && img.height <= 1600u &&
            (uint64_t)img.width * img.height <= WALLPAPER_MAX_PIXELS)
            pixels = (uint32_t*)wm_malloc((size_t)img.width * img.height * 4u);
        bool ok = pixels && mimg_decode(data, file_size, pixels, img.width);
        wm_free(data);
        if (!ok) {
            wm_free(pixels);
            strcpy(status_message, pixels ? "Wallpaper image data is invalid"
                                          : "Wallpaper image dimensions are invalid");
            return;
        }
        /* Transparent parts fade to black. */
        for (size_t i = 0; i < (size_t)img.width * img.height; i++) {
            uint32_t c = pixels[i], a = c >> 24;
            if (a != 255u)
                c = ((((c >> 16) & 255u) * a / 255u) << 16) |
                    ((((c >> 8) & 255u) * a / 255u) << 8) | ((c & 255u) * a / 255u);
            pixels[i] = 0xFF000000u | c;
        }
        wallpaper_source = pixels;
        wallpaper_source_width = img.width;
        wallpaper_source_height = img.height;
        status_message[0] = '\0';
        return;
    }
#endif
    if (!data || file_size < 22u || memcmp(data, "qoif", 4u) != 0) {
        wm_free(data);
        strcpy(status_message, "Wallpaper image could not be loaded");
        return;
    }
    uint32_t width = read_u32be(data + 4u);
    uint32_t height = read_u32be(data + 8u);
    if (!width || !height || width > 1600u || height > 1600u ||
        (uint64_t)width * height > WALLPAPER_MAX_PIXELS ||
        (data[12] != 3u && data[12] != 4u) || data[13] > 1u ||
        memcmp(data + file_size - 8u, "\0\0\0\0\0\0\0\1", 8u) != 0) {
        wm_free(data);
        strcpy(status_message, "Wallpaper image dimensions are invalid");
        return;
    }

    size_t pixel_count = (size_t)width * height;
    uint32_t* pixels = (uint32_t*)wm_malloc(pixel_count * sizeof(uint32_t));
    if (!pixels) {
        wm_free(data);
        strcpy(status_message, "Not enough memory for wallpaper image");
        return;
    }
    uint32_t index[64] = {0};
    uint8_t red = 0, green = 0, blue = 0, alpha = 255, run = 0;
    size_t offset = 14u;
    size_t data_end = file_size - 8u;
    size_t output = 0;
    bool valid = true;
    while (output < pixel_count) {
        if (run) {
            run--;
        } else {
            if (offset >= data_end) {
                valid = false;
                break;
            }
            uint8_t tag = data[offset++];
            if (tag == 0xFEu) {
                if (data_end - offset < 3u) {
                    valid = false;
                    break;
                }
                red = data[offset++];
                green = data[offset++];
                blue = data[offset++];
            } else if (tag == 0xFFu) {
                if (data_end - offset < 4u) {
                    valid = false;
                    break;
                }
                red = data[offset++];
                green = data[offset++];
                blue = data[offset++];
                alpha = data[offset++];
            } else if ((tag & 0xC0u) == 0x00u) {
                uint32_t pixel = index[tag & 0x3Fu];
                red = (uint8_t)(pixel >> 24u);
                green = (uint8_t)(pixel >> 16u);
                blue = (uint8_t)(pixel >> 8u);
                alpha = (uint8_t)pixel;
            } else if ((tag & 0xC0u) == 0x40u) {
                red = (uint8_t)(red + ((tag >> 4u) & 3u) - 2u);
                green = (uint8_t)(green + ((tag >> 2u) & 3u) - 2u);
                blue = (uint8_t)(blue + (tag & 3u) - 2u);
            } else if ((tag & 0xC0u) == 0x80u) {
                if (offset >= data_end) {
                    valid = false;
                    break;
                }
                int32_t dg = (tag & 0x3Fu) - 32;
                uint8_t second = data[offset++];
                int32_t dr = dg + ((second >> 4u) & 0x0Fu) - 8;
                int32_t db = dg + (second & 0x0Fu) - 8;
                red = (uint8_t)(red + dr);
                green = (uint8_t)(green + dg);
                blue = (uint8_t)(blue + db);
            } else {
                run = tag & 0x3Fu;
                if (run > pixel_count - output - 1u) {
                    valid = false;
                    break;
                }
            }
        }
        /* QOI's running index is keyed on RGBA; the canvas wants ARGB. */
        uint32_t pixel = (uint32_t)red << 24u |
                         (uint32_t)green << 16u |
                         (uint32_t)blue << 8u | alpha;
        pixels[output++] = 0xFF000000u | (uint32_t)red << 16u |
                           (uint32_t)green << 8u | blue;
        uint32_t slot = (red * 3u + green * 5u + blue * 7u +
                         alpha * 11u) % 64u;
        index[slot] = pixel;
    }
    wm_free(data);
    if (!valid || output != pixel_count) {
        wm_free(pixels);
        strcpy(status_message, "Wallpaper image data is invalid");
        return;
    }
    wallpaper_source = pixels;
    wallpaper_source_width = width;
    wallpaper_source_height = height;
    status_message[0] = '\0';
}

static bool wm_read_exact(uint64_t fd, void* output, size_t size) {
    size_t total = 0;
    while (total < size) {
        long got = (long)mos_syscall3(SYS_READ, fd,
            (uint64_t)(uintptr_t)((uint8_t*)output + total), size - total);
        if (got <= 0) return false;
        total += (size_t)got;
    }
    return true;
}

static bool decode_dib_icon(const uint8_t* dib, size_t size,
                            size_t pixel_offset, bool icon_file,
                            uint32_t* output) {
    if (!dib || !output || size < 40u) return false;
    uint32_t header_size = read_u32le(dib);
    int32_t width = (int32_t)read_u32le(dib + 4u);
    int32_t dib_height = (int32_t)read_u32le(dib + 8u);
    uint16_t bits = read_u16le(dib + 14u);
    uint32_t compression = read_u32le(dib + 16u);
    if (header_size < 40u || header_size > size || width <= 0 ||
        width > 256 || dib_height == 0 || dib_height == INT32_MIN ||
        (bits != 24u && bits != 32u) || compression != 0u ||
        read_u16le(dib + 12u) != 1u)
        return false;
    int32_t height = dib_height < 0 ? -dib_height : dib_height;
    if (icon_file) {
        if (dib_height <= 0 || (height & 1)) return false;
        height /= 2;
    }
    if (height <= 0 || height > 256) return false;
    uint32_t row_bytes = ((uint32_t)width * bits + 31u) / 32u * 4u;
    size_t pixel_bytes = (size_t)row_bytes * (uint32_t)height;
    if (pixel_offset < header_size || pixel_offset > size ||
        pixel_bytes > size - pixel_offset)
        return false;

    size_t mask_offset = pixel_offset + pixel_bytes;
    uint32_t mask_stride = ((uint32_t)width + 31u) / 32u * 4u;
    size_t mask_bytes = (size_t)mask_stride * (uint32_t)height;
    bool has_mask = icon_file && mask_offset <= size &&
                    mask_bytes <= size - mask_offset;
    bool has_alpha = false;
    if (bits == 32u) {
        for (int32_t y = 0; y < height && !has_alpha; y++) {
            const uint8_t* row = dib + pixel_offset +
                                 (size_t)y * row_bytes;
            for (int32_t x = 0; x < width; x++) {
                if (row[(size_t)x * 4u + 3u]) {
                    has_alpha = true;
                    break;
                }
            }
        }
    }

    memset(output, 0, DESKTOP_ICON_PIXELS * sizeof(uint32_t));
    uint32_t target_width = (uint32_t)width;
    uint32_t target_height = (uint32_t)height;
    if (target_width > target_height)
        target_height = target_height * DESKTOP_ICON_SIZE / target_width;
    else
        target_width = target_width * DESKTOP_ICON_SIZE / target_height;
    if (!target_width) target_width = 1u;
    if (!target_height) target_height = 1u;
    uint32_t offset_x = (DESKTOP_ICON_SIZE - target_width) / 2u;
    uint32_t offset_y = (DESKTOP_ICON_SIZE - target_height) / 2u;

    for (uint32_t y = 0; y < target_height; y++) {
        uint32_t source_y = y * (uint32_t)height / target_height;
        uint32_t source_row = dib_height < 0 && !icon_file
            ? source_y : (uint32_t)height - 1u - source_y;
        const uint8_t* row =
            dib + pixel_offset + (size_t)source_row * row_bytes;
        for (uint32_t x = 0; x < target_width; x++) {
            uint32_t source_x = x * (uint32_t)width / target_width;
            const uint8_t* pixel = row +
                (size_t)source_x * (bits / 8u);
            uint8_t alpha = bits == 32u && has_alpha ? pixel[3] : 255u;
            if (has_mask) {
                const uint8_t* mask_row = dib + mask_offset +
                    (size_t)((uint32_t)height - 1u - source_y) * mask_stride;
                if (mask_row[source_x / 8u] & (0x80u >> (source_x & 7u)))
                    alpha = 0u;
            }
            output[(size_t)(offset_y + y) * DESKTOP_ICON_SIZE +
                   offset_x + x] =
                (uint32_t)alpha << 24u |
                (uint32_t)pixel[2] << 16u |
                (uint32_t)pixel[1] << 8u | pixel[0];
        }
    }
    return true;
}

static bool decode_bmp_icon(const uint8_t* data, size_t size,
                            uint32_t* output) {
    if (!data || size < 54u || data[0] != 'B' || data[1] != 'M')
        return false;
    uint32_t pixel_offset = read_u32le(data + 10u);
    uint32_t header_size = read_u32le(data + 14u);
    if (header_size < 40u || pixel_offset < 14u + header_size ||
        pixel_offset > size)
        return false;
    return decode_dib_icon(data + 14u, size - 14u,
                           pixel_offset - 14u, false, output);
}

static bool decode_ico_icon(const uint8_t* data, size_t size,
                            uint32_t* output) {
    if (!data || size < 22u || read_u16le(data) != 0u ||
        read_u16le(data + 2u) != 1u)
        return false;
    uint16_t count = read_u16le(data + 4u);
    if (!count || count > (size - 6u) / 16u) return false;
    uint32_t best_index = UINT32_MAX;
    uint32_t best_score = UINT32_MAX;
    for (uint32_t i = 0; i < count; i++) {
        size_t entry = 6u + (size_t)i * 16u;
        uint32_t width = data[entry] ? data[entry] : 256u;
        uint32_t height = data[entry + 1u] ? data[entry + 1u] : 256u;
        uint32_t image_size = read_u32le(data + entry + 8u);
        uint32_t image_offset = read_u32le(data + entry + 12u);
        if (!image_size || image_offset > size ||
            image_size > size - image_offset)
            continue;
        uint32_t distance = width > DESKTOP_ICON_SIZE
            ? width - DESKTOP_ICON_SIZE : DESKTOP_ICON_SIZE - width;
        distance += height > DESKTOP_ICON_SIZE
            ? height - DESKTOP_ICON_SIZE : DESKTOP_ICON_SIZE - height;
        if (distance < best_score) {
            best_index = i;
            best_score = distance;
        }
    }
    if (best_index == UINT32_MAX) return false;
    size_t entry = 6u + (size_t)best_index * 16u;
    uint32_t image_size = read_u32le(data + entry + 8u);
    uint32_t image_offset = read_u32le(data + entry + 12u);
    const uint8_t* dib = data + image_offset;
    uint32_t header_size = read_u32le(dib);
    if (header_size < 40u || header_size > image_size) return false;
    return decode_dib_icon(dib, image_size, header_size, true, output);
}

static bool decode_icon(const uint8_t* data, size_t size, bool ico,
                        uint32_t* output) {
    return ico ? decode_ico_icon(data, size, output)
               : decode_bmp_icon(data, size, output);
}

static bool read_bundle_icon(const char* path, uint32_t* output) {
    long fd = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)path,
                                 SYS_O_RDONLY, 0);
    if (fd < 0) return false;
    long file_size = (long)mos_syscall3(SYS_SIZE, (uint64_t)fd, 0, 0);
    uint8_t header[16];
    if (file_size < (long)sizeof(header) || file_size > UINT32_MAX ||
        !wm_read_exact((uint64_t)fd, header, sizeof(header)) ||
        memcmp(header, "MINIRUN1", 8u) ||
        read_u32le(header + 8u) != 1u) {
        mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return false;
    }
    uint32_t count = read_u32le(header + 12u);
    if (!count || count > 512u ||
        count > ((uint32_t)file_size - sizeof(header)) / 72u) {
        mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return false;
    }
    size_t table_size = (size_t)count * 72u;
    uint8_t* table = (uint8_t*)wm_malloc(table_size);
    if (!table ||
        mos_syscall3(SYS_SEEK, (uint64_t)fd, sizeof(header), 0) !=
            SYS_SUCCESS ||
        !wm_read_exact((uint64_t)fd, table, table_size)) {
        wm_free(table);
        mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return false;
    }

    static const char* const icon_names[] = {
        "icon.bmp", "icon.ico", "Resources/icon.bmp", "Resources/icon.ico"
    };
    bool loaded = false;
    for (uint32_t priority = 0; priority < 4u && !loaded; priority++) {
        for (uint32_t i = 0; i < count; i++) {
            const uint8_t* entry = table + (size_t)i * 72u;
            if (strncmp((const char*)entry, icon_names[priority], 64u))
                continue;
            uint32_t offset = read_u32le(entry + 64u);
            uint32_t size = read_u32le(entry + 68u);
            uint32_t table_end = 16u + count * 72u;
            if (offset < table_end || offset > (uint32_t)file_size ||
                size < 4u || size > RUN_ICON_MAX_SIZE ||
                size > (uint32_t)file_size - offset)
                continue;
            uint8_t* image = (uint8_t*)wm_malloc(size);
            if (!image) continue;
            if (mos_syscall3(SYS_SEEK, (uint64_t)fd, offset, 0) ==
                    SYS_SUCCESS &&
                wm_read_exact((uint64_t)fd, image, size))
                loaded = decode_icon(image, size, priority == 1u ||
                    priority == 3u, output);
            wm_free(image);
            if (loaded) break;
        }
    }
    wm_free(table);
    mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
    return loaded;
}

static bool path_join(char* output, size_t capacity,
                      const char* directory, const char* name) {
    size_t directory_length = strlen(directory);
    size_t name_length = strlen(name);
    if (!directory_length || !name_length) return false;
    bool needs_separator = directory[directory_length - 1u] != '/';
    if (directory_length + name_length + (needs_separator ? 2u : 1u) >
        capacity)
        return false;
    memcpy(output, directory, directory_length);
    size_t name_offset = directory_length;
    if (needs_separator) output[name_offset++] = '/';
    memcpy(output + name_offset, name, name_length + 1u);
    return true;
}

static bool is_run_name(const char* name) {
    size_t length = strlen(name);
    return length > 4u && !strcmp(name + length - 4u, ".run");
}

/* The name an application is shown under: "edit.run" -> "edit". Built-in
 * apps are installed as mos_<name>.run; they show as "Name". */
static bool app_label(char* output, size_t capacity, const char* run_name) {
    if (!is_run_name(run_name)) return false;
    size_t name_length = strlen(run_name) - 4u;
    const char* label = run_name;
    if (!strncmp(run_name, "mos_", 4u) && name_length > 4u) {
        label += 4;
        name_length -= 4u;
    }
    if (!name_length || name_length >= capacity) return false;
    memcpy(output, label, name_length);
    output[name_length] = '\0';
    if (label != run_name && output[0] >= 'a' && output[0] <= 'z')
        output[0] = (char)(output[0] - 'a' + 'A');
    /* The one short name nobody would search for. */
    if (label != run_name && !strcmp(output, "Calc") && capacity > 10u)
        strcpy(output, "Calculator");
    return true;
}

static void add_desktop_app(const char* path, const char* run_name) {
    if (desktop_app_count >= MAX_DESKTOP_APPS ||
        !is_run_name(run_name) || !strcmp(run_name, "mosWM.run") ||
        !strcmp(run_name, "mos_dialog.run"))      /* pop-ups, not an app */
        return;
    desktop_app_t* app = &desktop_apps[desktop_app_count];
    size_t path_length = strlen(path);
    if (path_length >= sizeof(app->path) ||
        !app_label(app->name, sizeof(app->name), run_name))
        return;
    memcpy(app->path, path, path_length + 1u);
    app->has_icon = read_bundle_icon(app->path, app->icon_pixels);
    desktop_app_count++;
}

static void load_desktop_apps(void) {
    syscall_dirent_t entries[DESKTOP_DIR_ENTRIES];
    const char* programs = "0:/programs";
    uint64_t count = mos_syscall3(SYS_LISTDIR,
        (uint64_t)(uintptr_t)programs, (uint64_t)(uintptr_t)entries,
        DESKTOP_DIR_ENTRIES);
    if ((int64_t)count < 0) {
        log_message("mosWM: unable to list 0:/programs\n");
        return;
    }
    if (count > DESKTOP_DIR_ENTRIES) count = DESKTOP_DIR_ENTRIES;
    for (uint64_t i = 0; i < count &&
         desktop_app_count < MAX_DESKTOP_APPS; i++) {
        if (entries[i].hidden) continue;
        char path[DESKTOP_APP_PATH_SIZE];
        if (entries[i].type == SYSCALL_DIRENT_TYPE_FILE ||
            entries[i].type == SYSCALL_DIRENT_TYPE_EXECUTABLE) {
            if (is_run_name(entries[i].name) &&
                path_join(path, sizeof(path), programs, entries[i].name))
                add_desktop_app(path, entries[i].name);
            continue;
        }
        if (entries[i].type != SYSCALL_DIRENT_TYPE_DIR ||
            !path_join(path, sizeof(path), programs, entries[i].name))
            continue;
        syscall_dirent_t children[DESKTOP_DIR_ENTRIES];
        uint64_t child_count = mos_syscall3(SYS_LISTDIR,
            (uint64_t)(uintptr_t)path,
            (uint64_t)(uintptr_t)children, DESKTOP_DIR_ENTRIES);
        if ((int64_t)child_count < 0) continue;
        if (child_count > DESKTOP_DIR_ENTRIES)
            child_count = DESKTOP_DIR_ENTRIES;
        for (uint64_t child = 0; child < child_count &&
             desktop_app_count < MAX_DESKTOP_APPS; child++) {
            if (children[child].hidden ||
                (children[child].type != SYSCALL_DIRENT_TYPE_FILE &&
                 children[child].type != SYSCALL_DIRENT_TYPE_EXECUTABLE) ||
                !is_run_name(children[child].name))
                continue;
            char run_path[DESKTOP_APP_PATH_SIZE];
            if (path_join(run_path, sizeof(run_path), path,
                          children[child].name))
                add_desktop_app(run_path, children[child].name);
        }
    }
}

static bool name_has_extension(const char* name, const char* extension);
static const char* path_name(const char* path);

/* A shortcut is a small text file whose first line is the path it opens,
 * for example "0:/programs/mos_edit.run". */
static bool read_shortcut(const char* path, char* target, size_t capacity) {
    long fd = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)path,
                                 SYS_O_RDONLY, 0);
    if (fd < 0 || capacity < 4u) {
        if (fd >= 0) mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
        return false;
    }
    long got = (long)mos_syscall3(SYS_READ, (uint64_t)fd,
        (uint64_t)(uintptr_t)target, capacity - 1u);
    mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
    if (got <= 0) return false;
    size_t length = 0;
    while (length < (size_t)got && target[length] != '\n' &&
           target[length] != '\r' && target[length] != '\0')
        length++;
    while (length && target[length - 1u] == ' ') length--;
    target[length] = '\0';
    /* Only absolute paths, and never another shortcut. */
    return length > 3u && target[1] == ':' && target[2] == '/' &&
           !name_has_extension(target, SHORTCUT_EXTENSION);
}

static bool write_shortcut(const char* path, const char* target) {
    char line[DESKTOP_APP_PATH_SIZE + 1u];
    size_t length = strlen(target);
    if (length + 1u >= sizeof(line)) return false;
    memcpy(line, target, length);
    line[length++] = '\n';
    if (mos_syscall3(SYS_CREATE, (uint64_t)(uintptr_t)path,
            (uint64_t)(uintptr_t)"text", (uint64_t)(uintptr_t)"txt") !=
        SYS_SUCCESS)
        return false;
    long fd = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)path,
                                 SYS_O_RDWR, 0);
    if (fd < 0) return false;
    bool ok = (long)mos_syscall3(SYS_FWRITE, (uint64_t)fd,
        (uint64_t)(uintptr_t)line, length) == (long)length;
    mos_syscall3(SYS_CLOSE, (uint64_t)fd, 0, 0);
    if (!ok) mos_syscall3(SYS_DELETE, (uint64_t)(uintptr_t)path, 0, 0);
    return ok;
}

/* Name, target and icon of one Desktop folder item. */
static void describe_desktop_file(desktop_file_t* item) {
    size_t length = strlen(item->name);
    item->target[0] = '\0';
    item->target_type = item->type;
    item->has_icon = false;
    memcpy(item->label, item->name, length + 1u);
    if (name_has_extension(item->name, SHORTCUT_EXTENSION) &&
        item->type != SYSCALL_DIRENT_TYPE_DIR &&
        read_shortcut(item->path, item->target, sizeof(item->target))) {
        item->label[length - (sizeof(SHORTCUT_EXTENSION) - 1u)] = '\0';
        if (mos_syscall3(SYS_IS_DIR, (uint64_t)(uintptr_t)item->target,
                         0, 0) == 1u)
            item->target_type = SYSCALL_DIRENT_TYPE_DIR;
        else
            item->target_type = is_run_name(item->target)
                ? SYSCALL_DIRENT_TYPE_EXECUTABLE : SYSCALL_DIRENT_TYPE_FILE;
        if (is_run_name(item->target))
            item->has_icon = read_bundle_icon(item->target,
                                              item->icon_pixels);
        return;
    }
    if (item->type != SYSCALL_DIRENT_TYPE_DIR && is_run_name(item->name)) {
        app_label(item->label, sizeof(item->label), item->name);
        item->has_icon = read_bundle_icon(item->path, item->icon_pixels);
    }
}

/* Re-reads the user's Desktop folder. Returns true (and redraws the
 * desktop) only when what is in it has changed. */
static bool reload_desktop_files(void) {
    syscall_dirent_t entries[DESKTOP_DIR_ENTRIES];
    uint64_t count = 0;
    if (user_desktop[0]) {
        count = mos_syscall3(SYS_LISTDIR,
            (uint64_t)(uintptr_t)user_desktop,
            (uint64_t)(uintptr_t)entries, DESKTOP_DIR_ENTRIES);
        if ((int64_t)count < 0) count = 0;
        if (count > DESKTOP_DIR_ENTRIES) count = DESKTOP_DIR_ENTRIES;
    }
    uint64_t signature = hash_bytes(0xCBF29CE484222325ull, user_desktop,
                                    strlen(user_desktop));
    for (uint64_t i = 0; i < count; i++) {
        if (entries[i].hidden) continue;
        signature = hash_bytes(signature, entries[i].name,
                               strlen(entries[i].name));
        signature = hash_u64(signature, entries[i].type);
    }
    if (signature == desktop_files_signature) return false;
    desktop_files_signature = signature;
    desktop_file_count = 0;
    for (uint64_t i = 0; i < count &&
         desktop_file_count < MAX_DESKTOP_FILES; i++) {
        if (entries[i].hidden) continue;
        desktop_file_t* item = &desktop_files[desktop_file_count];
        if (!path_join(item->path, sizeof(item->path), user_desktop,
                       entries[i].name))
            continue;
        size_t length = strlen(entries[i].name);
        if (length >= sizeof(item->name)) length = sizeof(item->name) - 1u;
        memcpy(item->name, entries[i].name, length);
        item->name[length] = '\0';
        item->type = entries[i].type;
        describe_desktop_file(item);
        desktop_file_count++;
    }
    desktop_apps_generation++;
    return true;
}

/* Points Home and the desktop at 0:/users/<username>, creating the user's
 * Documents, Pictures and Desktop folders if they are missing. */
static void update_user_paths(void) {
    const char* username = desktop_settings.username;
    if (mosdesk_user_path(user_home, sizeof(user_home), username, NULL) &&
        mosdesk_user_path(user_desktop, sizeof(user_desktop), username,
                          MOSDESK_USER_DESKTOP)) {
        if (!mosdesk_user_prepare(username))
            log_message("mosWM: unable to create the user folders\n");
    } else {
        strcpy(user_home, MOSDESK_USERS_PATH);
        user_desktop[0] = '\0';
    }
    reload_desktop_files();
}

static uint8_t* font_regular_data;
static uint8_t* font_medium_data;

/* Smooth OpenType text; silently stays on the bitmap font if the files are
 * missing or unusable. */
static void load_fonts(void) {
    size_t regular_size = 0, medium_size = 0;
    font_regular_data = wm_read_file(
        "0:/programs/mosWM/assets/fonts/Inter-Regular.otf",
        2u * 1024u * 1024u, &regular_size);
    font_medium_data = wm_read_file(
        "0:/programs/mosWM/assets/fonts/Inter-Medium.otf",
        2u * 1024u * 1024u, &medium_size);
    if (!moswm_text_load_fonts(font_regular_data, regular_size,
                               font_medium_data, medium_size))
        log_message("mosWM: no outline fonts, using the bitmap font\n");
}

static void log_message(const char* message) {
    uint32_t length = 0;
    while (message[length]) length++;
    mos_write(message, length);
}

static uint32_t clamp_u32(uint32_t value, uint32_t low, uint32_t high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

/* value / 255 for value <= 255 * 255, without the division. */
static inline uint32_t div255(uint32_t value) {
    return (value + 1u + (value >> 8)) >> 8;
}

static inline uint32_t alpha_blend(uint32_t source, uint32_t destination) {
    uint32_t alpha = source >> 24;
    if (alpha == 255u) return source;
    if (!alpha) return destination;
    uint32_t inverse = 255u - alpha;
    uint32_t red = div255(((source >> 16) & 255u) * alpha +
                          ((destination >> 16) & 255u) * inverse);
    uint32_t green = div255(((source >> 8) & 255u) * alpha +
                            ((destination >> 8) & 255u) * inverse);
    uint32_t blue = div255((source & 255u) * alpha +
                           (destination & 255u) * inverse);
    return 0xFF000000u | (red << 16) | (green << 8) | blue;
}

/* The part of the canvas that may be drawn into right now. */
static rect_t draw_bounds(void) {
    if (clip.right) return clip;
    return (rect_t){0, 0, (int32_t)display.width, (int32_t)display.height};
}

static void put_pixel(int32_t x, int32_t y, uint32_t color) {
    rect_t bounds = draw_bounds();
    if (x < bounds.left || y < bounds.top || x >= bounds.right ||
        y >= bounds.bottom)
        return;
    uint32_t* pixel = canvas + (size_t)y * display.width + (uint32_t)x;
    *pixel = alpha_blend(color, *pixel);
}

static void fill_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                      uint32_t color) {
    rect_t bounds = draw_bounds();
    int64_t right = (int64_t)x + width;
    int64_t bottom = (int64_t)y + height;
    if (x < bounds.left) x = bounds.left;
    if (y < bounds.top) y = bounds.top;
    if (right > bounds.right) right = bounds.right;
    if (bottom > bounds.bottom) bottom = bounds.bottom;
    uint32_t alpha = color >> 24;
    if (!alpha || right <= x) return;
    /* One colour over many pixels: its share of the blend is the same for
     * all of them, so work it out once. */
    uint32_t inverse = 255u - alpha;
    uint32_t red = ((color >> 16) & 255u) * alpha;
    uint32_t green = ((color >> 8) & 255u) * alpha;
    uint32_t blue = (color & 255u) * alpha;
    for (int32_t py = y; py < bottom; py++) {
        uint32_t* row = canvas + (size_t)py * display.width;
        if (alpha == 255u) {
            for (int32_t px = x; px < right; px++) row[px] = color;
        } else {
            for (int32_t px = x; px < right; px++) {
                uint32_t under = row[px];
                row[px] = 0xFF000000u |
                    div255(red + ((under >> 16) & 255u) * inverse) << 16 |
                    div255(green + ((under >> 8) & 255u) * inverse) << 8 |
                    div255(blue + (under & 255u) * inverse);
            }
        }
    }
}

static void draw_wallpaper_line(int32_t x0, int32_t y0, int32_t x1,
                                int32_t y1, uint32_t color) {
    int32_t dx = x1 >= x0 ? x1 - x0 : x0 - x1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t dy = y1 >= y0 ? y0 - y1 : y1 - y0;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t error = dx + dy;
    for (;;) {
        put_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int32_t twice_error = error * 2;
        if (twice_error >= dy) {
            error += dy;
            x0 += sx;
        }
        if (twice_error <= dx) {
            error += dx;
            y0 += sy;
        }
    }
}

static void wm_text(int32_t x, int32_t y, const char* text, uint32_t color,
                    uint32_t shadow, uint32_t scale) {
    /* Text clips itself to the surface it is given, so hand it a view of
     * just the drawable part of the canvas. */
    rect_t bounds = draw_bounds();
    if (y - 8 >= bounds.bottom || y + (int32_t)(16u * scale) + 8 <= bounds.top)
        return;
    moswm_draw_text(canvas + (size_t)bounds.top * display.width + bounds.left,
                    (uint32_t)(bounds.right - bounds.left),
                    (uint32_t)(bounds.bottom - bounds.top), display.width,
                    x - bounds.left, y - bounds.top, text, color, shadow,
                    scale);
}

static void wm_icon(int32_t x, int32_t y, moswm_file_icon_t icon,
                    uint32_t size) {
    rect_t bounds = draw_bounds();
    if (x >= bounds.right || y >= bounds.bottom ||
        x + (int32_t)size <= bounds.left || y + (int32_t)size <= bounds.top)
        return;
    moswm_icon_stride = display.width;
    moswm_draw_file_icon_sized(
        canvas + (size_t)bounds.top * display.width + bounds.left,
        (uint32_t)(bounds.right - bounds.left),
        (uint32_t)(bounds.bottom - bounds.top), x - bounds.left,
        y - bounds.top, icon, size);
    moswm_icon_stride = 0;
}

static void stroke_rect(int32_t x, int32_t y, int32_t w, int32_t h,
                        uint32_t color) {
    fill_rect(x, y, w, 1, color);
    fill_rect(x, y + h - 1, w, 1, color);
    fill_rect(x, y, 1, h, color);
    fill_rect(x + w - 1, y, 1, h, color);
}

/* Copies up to `max_chars` of `src` into `dst`, ending in ".." if cut. */
static void fit_text(char* dst, size_t dst_size, const char* src,
                     uint32_t max_chars) {
    uint32_t len = 0;
    while (src[len]) len++;
    if (max_chars + 1u > dst_size) max_chars = (uint32_t)dst_size - 1u;
    if (len <= max_chars) {
        for (uint32_t i = 0; i <= len; i++) dst[i] = src[i];
        return;
    }
    if (max_chars < 3u) {
        dst[0] = '\0';
        return;
    }
    for (uint32_t i = 0; i < max_chars - 2u; i++) dst[i] = src[i];
    dst[max_chars - 2u] = '.';
    dst[max_chars - 1u] = '.';
    dst[max_chars] = '\0';
}

/* Like fit_text, but cuts to `max_px` pixels of rendered width (proportional
 * smooth text is much narrower than the 9 px/char bitmap font). */
static void fit_text_px(char* dst, size_t dst_size, const char* src,
                        int32_t max_px, uint32_t scale) {
    size_t len = 0;
    while (src[len] && len + 1u < dst_size) {
        dst[len] = src[len];
        len++;
    }
    dst[len] = '\0';
    if (max_px <= 0) {
        dst[0] = '\0';
        return;
    }
    if ((int32_t)moswm_text_width(dst, scale) <= max_px && !src[len]) return;
    while (len > 0) {
        /* never cut inside a UTF-8 sequence */
        size_t cut = len - 1u;
        while (cut > 0 && ((uint8_t)dst[cut] & 0xC0u) == 0x80u) cut--;
        len = cut;
        dst[len] = '\0';
        if (len + 3u < dst_size) {
            dst[len] = '.';
            dst[len + 1u] = '.';
            dst[len + 2u] = '\0';
            if ((int32_t)moswm_text_width(dst, scale) <= max_px) return;
            dst[len] = '\0';
        }
    }
}

/* ------------------------------------------------------------ file helpers */

static const char* path_name(const char* path) {
    const char* name = path;
    for (const char* cursor = path; *cursor; cursor++)
        if (*cursor == '/' && cursor[1]) name = cursor + 1;
    return name;
}

static bool path_parent(char* output, size_t capacity, const char* path) {
    size_t length = (size_t)(path_name(path) - path);
    if (length < 3u || length >= capacity) return false;
    memcpy(output, path, length);
    if (length > 3u) length--;          /* keep the slash of "0:/" only */
    output[length] = '\0';
    return true;
}

static bool path_has_prefix(const char* path, const char* prefix) {
    size_t length = strlen(prefix);
    return !strncmp(path, prefix, length) &&
           (path[length] == '\0' || path[length] == '/');
}

static bool name_has_extension(const char* name, const char* extension) {
    size_t name_length = strlen(name);
    size_t extension_length = strlen(extension);
    return name_length > extension_length &&
           !strcmp(name + name_length - extension_length, extension);
}

/* The desktop itself, and the folders it is installed in, cannot be renamed
 * or deleted from the shell: that would leave the system unbootable. */
static bool path_is_protected(const char* path) {
    static const char* const exact[] = {
        "0:/", "0:/programs", "0:/services", MOSDESK_USERS_PATH
    };
    for (uint32_t i = 0; i < sizeof(exact) / sizeof(exact[0]); i++)
        if (!strcmp(path, exact[i])) return true;
    if (path[0] && path[1] == ':' && !strcmp(path + 2, "/")) return true;
    /* The user's home and its standard folders. */
    if (!strcmp(path, user_home)) return true;
    size_t home_length = strlen(user_home);
    if (user_desktop[0] && !strncmp(path, user_home, home_length) &&
        path[home_length] == '/') {
        const char* folder = path + home_length + 1u;
        if (!strcmp(folder, MOSDESK_USER_DOCUMENTS) ||
            !strcmp(folder, MOSDESK_USER_PICTURES) ||
            !strcmp(folder, MOSDESK_USER_DESKTOP))
            return true;
    }
    return path_has_prefix(path, "0:/programs/mosWM") ||
           path_has_prefix(path, "0:/programs/mosdesk") ||
           path_has_prefix(path, "0:/services/mosWM.service");
}

static bool fs_exists(const char* path) {
    return mos_syscall3(SYS_EXISTS, (uint64_t)(uintptr_t)path, 0, 0) == 1u;
}

static bool fs_is_directory(const char* path) {
    return mos_syscall3(SYS_IS_DIR, (uint64_t)(uintptr_t)path, 0, 0) == 1u;
}

static bool fs_copy_file(const char* source, const char* target) {
    syscall_file_metadata_t metadata;
    memset(&metadata, 0, sizeof(metadata));
    bool has_metadata = mos_syscall3(SYS_GET_METADATA,
        (uint64_t)(uintptr_t)source, (uint64_t)(uintptr_t)&metadata, 0) ==
        SYS_SUCCESS;
    long input = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)source,
                                    SYS_O_RDONLY, 0);
    if (input < 0) return false;
    long remaining = (long)mos_syscall3(SYS_SIZE, (uint64_t)input, 0, 0);
    uint8_t* chunk = (uint8_t*)wm_malloc(FILE_COPY_CHUNK);
    long output = -1;
    bool ok = remaining >= 0 && chunk &&
        mos_syscall3(SYS_CREATE, (uint64_t)(uintptr_t)target,
            (uint64_t)(uintptr_t)(has_metadata && metadata.filetype[0]
                ? metadata.filetype : "binary"),
            (uint64_t)(uintptr_t)(has_metadata && metadata.fileformat[0]
                ? metadata.fileformat : "bin")) == SYS_SUCCESS;
    if (ok) {
        output = (long)mos_syscall3(SYS_OPEN, (uint64_t)(uintptr_t)target,
                                    SYS_O_RDWR, 0);
        ok = output >= 0;
    }
    while (ok && remaining > 0) {
        size_t want = (size_t)remaining > FILE_COPY_CHUNK
            ? FILE_COPY_CHUNK : (size_t)remaining;
        long got = (long)mos_syscall3(SYS_READ, (uint64_t)input,
            (uint64_t)(uintptr_t)chunk, want);
        if (got <= 0 ||
            (long)mos_syscall3(SYS_FWRITE, (uint64_t)output,
                (uint64_t)(uintptr_t)chunk, (uint64_t)got) != got) {
            ok = false;
            break;
        }
        remaining -= got;
    }
    if (output >= 0) mos_syscall3(SYS_CLOSE, (uint64_t)output, 0, 0);
    mos_syscall3(SYS_CLOSE, (uint64_t)input, 0, 0);
    wm_free(chunk);
    if (!ok && output >= 0)
        mos_syscall3(SYS_DELETE, (uint64_t)(uintptr_t)target, 0, 0);
    return ok;
}

/* Directory listings live on the heap: the user stack is only 64 KiB. */
static syscall_dirent_t* fs_list(const char* path, uint32_t* count) {
    syscall_dirent_t* entries = (syscall_dirent_t*)wm_malloc(
        sizeof(syscall_dirent_t) * DESKTOP_DIR_ENTRIES);
    *count = 0;
    if (!entries) return NULL;
    uint64_t result = mos_syscall3(SYS_LISTDIR, (uint64_t)(uintptr_t)path,
        (uint64_t)(uintptr_t)entries, DESKTOP_DIR_ENTRIES);
    if ((int64_t)result < 0) {
        wm_free(entries);
        return NULL;
    }
    *count = result > DESKTOP_DIR_ENTRIES
        ? DESKTOP_DIR_ENTRIES : (uint32_t)result;
    return entries;
}

static bool fs_delete_tree(const char* path, uint32_t depth) {
    if (!fs_is_directory(path))
        return mos_syscall3(SYS_DELETE, (uint64_t)(uintptr_t)path, 0, 0) ==
               SYS_SUCCESS;
    if (depth >= FILE_TREE_MAX_DEPTH) return false;
    uint32_t count;
    syscall_dirent_t* entries = fs_list(path, &count);
    if (!entries) return false;
    bool ok = true;
    for (uint32_t i = 0; i < count && ok; i++) {
        char child[BROWSER_PATH_SIZE];
        ok = path_join(child, sizeof(child), path, entries[i].name) &&
             fs_delete_tree(child, depth + 1u);
    }
    wm_free(entries);
    return ok && mos_syscall3(SYS_RMDIR, (uint64_t)(uintptr_t)path, 0, 0) ==
                 SYS_SUCCESS;
}

static bool fs_copy_tree(const char* source, const char* target,
                         uint32_t depth) {
    if (!fs_is_directory(source)) return fs_copy_file(source, target);
    if (depth >= FILE_TREE_MAX_DEPTH || path_has_prefix(target, source) ||
        mos_syscall3(SYS_MKDIR, (uint64_t)(uintptr_t)target, 0, 0) !=
            SYS_SUCCESS)
        return false;
    uint32_t count;
    syscall_dirent_t* entries = fs_list(source, &count);
    if (!entries) return false;
    bool ok = true;
    for (uint32_t i = 0; i < count && ok; i++) {
        char from[BROWSER_PATH_SIZE];
        char to[BROWSER_PATH_SIZE];
        ok = path_join(from, sizeof(from), source, entries[i].name) &&
             path_join(to, sizeof(to), target, entries[i].name) &&
             fs_copy_tree(from, to, depth + 1u);
    }
    wm_free(entries);
    return ok;
}

/* MinimaFS has no rename call, so a rename is a copy followed by a delete. */
static bool fs_rename(const char* source, const char* target) {
    if (!fs_copy_tree(source, target, 0)) {
        if (fs_exists(target)) fs_delete_tree(target, 0);
        return false;
    }
    return fs_delete_tree(source, 0);
}

/* "notes.txt" -> "notes copy.txt", then "notes copy 2.txt" ... */
static bool unique_copy_path(char* output, size_t capacity,
                             const char* directory, const char* name) {
    if (path_join(output, capacity, directory, name) && !fs_exists(output))
        return true;
    size_t length = strlen(name);
    size_t stem = length;
    for (size_t i = length; i > 1u; i--) {
        if (name[i - 1u] == '.') {
            stem = i - 1u;
            break;
        }
    }
    for (uint32_t attempt = 1u; attempt <= 9u; attempt++) {
        char candidate[SYSCALL_DIRENT_NAME_SIZE];
        size_t used = 0;
        if (stem + 8u + (length - stem) >= sizeof(candidate)) return false;
        memcpy(candidate, name, stem);
        used = stem;
        memcpy(candidate + used, " copy", 5u);
        used += 5u;
        if (attempt > 1u) {
            candidate[used++] = ' ';
            candidate[used++] = (char)('0' + attempt);
        }
        memcpy(candidate + used, name + stem, length - stem + 1u);
        if (path_join(output, capacity, directory, candidate) &&
            !fs_exists(output))
            return true;
    }
    return false;
}

static moswm_file_icon_t icon_for_entry(uint32_t type, const char* name) {
    static const struct {
        const char* extension;
        moswm_file_icon_t icon;
    } known[] = {
        {".run", MOSWM_ICON_APP}, {".qoi", MOSWM_ICON_IMAGE},
        {".bmp", MOSWM_ICON_IMAGE}, {".png", MOSWM_ICON_IMAGE},
        {".jpg", MOSWM_ICON_IMAGE}, {".jpeg", MOSWM_ICON_IMAGE},
        {".gif", MOSWM_ICON_IMAGE}, {".ico", MOSWM_ICON_IMAGE},
        {".thm", MOSWM_ICON_IMAGE}, {".wav", MOSWM_ICON_AUDIO},
        {".mp3", MOSWM_ICON_AUDIO}, {".adi", MOSWM_ICON_AUDIO}, {".mp4", MOSWM_ICON_VIDEO},
        {".vid", MOSWM_ICON_VIDEO}, {".img", MOSWM_ICON_IMAGE},
        {".txt", MOSWM_ICON_TEXT}, {".md", MOSWM_ICON_TEXT},
        {".log", MOSWM_ICON_TEXT}, {".otf", MOSWM_ICON_TEXT},
        {".ttf", MOSWM_ICON_TEXT}, {".font", MOSWM_ICON_TEXT},
        {".pdf", MOSWM_ICON_PDF}, {".mpkg", MOSWM_ICON_ARCHIVE},
        {".pkg", MOSWM_ICON_ARCHIVE}, {".zip", MOSWM_ICON_ARCHIVE},
        {".tar", MOSWM_ICON_ARCHIVE}, {".gz", MOSWM_ICON_ARCHIVE}, {".tgz", MOSWM_ICON_ARCHIVE},
        {".slib", MOSWM_ICON_ARCHIVE}, {".c", MOSWM_ICON_CODE},
        {".h", MOSWM_ICON_CODE}, {".sh", MOSWM_ICON_TERMINAL},
        {".py", MOSWM_ICON_CODE}, {".cpp", MOSWM_ICON_CODE},
        {".hpp", MOSWM_ICON_CODE}, {".lua", MOSWM_ICON_CODE},
        {".js", MOSWM_ICON_CODE}, {".json", MOSWM_ICON_CODE},
        {".mk", MOSWM_ICON_CODE}, {".fgsl", MOSWM_ICON_CODE},
        {".s", MOSWM_ICON_CODE}, {".asm", MOSWM_ICON_CODE},
        {".service", MOSWM_ICON_SETTINGS},
        {".cfg", MOSWM_ICON_SETTINGS}, {".dat", MOSWM_ICON_SETTINGS},
        {".conf", MOSWM_ICON_SETTINGS},
        {".desc", MOSWM_ICON_SETTINGS}, {".cur", MOSWM_ICON_POINTER},
        {".ani", MOSWM_ICON_POINTER}, {SHORTCUT_EXTENSION, MOSWM_ICON_APP}
    };
    if (type == SYSCALL_DIRENT_TYPE_DIR) return MOSWM_ICON_FOLDER;
    if (!strcmp(name, "Makefile") || !strcmp(name, "makefile"))
        return MOSWM_ICON_CODE;
    for (uint32_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if (name_has_extension(name, known[i].extension))
            return known[i].icon;
    return type == SYSCALL_DIRENT_TYPE_EXECUTABLE
        ? MOSWM_ICON_APP : MOSWM_ICON_DOCUMENT;
}

static const char* kind_for_icon(moswm_file_icon_t icon) {
    switch (icon) {
        case MOSWM_ICON_FOLDER: return "Folder";
        case MOSWM_ICON_APP: return "Application";
        case MOSWM_ICON_IMAGE: return "Image";
        case MOSWM_ICON_AUDIO: return "Audio";
        case MOSWM_ICON_VIDEO: return "Video";
        case MOSWM_ICON_TEXT: return "Text";
        case MOSWM_ICON_PDF: return "PDF";
        case MOSWM_ICON_ARCHIVE: return "Package";
        case MOSWM_ICON_CODE: return "Source";
        case MOSWM_ICON_TERMINAL: return "Script";
        case MOSWM_ICON_SETTINGS: return "Settings";
        case MOSWM_ICON_POINTER: return "Cursor";
        default: return "File";
    }
}

/* ------------------------------------------------------------ File Browser */

/* Layout, in Files content coordinates:
 *   toolbar (back, forward, up, refresh, new folder, breadcrumb path)
 *   places sidebar on the left when the window is wide enough
 *   column header (Name / Kind / Size / Modified, click to sort)
 *   the list, a scrollbar, and the status bar. */
#define BROWSER_SIDEBAR_WIDTH 164
#define BROWSER_COLUMNS_HEIGHT 26u
#define BROWSER_HISTORY 16u
#define BROWSER_MAX_PLACES 14u
#define BROWSER_MAX_CRUMBS 12u
#define BROWSER_FILTER_SIZE 48u

enum { BROWSER_SORT_NAME, BROWSER_SORT_KIND, BROWSER_SORT_SIZE,
       BROWSER_SORT_MODIFIED };

typedef struct {
    char label[24];
    char path[BROWSER_PATH_SIZE];
    moswm_file_icon_t icon;
    bool section_before;        /* "Drives" heading above it */
} browser_place_t;

static uint16_t browser_view[BROWSER_MAX_ENTRIES];
static uint32_t browser_view_count;
static uint32_t browser_sizes[BROWSER_MAX_ENTRIES];     /* UINT32_MAX: none */
static char browser_changed[BROWSER_MAX_ENTRIES][20];
static char browser_back[BROWSER_HISTORY][BROWSER_PATH_SIZE];
static char browser_forward[BROWSER_HISTORY][BROWSER_PATH_SIZE];
static uint32_t browser_back_count, browser_forward_count;
static browser_place_t browser_places[BROWSER_MAX_PLACES];
static uint32_t browser_place_count;
static uint32_t browser_place_hover = UINT32_MAX;
static int32_t browser_crumb_x[BROWSER_MAX_CRUMBS];
static int32_t browser_crumb_w[BROWSER_MAX_CRUMBS];
static uint32_t browser_crumb_len[BROWSER_MAX_CRUMBS];  /* path prefix */
static uint32_t browser_crumb_count;
static uint32_t browser_crumb_hover = UINT32_MAX;
static uint32_t browser_column_hover = UINT32_MAX;
static uint32_t browser_sort = BROWSER_SORT_NAME;
static bool browser_sort_descending;
static bool browser_show_hidden;
static char browser_filter[BROWSER_FILTER_SIZE];
static bool browser_clipboard_cut;
static bool browser_scroll_dragging;
static int32_t browser_scroll_grab;

static bool browser_focused(void) {
    return browser_window_id && focused_id == browser_window_id;
}

static const syscall_dirent_t* browser_entry(uint32_t view_index) {
    return &browser_entries[browser_view[view_index]];
}

static void browser_note(const char* message, bool is_error) {
    size_t length = strlen(message);
    if (length >= sizeof(browser_message))
        length = sizeof(browser_message) - 1u;
    memcpy(browser_message, message, length);
    browser_message[length] = '\0';
    browser_message_is_error = is_error;
    browser_generation++;
}

static int32_t browser_sidebar_width(void) {
    return browser_width >= 560u ? BROWSER_SIDEBAR_WIDTH : 0;
}

static int32_t browser_list_top(void) {
    return (int32_t)(BROWSER_HEADER_HEIGHT + BROWSER_COLUMNS_HEIGHT);
}

static uint32_t browser_visible_rows(uint32_t height) {
    uint32_t top = BROWSER_HEADER_HEIGHT + BROWSER_COLUMNS_HEIGHT;
    return height > top + BROWSER_FOOTER_HEIGHT + 4u
        ? (height - top - BROWSER_FOOTER_HEIGHT - 4u) / BROWSER_ROW_HEIGHT
        : 0u;
}

static uint32_t browser_max_scroll(void) {
    uint32_t rows = browser_visible_rows(browser_height);
    return browser_view_count > rows ? browser_view_count - rows : 0u;
}

static int compare_names(const char* a, const char* b) {
    for (;; a++, b++) {
        char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (ca != cb) return ca < cb ? -1 : 1;
        if (!ca) return 0;
    }
}

/* Case-insensitive "does name contain needle". */
static bool name_contains(const char* name, const char* needle) {
    if (!needle[0]) return true;
    for (; *name; name++) {
        const char* a = name;
        const char* b = needle;
        while (*a && *b) {
            char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
            char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
            if (ca != cb) break;
            a++;
            b++;
        }
        if (!*b) return true;
    }
    return false;
}

static const char* name_extension(const char* name) {
    const char* dot = NULL;
    for (const char* p = name; *p; p++)
        if (*p == '.') dot = p;
    return dot && dot != name ? dot : "";
}

/* Folders first, then by the chosen column; ties by name. */
static int browser_compare(uint32_t a, uint32_t b) {
    const syscall_dirent_t* ea = &browser_entries[a];
    const syscall_dirent_t* eb = &browser_entries[b];
    bool da = ea->type == SYSCALL_DIRENT_TYPE_DIR;
    bool db = eb->type == SYSCALL_DIRENT_TYPE_DIR;
    if (da != db) return da ? -1 : 1;
    int order = 0;
    if (browser_sort == BROWSER_SORT_KIND) {
        order = compare_names(name_extension(ea->name),
                              name_extension(eb->name));
    } else if (browser_sort == BROWSER_SORT_SIZE) {
        uint32_t sa = browser_sizes[a] == UINT32_MAX ? 0u : browser_sizes[a];
        uint32_t sb = browser_sizes[b] == UINT32_MAX ? 0u : browser_sizes[b];
        order = sa < sb ? -1 : sa > sb ? 1 : 0;
    } else if (browser_sort == BROWSER_SORT_MODIFIED) {
        order = strcmp(browser_changed[a], browser_changed[b]);
    }
    if (!order) order = compare_names(ea->name, eb->name);
    return browser_sort_descending ? -order : order;
}

/* Rebuilds the shown list from the folder listing: hidden entries and the
 * type-to-filter text, then the sort order. Keeps the selected entry. */
static void browser_rebuild_view(void) {
    uint32_t keep = browser_selected < browser_view_count
        ? browser_view[browser_selected] : UINT32_MAX;
    browser_view_count = 0;
    for (uint32_t i = 0; i < browser_entry_count; i++) {
        if (browser_entries[i].hidden && !browser_show_hidden) continue;
        if (!name_contains(browser_entries[i].name, browser_filter)) continue;
        browser_view[browser_view_count++] = (uint16_t)i;
    }
    for (uint32_t i = 1; i < browser_view_count; i++) {
        uint16_t moving = browser_view[i];
        uint32_t slot = i;
        while (slot > 0 && browser_compare(browser_view[slot - 1u], moving) > 0) {
            browser_view[slot] = browser_view[slot - 1u];
            slot--;
        }
        browser_view[slot] = moving;
    }
    browser_selected = UINT32_MAX;
    for (uint32_t i = 0; i < browser_view_count && keep != UINT32_MAX; i++)
        if (browser_view[i] == keep) browser_selected = i;
    if (browser_filter[0] && browser_selected == UINT32_MAX &&
        browser_view_count)
        browser_selected = 0;
    if (browser_scroll > browser_max_scroll())
        browser_scroll = browser_max_scroll();
    browser_generation++;
}

/* Keeps the selected row on screen. */
static void browser_reveal_selected(void) {
    uint32_t rows = browser_visible_rows(browser_height);
    if (browser_selected == UINT32_MAX || !rows) return;
    if (browser_selected < browser_scroll) browser_scroll = browser_selected;
    if (browser_selected >= browser_scroll + rows)
        browser_scroll = browser_selected - rows + 1u;
    browser_generation++;
}

/* Copies "YYYY-MM-DD HH:MM" out of a metadata date, whatever separators it
 * uses; other text is kept as it is, cut to fit. */
static void short_date(char* output, size_t capacity, const char* date) {
    size_t used = 0;
    for (const char* p = date; *p && used + 1u < capacity && used < 16u; p++) {
        char c = *p == 'T' ? ' ' : *p;
        if (c < 32 || c > 126) break;
        output[used++] = c;
    }
    output[used] = '\0';
}

static void browser_refresh_directory(void) {
    browser_entry_count = 0;
    browser_view_count = 0;
    browser_selected = UINT32_MAX;
    browser_scroll = 0;
    browser_generation++;
    uint64_t result = mos_syscall3(SYS_LISTDIR,
        (uint64_t)(uintptr_t)browser_path,
        (uint64_t)(uintptr_t)browser_entries, BROWSER_MAX_ENTRIES);
    if ((int64_t)result < 0) {
        browser_note("Unable to list this folder", true);
        return;
    }
    browser_entry_count = result > BROWSER_MAX_ENTRIES
        ? BROWSER_MAX_ENTRIES : (uint32_t)result;
    for (uint32_t i = 0; i < browser_entry_count; i++) {
        browser_sizes[i] = UINT32_MAX;
        browser_changed[i][0] = '\0';
        if (browser_entries[i].type == SYSCALL_DIRENT_TYPE_DIR) continue;
        char path[BROWSER_PATH_SIZE];
        syscall_file_metadata_t metadata;
        memset(&metadata, 0, sizeof(metadata));
        if (path_join(path, sizeof(path), browser_path,
                      browser_entries[i].name) &&
            mos_syscall3(SYS_GET_METADATA, (uint64_t)(uintptr_t)path,
                (uint64_t)(uintptr_t)&metadata, 0) == SYS_SUCCESS) {
            browser_sizes[i] = metadata.data_length;
            short_date(browser_changed[i], sizeof(browser_changed[i]),
                       metadata.last_changed);
        }
    }
    browser_message[0] = '\0';
    browser_rebuild_view();
    if (result > BROWSER_MAX_ENTRIES)
        browser_note("Only the first 512 items are shown", false);
}

static void browser_select_name(const char* name) {
    for (uint32_t i = 0; i < browser_view_count; i++) {
        if (strcmp(browser_entry(i)->name, name)) continue;
        browser_selected = i;
        browser_reveal_selected();
        break;
    }
    browser_generation++;
}

static void browser_close(void) {
    if (browser_window_id) mos_window_close(browser_window_id);
    browser_window_id = 0;
    wm_free(browser_pixels);
    browser_pixels = NULL;
    browser_width = 0;
    browser_height = 0;
    browser_entry_count = 0;
    browser_view_count = 0;
    browser_selected = UINT32_MAX;
    browser_drawn_signature = 0;
    browser_back_count = browser_forward_count = 0;
    browser_filter[0] = '\0';
    browser_scroll_dragging = false;
    last_click_valid = false;
}

static void set_wallpaper_image(const char* path) {
    if (strlen(path) >= MOSDESK_WALLPAPER_PATH_SIZE) {
        browser_note("Wallpaper path is too long", true);
        return;
    }
    mosdesk_settings_t next = desktop_settings;
    memset(next.wallpaper_path, 0, sizeof(next.wallpaper_path));
    memcpy(next.wallpaper_path, path, strlen(path));
    if (!mosdesk_settings_save(&next)) {
        browser_note("Unable to save wallpaper settings", true);
        return;
    }
    desktop_settings = next;
    load_wallpaper_image(desktop_settings.wallpaper_path);
    painted_wallpaper_style = UINT32_MAX;
    browser_note(wallpaper_source ? "Wallpaper changed"
                                  : "Wallpaper image could not be loaded",
                 !wallpaper_source);
}

static void browser_add_place(const char* label, const char* path,
                              moswm_file_icon_t icon, bool section_before) {
    if (browser_place_count >= BROWSER_MAX_PLACES ||
        strlen(path) >= BROWSER_PATH_SIZE || !fs_is_directory(path))
        return;
    browser_place_t* place = &browser_places[browser_place_count++];
    size_t length = strlen(label);
    if (length >= sizeof(place->label)) length = sizeof(place->label) - 1u;
    memcpy(place->label, label, length);
    place->label[length] = '\0';
    strcpy(place->path, path);
    place->icon = icon;
    place->section_before = section_before;
}

/* The sidebar: the home folder and its standard folders that exist, then
 * the system drive, its programs and any other drive that answers. */
static void browser_find_places(void) {
    static const struct {
        const char* name;
        moswm_file_icon_t icon;
    } standard[] = {
        {"Desktop", MOSWM_ICON_DESKTOP}, {"Documents", MOSWM_ICON_DOCUMENT},
        {"Downloads", MOSWM_ICON_ARCHIVE}, {"Pictures", MOSWM_ICON_IMAGE},
        {"Music", MOSWM_ICON_AUDIO}, {"Videos", MOSWM_ICON_VIDEO},
        {"Projects", MOSWM_ICON_CODE}
    };
    browser_place_count = 0;
    browser_add_place("Home", user_home, MOSWM_ICON_HOME, false);
    for (uint32_t i = 0; i < sizeof(standard) / sizeof(standard[0]); i++) {
        char path[BROWSER_PATH_SIZE];
        if (path_join(path, sizeof(path), user_home, standard[i].name))
            browser_add_place(standard[i].name, path, standard[i].icon,
                              false);
    }
    browser_add_place("System (0:)", "0:/", MOSWM_ICON_COMPUTER, true);
    browser_add_place("Programs", "0:/programs", MOSWM_ICON_APP, false);
    for (char drive = '1'; drive <= '3'; drive++) {
        char path[4] = {drive, ':', '/', '\0'};
        char label[12] = "Disk (x:)";
        label[6] = drive;
        browser_add_place(label, path, MOSWM_ICON_DRIVE, false);
    }
}

static void history_push(char stack[][BROWSER_PATH_SIZE], uint32_t* count,
                         const char* path) {
    if (*count == BROWSER_HISTORY) {
        for (uint32_t i = 1; i < BROWSER_HISTORY; i++)
            strcpy(stack[i - 1u], stack[i]);
        (*count)--;
    }
    strcpy(stack[(*count)++], path);
}

static void browser_open(const char* path) {
    if (!path || strlen(path) >= sizeof(browser_path) ||
        mos_syscall3(SYS_IS_DIR, (uint64_t)(uintptr_t)path, 0, 0) != 1u) {
        strcpy(status_message, "Folder is unavailable");
        return;
    }
    /* Going somewhere new from an open window can be undone with Back. */
    if (browser_window_id && strcmp(browser_path, path)) {
        history_push(browser_back, &browser_back_count, browser_path);
        browser_forward_count = 0;
    }
    memcpy(browser_path, path, strlen(path) + 1u);
    browser_filter[0] = '\0';
    browser_refresh_directory();
    browser_find_places();
    if (!browser_window_id) {
        uint32_t desk_w = (uint32_t)desk_width();
        uint32_t desk_h = (uint32_t)(panel_top() - desk.top);
        uint32_t width = desk_w > 860u ? 820u : desk_w - 36u;
        uint32_t height = desk_h > 580u ? 540u : desk_h - 36u;
        if (width < 240u) width = desk_w - 36u;
        if (height < 96u) height = 96u;
        uint32_t x = (uint32_t)desk.left + (desk_w - width) / 2u;
        uint32_t y = (uint32_t)desk.top + (desk_h - height) / 2u;
        browser_window_id = mos_window_create(0, x, y, width, height,
                                               "Files");
        if (!browser_window_id) {
            strcpy(status_message, "Unable to open Files");
            return;
        }
        browser_width = width;
        browser_height = height;
        browser_drawn_signature = 0;
        browser_back_count = browser_forward_count = 0;
        browser_pixels = (uint32_t*)wm_malloc(
            (size_t)width * height * sizeof(uint32_t));
        if (!browser_pixels) {
            browser_close();
            strcpy(status_message, "Unable to allocate Files");
            return;
        }
        syscall_window_style_t style = {
            .title_bar = 0xFF263945u,
            .title_text = 0xFFF4F7F8u,
            .close_button = 0xFF263945u,
            .minimize_button = 0xFF263945u,
            .maximize_button = 0xFF263945u,
            .close_icon = 0xFFF4F7F8u,
            .minimize_icon = 0xFFF4F7F8u,
            .maximize_icon = 0xFFF4F7F8u,
            .border = 0xFF536773u,
            .content_background = 0xFFF3F5F6u
        };
        if (mos_window_set_resizable(browser_window_id, true) != SYS_SUCCESS ||
            mos_window_set_style(browser_window_id, style) != SYS_SUCCESS) {
            browser_close();
            strcpy(status_message, "Unable to configure Files");
            return;
        }
    }
    syscall_window_info_t info;
    if (mos_window_get_info(browser_window_id, &info) == SYS_SUCCESS) {
        if (info.flags & SYSCALL_WINDOW_MINIMIZED) {
            cached_window_t* entry = cache_for(browser_window_id);
            if (entry && set_window_mode(&info, entry, MODE_NORMAL))
                post_simple_event(browser_window_id,
                                  SYSCALL_WINDOW_EVENT_RESTORED);
        }
        focus_window(&info);
    } else {
        strcpy(status_message, "Unable to focus Files");
    }
}

/* Back and Forward: open a remembered folder without recording it again. */
static void browser_history_go(bool forward) {
    char (*from)[BROWSER_PATH_SIZE] = forward ? browser_forward : browser_back;
    uint32_t* from_count = forward ? &browser_forward_count
                                   : &browser_back_count;
    while (*from_count) {
        char target[BROWSER_PATH_SIZE];
        strcpy(target, from[--*from_count]);
        if (!fs_is_directory(target)) continue;     /* deleted since */
        char previous[BROWSER_PATH_SIZE];
        strcpy(previous, browser_path);
        if (forward) history_push(browser_back, &browser_back_count, previous);
        else history_push(browser_forward, &browser_forward_count, previous);
        strcpy(browser_path, target);
        browser_filter[0] = '\0';
        browser_refresh_directory();
        /* Coming back up out of a folder selects it. */
        if (path_has_prefix(previous, target) && strcmp(previous, target)) {
            const char* rest = previous + strlen(target);
            if (*rest == '/') rest++;
            char name[SYSCALL_DIRENT_NAME_SIZE];
            size_t n = 0;
            while (rest[n] && rest[n] != '/' && n + 1u < sizeof(name)) {
                name[n] = rest[n];
                n++;
            }
            name[n] = '\0';
            browser_select_name(name);
        }
        return;
    }
}

static void browser_go_up(void) {
    if (!strcmp(browser_path, "0:/") ||
        (browser_path[1] == ':' && !strcmp(browser_path + 2, "/")))
        return;
    char previous[SYSCALL_DIRENT_NAME_SIZE];
    const char* name = path_name(browser_path);
    size_t name_length = strlen(name);
    if (name_length >= sizeof(previous)) name_length = sizeof(previous) - 1u;
    memcpy(previous, name, name_length);
    previous[name_length] = '\0';
    char parent[BROWSER_PATH_SIZE];
    if (!path_parent(parent, sizeof(parent), browser_path))
        strcpy(parent, "0:/");
    browser_open(parent);
    browser_select_name(previous);
}

static void format_count(char* output, uint32_t count, const char* noun) {
    char digits[12];
    uint32_t length = 0;
    do {
        digits[length++] = (char)('0' + count % 10u);
        count /= 10u;
    } while (count);
    uint32_t used = 0;
    while (length) output[used++] = digits[--length];
    output[used++] = ' ';
    while (*noun) output[used++] = *noun++;
    output[used] = '\0';
}

/* "12 KB", "3.4 MB", "980 B". */
static void format_size(char* output, uint32_t bytes) {
    static const char* const units[] = {" B", " KB", " MB", " GB"};
    uint32_t unit = 0;
    uint64_t tenths = (uint64_t)bytes * 10u;
    while (tenths >= 10240u && unit < 3u) {
        tenths /= 1024u;
        unit++;
    }
    char digits[16];
    uint32_t n = 0;
    uint64_t whole = tenths / 10u;
    do {
        digits[n++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole);
    uint32_t used = 0;
    while (n) output[used++] = digits[--n];
    if (unit && tenths < 100u) {
        output[used++] = '.';
        output[used++] = (char)('0' + tenths % 10u);
    }
    strcpy(output + used, units[unit]);
}

static int32_t browser_tool_x(uint32_t index) {
    /* back, forward, up | refresh, new folder */
    return 8 + (int32_t)index * 34 + (index >= 3u ? 10 : 0);
}

static bool browser_tool_enabled(uint32_t index) {
    if (index == 0u) return browser_back_count != 0u;
    if (index == 1u) return browser_forward_count != 0u;
    if (index == 2u) return strcmp(browser_path + 1, ":/") != 0;
    return true;
}

/* A two-pixel chevron pointing left or right, centred on (cx, cy). */
static void draw_chevron(int32_t cx, int32_t cy, bool right, uint32_t color) {
    for (int32_t t = 0; t < 2; t++) {
        int32_t tip = right ? cx + 3 - t : cx - 3 + t;
        int32_t tail = right ? cx - 3 - t : cx + 3 + t;
        draw_wallpaper_line(tail, cy - 6, tip, cy, color);
        draw_wallpaper_line(tip, cy, tail, cy + 6, color);
    }
}

/* Column positions for a list area [left, right). Hidden columns get 0. */
typedef struct {
    int32_t name, kind, size, changed, right;
} browser_columns_t;

static browser_columns_t browser_columns(void) {
    browser_columns_t c;
    bool scrollable = browser_view_count >
                      browser_visible_rows(browser_height);
    c.right = (int32_t)browser_width - (scrollable ? 18 : 8);
    c.name = browser_sidebar_width() + 8;
    int32_t room = c.right - c.name;
    int32_t x = c.right;
    c.changed = room >= 620 ? (x -= 132) : 0;
    c.size = room >= 360 ? (x -= 78) : 0;
    c.kind = room >= 470 ? (x -= 104) : 0;
    return c;
}

/* Lays out the clickable path in the toolbar, last folders first. */
static void browser_layout_crumbs(int32_t field_x, int32_t field_width) {
    uint32_t starts[BROWSER_MAX_CRUMBS], lengths[BROWSER_MAX_CRUMBS];
    uint32_t count = 0;
    size_t length = strlen(browser_path);
    /* "0:" is the first crumb, then every folder name. */
    uint32_t i = 0;
    while (i < length && count < BROWSER_MAX_CRUMBS) {
        uint32_t start = i;
        while (i < length && browser_path[i] != '/') i++;
        if (i > start) {
            starts[count] = start;
            lengths[count] = i - start;
            count++;
        }
        i++;
    }
    browser_crumb_count = 0;
    int32_t x = field_x + 30;
    int32_t limit = field_x + field_width - 8;
    /* Drop leading crumbs until the rest fits. */
    uint32_t first = 0;
    for (;;) {
        int32_t total = 0;
        for (uint32_t c = first; c < count; c++) {
            char name[SYSCALL_DIRENT_NAME_SIZE];
            uint32_t n = lengths[c] < sizeof(name) - 1u ? lengths[c]
                                                        : sizeof(name) - 1u;
            memcpy(name, browser_path + starts[c], n);
            name[n] = '\0';
            total += (int32_t)moswm_text_width(name, 1u) + 22;
        }
        if (x + total <= limit || first + 1u >= count) break;
        first++;
    }
    if (first) x += 18;                     /* room for "..." */
    for (uint32_t c = first; c < count; c++) {
        char name[SYSCALL_DIRENT_NAME_SIZE];
        uint32_t n = lengths[c] < sizeof(name) - 1u ? lengths[c]
                                                    : sizeof(name) - 1u;
        memcpy(name, browser_path + starts[c], n);
        name[n] = '\0';
        int32_t w = (int32_t)moswm_text_width(name, 1u) + 12;
        if (x + w > limit) w = limit - x;
        if (w < 16) break;
        uint32_t k = browser_crumb_count++;
        browser_crumb_x[k] = x;
        browser_crumb_w[k] = w;
        browser_crumb_len[k] = starts[c] + lengths[c];
        x += w + 10;
    }
}

/* Files gets its input straight from mosWM, so nothing else reads the events
 * the kernel queues for its window. Left there they fill the queue, and a
 * window with a full queue could not lose the focus or be resized. */
static void browser_drain_events(void) {
    syscall_window_event_t event;
    for (uint32_t i = 0; browser_window_id && i < 64u; i++)
        if (mos_window_next_event(browser_window_id, &event) != SYS_SUCCESS)
            break;
}

/* Repaints the Files window only when something it shows has changed. */
static void browser_render(void) {
    if (!browser_window_id || !browser_pixels) return;
    syscall_window_info_t info;
    if (mos_window_get_info(browser_window_id, &info) != SYS_SUCCESS) {
        strcpy(status_message, "Files window is unavailable");
        browser_close();
        return;
    }
    if (info.width != browser_width || info.height != browser_height) {
        size_t bytes = (size_t)info.width * info.height * sizeof(uint32_t);
        uint32_t* resized = (uint32_t*)wm_malloc(bytes);
        if (!resized) {
            strcpy(status_message, "Unable to resize Files");
            return;
        }
        wm_free(browser_pixels);
        browser_pixels = resized;
        browser_width = info.width;
        browser_height = info.height;
    }
    uint32_t visible_rows = browser_visible_rows(browser_height);
    uint32_t max_scroll = browser_max_scroll();
    if (browser_scroll > max_scroll) browser_scroll = max_scroll;

    uint64_t signature = 0xCBF29CE484222325ull;
    signature = hash_u64(signature, browser_generation);
    signature = hash_u64(signature, ((uint64_t)browser_width << 32) |
                                    browser_height);
    signature = hash_u64(signature, ((uint64_t)browser_selected << 32) |
                                    browser_scroll);
    signature = hash_u64(signature, ((uint64_t)browser_hover << 32) |
                                    browser_tool_hover);
    signature = hash_u64(signature, ((uint64_t)browser_place_hover << 32) |
                                    browser_crumb_hover);
    signature = hash_u64(signature, ((uint64_t)browser_column_hover << 32) |
                                    (browser_focused() ? 1u : 0u));
    signature = hash_u64(signature, accent_color);
    signature = hash_text(signature, clipboard_path);
    if (signature == browser_drawn_signature) return;
    browser_drawn_signature = signature;

    uint32_t* screen_canvas = canvas;
    uint32_t screen_width = display.width;
    uint32_t screen_height = display.height;
    canvas = browser_pixels;
    display.width = browser_width;
    display.height = browser_height;
    int32_t width = (int32_t)browser_width;
    int32_t height = (int32_t)browser_height;
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    uint32_t accent_soft = 0x30000000u | (accent & 0x00FFFFFFu);
    fill_rect(0, 0, width, height, 0xFFFBFCFDu);

    /* Toolbar: navigation buttons and the clickable path. */
    fill_rect(0, 0, width, (int32_t)BROWSER_HEADER_HEIGHT, 0xFFEEF2F5u);
    fill_rect(0, (int32_t)BROWSER_HEADER_HEIGHT - 1, width, 1, 0xFFD5DCE1u);
    for (uint32_t i = 0; i < BROWSER_TOOL_COUNT; i++) {
        int32_t x = browser_tool_x(i);
        bool enabled = browser_tool_enabled(i);
        if (browser_tool_hover == i && enabled)
            fill_rounded_rect(x, 9, 32, 32, 6, 0xFFD9E5EEu);
        if (i < 2u) {
            draw_chevron(x + 16, 25, i == 1u,
                         enabled ? 0xFF3A4A55u : 0xFFB9C3CAu);
        } else {
            static const moswm_file_icon_t icons[3] = {
                MOSWM_ICON_UP, MOSWM_ICON_REFRESH, MOSWM_ICON_NEWFOLDER
            };
            moswm_draw_file_icon_sized(browser_pixels, browser_width,
                browser_height, x + 5, 14, icons[i - 2u], 22u);
            if (!enabled)
                fill_rect(x + 4, 13, 24, 24, 0xB0EEF2F5u);
        }
    }
    fill_rect(browser_tool_x(3) - 7, 15, 1, 20, 0xFFD0D8DEu);
    int32_t field_x = browser_tool_x(BROWSER_TOOL_COUNT) + 4;
    int32_t field_width = width - field_x - 10;
    browser_crumb_count = 0;
    if (field_width > 60) {
        fill_rounded_rect(field_x, 10, field_width, 30, 7, 0xFFCDD6DCu);
        fill_rounded_rect(field_x + 1, 11, field_width - 2, 28, 6,
                          0xFFFFFFFFu);
        moswm_draw_file_icon_sized(browser_pixels, browser_width,
            browser_height, field_x + 8, 16, MOSWM_ICON_FOLDER, 18u);
        browser_layout_crumbs(field_x, field_width);
        if (browser_crumb_count && browser_crumb_x[0] > field_x + 34)
            wm_text(field_x + 32, 21, "...", 0xFF7A8A95u, 0, 1u);
        for (uint32_t c = 0; c < browser_crumb_count; c++) {
            int32_t x = browser_crumb_x[c];
            bool last = c + 1u == browser_crumb_count;
            if (browser_crumb_hover == c)
                fill_rounded_rect(x, 14, browser_crumb_w[c], 22, 5,
                                  0xFFE3ECF2u);
            char name[SYSCALL_DIRENT_NAME_SIZE];
            uint32_t end = browser_crumb_len[c];
            uint32_t start = end;
            while (start > 0 && browser_path[start - 1u] != '/') start--;
            uint32_t n = end - start < sizeof(name) - 1u
                ? end - start : (uint32_t)sizeof(name) - 1u;
            memcpy(name, browser_path + start, n);
            name[n] = '\0';
            char shown[SYSCALL_DIRENT_NAME_SIZE];
            fit_text_px(shown, sizeof(shown), name, browser_crumb_w[c] - 10,
                        1u);
            wm_text(x + 6, 21, shown, last ? 0xFF1E2C35u : 0xFF51626Du, 0,
                    1u);
            if (!last)
                wm_text(x + browser_crumb_w[c] + 1, 21, "/", 0xFFA4B1BAu,
                        0, 1u);
        }
    }

    /* Places. */
    int32_t sidebar = browser_sidebar_width();
    int32_t footer_y = height - (int32_t)BROWSER_FOOTER_HEIGHT;
    if (sidebar) {
        fill_rect(0, (int32_t)BROWSER_HEADER_HEIGHT, sidebar,
                  footer_y - (int32_t)BROWSER_HEADER_HEIGHT, 0xFFF1F4F6u);
        fill_rect(sidebar - 1, (int32_t)BROWSER_HEADER_HEIGHT, 1,
                  footer_y - (int32_t)BROWSER_HEADER_HEIGHT, 0xFFDDE3E7u);
        int32_t y = (int32_t)BROWSER_HEADER_HEIGHT + 10;
        wm_text(14, y, "PLACES", 0xFF8796A0u, 0, 1u);
        y += 20;
        for (uint32_t i = 0; i < browser_place_count; i++) {
            const browser_place_t* place = &browser_places[i];
            if (place->section_before) {
                y += 8;
                wm_text(14, y, "DRIVES", 0xFF8796A0u, 0, 1u);
                y += 20;
            }
            if (y + 26 > footer_y) break;
            bool here = !strcmp(place->path, browser_path);
            if (here) {
                fill_rounded_rect(6, y, sidebar - 12, 26, 6, accent_soft);
                fill_rect(6, y + 6, 3, 14, accent);
            } else if (browser_place_hover == i) {
                fill_rounded_rect(6, y, sidebar - 12, 26, 6, 0xFFE2E9EEu);
            }
            moswm_draw_file_icon_sized(browser_pixels, browser_width,
                browser_height, 16, y + 4, place->icon, 18u);
            char label[32];
            fit_text_px(label, sizeof(label), place->label, sidebar - 54, 1u);
            wm_text(42, y + 6, label, here ? 0xFF15232Bu : 0xFF3A4A55u, 0,
                    1u);
            y += 28;
        }
    }

    /* Column header. */
    browser_columns_t col = browser_columns();
    int32_t header_y = (int32_t)BROWSER_HEADER_HEIGHT;
    fill_rect(sidebar, header_y + (int32_t)BROWSER_COLUMNS_HEIGHT - 1,
              width - sidebar, 1, 0xFFE4E9EDu);
    {
        static const char* const titles[4] = {"Name", "Kind", "Size",
                                              "Modified"};
        int32_t xs[4] = {col.name, col.kind, col.size, col.changed};
        for (uint32_t c = 0; c < 4u; c++) {
            if (c && !xs[c]) continue;
            int32_t x = xs[c];
            if (browser_column_hover == c)
                fill_rounded_rect(x - 4, header_y + 3,
                                  (int32_t)moswm_text_width(titles[c], 1u) + 24,
                                  20, 4, 0xFFEAF0F4u);
            uint32_t color = browser_sort == c ? 0xFF2B3A44u : 0xFF7A8A95u;
            wm_text(c ? x : x + 32, header_y + 7, titles[c], color, 0, 1u);
            if (browser_sort == c) {
                int32_t ax = (c ? x : x + 32) +
                             (int32_t)moswm_text_width(titles[c], 1u) + 6;
                int32_t ay = header_y + 13;
                for (int32_t k = 0; k < 4; k++) {
                    int32_t row = browser_sort_descending ? ay + 2 - k
                                                          : ay - 2 + k;
                    fill_rect(ax + 3 - k, row, 1 + 2 * k, 1, color);
                }
            }
        }
    }

    /* Entries. */
    bool scrollable = browser_view_count > visible_rows;
    int32_t list_top = browser_list_top();
    int32_t row_left = sidebar + 6;
    for (uint32_t row = 0; row < visible_rows; row++) {
        uint32_t index = browser_scroll + row;
        if (index >= browser_view_count) break;
        uint32_t raw = browser_view[index];
        const syscall_dirent_t* entry = &browser_entries[raw];
        int32_t y = list_top + 2 + (int32_t)row * (int32_t)BROWSER_ROW_HEIGHT;
        if (browser_selected == index) {
            fill_rounded_rect(row_left, y, col.right - row_left,
                              (int32_t)BROWSER_ROW_HEIGHT - 2, 6,
                              browser_focused() ? accent_soft : 0xFFE4E9EDu);
        } else if (browser_hover == index) {
            fill_rounded_rect(row_left, y, col.right - row_left,
                              (int32_t)BROWSER_ROW_HEIGHT - 2, 6,
                              0xFFEEF3F6u);
        } else if (row & 1u) {
            fill_rect(row_left, y, col.right - row_left,
                      (int32_t)BROWSER_ROW_HEIGHT - 2, 0xFFF6F8FAu);
        }
        moswm_file_icon_t icon = icon_for_entry(entry->type, entry->name);
        moswm_draw_file_icon_sized(browser_pixels, browser_width,
            browser_height, col.name + 2, y + 3, icon, 20u);
        int32_t name_right = col.kind ? col.kind : col.size ? col.size
                           : col.changed ? col.changed : col.right;
        char label[SYSCALL_DIRENT_NAME_SIZE];
        fit_text_px(label, sizeof(label), entry->name,
                    name_right - col.name - 44, 1u);
        wm_text(col.name + 32, y + 8, label,
                entry->hidden ? 0xFF8C9BA5u : 0xFF22313Bu, 0, 1u);
        if (col.kind)
            wm_text(col.kind, y + 8,
                    name_has_extension(entry->name, SHORTCUT_EXTENSION)
                        ? "Shortcut" : kind_for_icon(icon),
                    0xFF73838Eu, 0, 1u);
        if (col.size && browser_sizes[raw] != UINT32_MAX) {
            char size[20];
            format_size(size, browser_sizes[raw]);
            wm_text(col.size, y + 8, size, 0xFF73838Eu, 0, 1u);
        }
        if (col.changed && browser_changed[raw][0])
            wm_text(col.changed, y + 8, browser_changed[raw], 0xFF73838Eu, 0,
                    1u);
    }
    if (!browser_view_count && visible_rows)
        wm_text(sidebar + 20, list_top + 18,
                browser_filter[0] ? "Nothing here matches the filter"
                                  : "This folder is empty",
                0xFF7A8A95u, 0, 1u);
    if (scrollable && visible_rows) {
        int32_t track_y = list_top + 4;
        int32_t track_height = (int32_t)(visible_rows * BROWSER_ROW_HEIGHT) - 6;
        int32_t thumb_height = track_height * (int32_t)visible_rows /
                               (int32_t)browser_view_count;
        if (thumb_height < 24) thumb_height = 24;
        int32_t thumb_y = track_y + (track_height - thumb_height) *
            (int32_t)browser_scroll / (int32_t)(max_scroll ? max_scroll : 1u);
        fill_rounded_rect(width - 13, track_y, 8, track_height, 4,
                          0xFFE8EDF0u);
        fill_rounded_rect(width - 13, thumb_y, 8, thumb_height, 4,
                          browser_scroll_dragging ? 0xFF8798A4u
                                                  : 0xFFADBBC5u);
    }

    /* Status bar: counts, the filter, notes and the selected item's size. */
    fill_rect(0, footer_y, width, (int32_t)BROWSER_FOOTER_HEIGHT,
              0xFFEEF2F5u);
    fill_rect(0, footer_y, width, 1, 0xFFD5DCE1u);
    char left[96];
    left[0] = '\0';
    if (browser_message[0]) {
        strcpy(left, browser_message);
    } else if (browser_filter[0]) {
        char count[32];
        format_count(count, browser_view_count,
                     browser_view_count == 1u ? "match for \"" : "matches for \"");
        size_t used = strlen(count);
        memcpy(left, count, used + 1u);
        size_t f = strlen(browser_filter);
        if (used + f + 20u < sizeof(left)) {
            memcpy(left + used, browser_filter, f);
            strcpy(left + used + f, "\" - Esc clears");
        }
    } else {
        format_count(left, browser_view_count,
                     browser_view_count == 1u ? "item" : "items");
        if (browser_selected < browser_view_count) {
            uint32_t raw = browser_view[browser_selected];
            if (browser_sizes[raw] != UINT32_MAX) {
                char size[20];
                format_size(size, browser_sizes[raw]);
                size_t used = strlen(left);
                strcpy(left + used, ", selected ");
                strcpy(left + strlen(left), size);
            }
        }
    }
    wm_text(12, footer_y + 8, left,
            browser_message[0] && browser_message_is_error ? 0xFFB43A32u
                                                           : 0xFF56666Fu,
            0, 1u);
    if (browser_width >= 470u) {
        const char* note = clipboard_path[0]
            ? (browser_clipboard_cut ? "Cut - Ctrl+V moves it here"
                                     : "Copied - Ctrl+V pastes")
            : browser_show_hidden ? "Showing hidden files (Ctrl+H)"
                                  : "Type to filter";
        wm_text(width - 12 - (int32_t)moswm_text_width(note, 1u),
                footer_y + 8, note, 0xFF8796A0u, 0, 1u);
    }

    canvas = screen_canvas;
    display.width = screen_width;
    display.height = screen_height;
    if (mos_window_present(browser_window_id, browser_pixels,
            browser_width * sizeof(uint32_t), 0, 0,
            browser_width, browser_height) != SYS_SUCCESS)
        strcpy(status_message, "Unable to update Files");
}

static void queue_open_click(click_action_t action, const char* path) {
    if (!path || strlen(path) >= sizeof(pending_click_path)) return;
    pending_click_action = action;
    memcpy(pending_click_path, path, strlen(path) + 1u);
    pending_click_x = cursor_x;
    pending_click_y = cursor_y;
}

static void open_dialog(dialog_kind_t kind, const char* path,
                        const char* initial_text) {
    if (strlen(path) >= sizeof(dialog_path)) return;
    dialog_kind = kind;
    strcpy(dialog_path, path);
    dialog_length = (uint32_t)strlen(initial_text);
    if (dialog_length >= sizeof(dialog_text))
        dialog_length = sizeof(dialog_text) - 1u;
    memcpy(dialog_text, initial_text, dialog_length);
    dialog_text[dialog_length] = '\0';
    dialog_error[0] = '\0';
}

static uint32_t browser_tool_at(int32_t x, int32_t y) {
    if (y < 9 || y >= 41) return UINT32_MAX;
    for (uint32_t i = 0; i < BROWSER_TOOL_COUNT; i++)
        if (x >= browser_tool_x(i) && x < browser_tool_x(i) + 32)
            return i;
    return UINT32_MAX;
}

static uint32_t browser_crumb_at(int32_t x, int32_t y) {
    if (y < 12 || y >= 38) return UINT32_MAX;
    for (uint32_t c = 0; c < browser_crumb_count; c++)
        if (x >= browser_crumb_x[c] && x < browser_crumb_x[c] + browser_crumb_w[c])
            return c;
    return UINT32_MAX;
}

static uint32_t browser_place_at(int32_t x, int32_t y) {
    int32_t sidebar = browser_sidebar_width();
    if (!sidebar || x < 6 || x >= sidebar - 6) return UINT32_MAX;
    int32_t py = (int32_t)BROWSER_HEADER_HEIGHT + 30;
    for (uint32_t i = 0; i < browser_place_count; i++) {
        if (browser_places[i].section_before) py += 28;
        if (y >= py && y < py + 26) return i;
        py += 28;
    }
    return UINT32_MAX;
}

static uint32_t browser_column_at(int32_t x, int32_t y) {
    int32_t top = (int32_t)BROWSER_HEADER_HEIGHT;
    if (y < top || y >= top + (int32_t)BROWSER_COLUMNS_HEIGHT ||
        x < browser_sidebar_width())
        return UINT32_MAX;
    browser_columns_t col = browser_columns();
    if (col.changed && x >= col.changed - 4) return BROWSER_SORT_MODIFIED;
    if (col.size && x >= col.size - 4) return BROWSER_SORT_SIZE;
    if (col.kind && x >= col.kind - 4) return BROWSER_SORT_KIND;
    return BROWSER_SORT_NAME;
}

static bool browser_on_scrollbar(int32_t x, int32_t y) {
    uint32_t rows = browser_visible_rows(browser_height);
    return browser_view_count > rows && x >= (int32_t)browser_width - 16 &&
           y >= browser_list_top() &&
           y < browser_list_top() + (int32_t)(rows * BROWSER_ROW_HEIGHT);
}

/* Moves the scrollbar thumb so its grab point is under y. */
static void browser_scroll_to_y(int32_t y) {
    uint32_t rows = browser_visible_rows(browser_height);
    uint32_t max_scroll = browser_max_scroll();
    if (!rows || !max_scroll) return;
    int32_t track_height = (int32_t)(rows * BROWSER_ROW_HEIGHT) - 6;
    int32_t thumb_height = track_height * (int32_t)rows /
                           (int32_t)browser_view_count;
    if (thumb_height < 24) thumb_height = 24;
    int32_t travel = track_height - thumb_height;
    if (travel <= 0) return;
    int32_t at = y - (browser_list_top() + 4) - browser_scroll_grab;
    if (at < 0) at = 0;
    if (at > travel) at = travel;
    uint32_t next = (uint32_t)(((int64_t)at * max_scroll + travel / 2) / travel);
    if (next != browser_scroll) {
        browser_scroll = next;
        browser_generation++;
    }
}

/* Row under a point in Files content coordinates, or UINT32_MAX. */
static uint32_t browser_row_at(int32_t x, int32_t y) {
    int32_t top = browser_list_top() + 2;
    if (y < top || x < browser_sidebar_width() ||
        x >= (int32_t)browser_width - 16)
        return UINT32_MAX;
    uint32_t row = (uint32_t)(y - top) / BROWSER_ROW_HEIGHT;
    uint32_t index = browser_scroll + row;
    if (row >= browser_visible_rows(browser_height) ||
        index >= browser_view_count)
        return UINT32_MAX;
    return index;
}

static bool browser_selected_path(char* output, size_t capacity) {
    return browser_selected < browser_view_count &&
           path_join(output, capacity, browser_path,
                     browser_entry(browser_selected)->name);
}

static void browser_set_sort(uint32_t column) {
    if (browser_sort == column) browser_sort_descending = !browser_sort_descending;
    else {
        browser_sort = column;
        browser_sort_descending = column == BROWSER_SORT_SIZE ||
                                  column == BROWSER_SORT_MODIFIED;
    }
    browser_rebuild_view();
    browser_reveal_selected();
}

static void browser_mouse_down(int32_t x, int32_t y,
                               const syscall_window_info_t* info) {
    (void)info;
    if (y < (int32_t)BROWSER_HEADER_HEIGHT) {
        last_click_valid = false;
        uint32_t crumb = browser_crumb_at(x, y);
        if (crumb != UINT32_MAX) {
            char target[BROWSER_PATH_SIZE];
            uint32_t n = browser_crumb_len[crumb];
            memcpy(target, browser_path, n);
            target[n] = '\0';
            if (n == 2u) strcpy(target + 2, "/");    /* "0:" -> "0:/" */
            browser_open(target);
            return;
        }
        uint32_t tool = browser_tool_at(x, y);
        if (tool == UINT32_MAX || !browser_tool_enabled(tool)) return;
        if (tool == 0u) browser_history_go(false);
        else if (tool == 1u) browser_history_go(true);
        else if (tool == 2u) browser_go_up();
        else if (tool == 3u) browser_refresh_directory();
        else if (tool == 4u)
            open_dialog(DIALOG_NEW_FOLDER, browser_path, "New folder");
        return;
    }
    uint32_t place = browser_place_at(x, y);
    if (place != UINT32_MAX) {
        last_click_valid = false;
        browser_open(browser_places[place].path);
        return;
    }
    uint32_t column = browser_column_at(x, y);
    if (column != UINT32_MAX) {
        last_click_valid = false;
        browser_set_sort(column);
        return;
    }
    if (browser_on_scrollbar(x, y)) {
        last_click_valid = false;
        uint32_t rows = browser_visible_rows(browser_height);
        int32_t track_height = (int32_t)(rows * BROWSER_ROW_HEIGHT) - 6;
        int32_t thumb_height = track_height * (int32_t)rows /
                               (int32_t)browser_view_count;
        if (thumb_height < 24) thumb_height = 24;
        uint32_t max_scroll = browser_max_scroll();
        int32_t thumb_y = browser_list_top() + 4 +
            (track_height - thumb_height) * (int32_t)browser_scroll /
            (int32_t)(max_scroll ? max_scroll : 1u);
        browser_scroll_grab = y >= thumb_y && y < thumb_y + thumb_height
            ? y - thumb_y : thumb_height / 2;
        browser_scroll_dragging = true;
        browser_scroll_to_y(y);
        return;
    }
    if (x < browser_sidebar_width()) return;
    uint32_t index = browser_row_at(x, y);
    if (index == UINT32_MAX) {
        if (browser_selected != UINT32_MAX) browser_generation++;
        browser_selected = UINT32_MAX;
        last_click_valid = false;
        return;
    }
    browser_selected = index;
    browser_generation++;
    char entry_path[BROWSER_PATH_SIZE];
    if (!path_join(entry_path, sizeof(entry_path), browser_path,
                   browser_entry(index)->name)) {
        browser_note("Folder path is too long", true);
        return;
    }
    queue_open_click(CLICK_ACTION_BROWSER_ENTRY, entry_path);
}

/* Files the bundled text editor opens. */
static bool is_text_name(const char* name) {
    static const char* const extensions[] = {
        ".txt", ".md", ".log", ".c", ".h", ".cpp", ".hpp", ".py", ".sh",
        ".cfg", ".conf", ".ini", ".json", ".csv", ".html", ".css", ".js",
        ".service", ".desc", ".pkg"
    };
    for (uint32_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
        if (name_has_extension(name, extensions[i])) return true;
    return false;
}

/* Source files, which open in Code when it is installed. */
static bool is_code_name(const char* name) {
    static const char* const extensions[] = {
        ".c", ".h", ".cpp", ".hpp", ".cc", ".py", ".sh", ".lua", ".js",
        ".json", ".mk", ".s", ".asm", ".ld", ".fgsl", ".glsl", ".rs",
        ".java", ".css", ".html"
    };
    for (uint32_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
        if (name_has_extension(name, extensions[i])) return true;
    const char* base = path_name(name);
    return !strcmp(base, "Makefile") || !strcmp(base, "makefile");
}

/* A pop-up window (mos_dialog.run): message, warning, error or crash. The
 * unused trailing arguments may be NULL. */
#define POPUP_PROGRAM "0:/programs/mos_dialog.run"
static bool show_popup(const char* kind, const char* title, const char* text,
                       const char* details, const char* program) {
    const char* arguments[5] = {kind, title, text ? text : "",
                                details ? details : "",
                                program ? program : ""};
    return (int64_t)mos_syscall3(SYS_EXEC,
        (uint64_t)(uintptr_t)POPUP_PROGRAM,
        (uint64_t)(uintptr_t)arguments, program ? 5u : details ? 4u : 3u) >= 0;
}

/* Starts an installed program with one path argument. */
static bool run_with_path(const char* program, const char* path,
                          const char* what) {
    const char* arguments[1] = {path};
    if ((int64_t)mos_syscall3(SYS_EXEC, (uint64_t)(uintptr_t)program,
            (uint64_t)(uintptr_t)arguments, 1u) >= 0)
        return true;
    char message[64] = "Unable to open ";
    size_t used = strlen(message);
    size_t n = strlen(what);
    if (used + n < sizeof(message)) memcpy(message + used, what, n + 1u);
    if (!show_popup("error", message, path, NULL, NULL))
        browser_note(message, true);
    return false;
}

#ifdef SYS_TASK_CRASHES
static uint64_t crash_seen;              /* the newest crash already handled */
static uint32_t crash_poll_frames;
/* What was reported last: a program that keeps crashing (a service that is
 * started again and again) gets one pop-up every ten seconds, not a pile. */
static char crash_last_name[64];
static uint64_t crash_last_ms;

static uint32_t read_crashes(syscall_crash_info_t* list, uint32_t max) {
    int64_t count = (int64_t)mos_syscall3(SYS_TASK, SYS_TASK_CRASHES,
        (uint64_t)(uintptr_t)list, max);
    return count > 0 ? (uint32_t)count : 0u;
}

static void put_hex(char* output, uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    int shift = 60;
    while (shift > 0 && !((value >> shift) & 15u)) shift -= 4;
    *output++ = '0';
    *output++ = 'x';
    for (; shift >= 0; shift -= 4) *output++ = digits[(value >> shift) & 15u];
    *output = '\0';
}

static void report_crash(const syscall_crash_info_t* crash) {
    char path[64];
    size_t n = 0;
    while (n + 1u < sizeof(path) && crash->name[n]) {
        path[n] = crash->name[n];
        n++;
    }
    path[n] = '\0';
    const char* file = path_name(path);
    if (!strcmp(file, "mos_dialog.run")) return;
    uint64_t now = mos_syscall1(SYS_UPTIME, 0);
    if (crash_last_ms && !strcmp(crash_last_name, path) &&
        now - crash_last_ms < 10000u)
        return;
    memcpy(crash_last_name, path, n + 1u);
    crash_last_ms = now;

    char name[48], title[80], details[160], number[24];
    if (!app_label(name, sizeof(name), file)) {
        n = strlen(file);
        if (n >= sizeof(name)) n = sizeof(name) - 1u;
        memcpy(name, file, n);
        name[n] = '\0';
    }
    strcpy(title, name);
    strcpy(title + strlen(title), " has crashed");
    const char* text;
    switch (crash->vector) {
        case 0: text = "It divided a number by zero and had to be closed."; break;
        case 6: text = "It ran into an invalid instruction and had to be closed."; break;
        case 13: text = "It did something programs may not do (general protection "
                        "fault) and had to be closed."; break;
        case 14: text = crash->fault_address < 4096u
                     ? "It used memory through an empty (null) pointer and had to be closed."
                     : "It used memory that is not its own and had to be closed."; break;
        default: text = "The processor stopped it with an exception and it had to be closed.";
    }
    strcpy(details, "At ");
    if (crash->flags & SYS_CRASH_IN_PROGRAM) {
        strcpy(details, "At offset ");
        put_hex(number, crash->offset);
    } else {
        strcpy(details, "At address ");
        put_hex(number, crash->rip);
    }
    strcpy(details + strlen(details), number);
    if (crash->vector == 14) {
        strcpy(details + strlen(details), ", using address ");
        put_hex(number, crash->fault_address);
        strcpy(details + strlen(details), number);
    }
    strcpy(details + strlen(details), "\n'root crashes' in Terminal lists the last crashes.");
    /* "Open again" needs the whole path: longer names are cut short. */
    bool whole = strlen(crash->name) + 1u < sizeof(crash->name);
    if (!show_popup("crash", title, text, details, whole ? path : NULL)) {
        char note[64];
        n = strlen(title);
        if (n >= sizeof(note)) n = sizeof(note) - 1u;
        memcpy(note, title, n);
        note[n] = '\0';
        strcpy(status_message, note);
    }
}

/* Called once a frame; looks four times a second. */
static void crash_tick(void) {
    if (++crash_poll_frames < 15u || auth_state != AUTH_NONE) return;
    crash_poll_frames = 0;
    syscall_crash_info_t list[SYS_CRASH_HISTORY];
    uint32_t count = read_crashes(list, SYS_CRASH_HISTORY);
    if (!count || list[0].serial <= crash_seen) return;
    uint32_t shown = 0;
    for (uint32_t i = count; i-- > 0 && shown < 3u;) {
        if (list[i].serial <= crash_seen) continue;
        report_crash(&list[i]);
        shown++;
    }
    crash_seen = list[0].serial;
}

/* Crashes from before the desktop started are old news. */
static void crash_init(void) {
    syscall_crash_info_t newest;
    if (read_crashes(&newest, 1u)) crash_seen = newest.serial;
}
#else
static void crash_tick(void) {}
static void crash_init(void) {}
#endif

/* Reports a problem opening something: a pop-up for an error, else a note
 * in Files or on the panel. */
static void open_note(bool in_files, const char* message, bool is_error) {
    if (is_error && show_popup("error", message, NULL, NULL, NULL)) return;
    if (in_files) {
        browser_note(message, is_error);
    } else {
        size_t length = strlen(message);
        if (length >= sizeof(status_message))
            length = sizeof(status_message) - 1u;
        memcpy(status_message, message, length);
        status_message[length] = '\0';
    }
}

/* Whether `name` ends in one of a list's extensions. */
static bool name_is_one_of(const char* name, const char* const* extensions, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (name_has_extension(name, extensions[i])) return true;
    return false;
}
static bool is_picture_name(const char* name) {
    static const char* const kinds[] = {".img", ".png", ".jpg", ".jpeg", ".gif", ".bmp"};
    return name_is_one_of(name, kinds, sizeof(kinds) / sizeof(kinds[0]));
}
static bool is_archive_name(const char* name) {
    static const char* const kinds[] = {".zip", ".tar", ".tgz", ".gz"};
    return name_is_one_of(name, kinds, sizeof(kinds) / sizeof(kinds[0]));
}

/* Opens a file or folder from Files or the desktop: folders in Files, .qoi
 * images as the wallpaper, programs by running them, .adi audio in the
 * bundled player and text files in the bundled editor. */
static void open_file(const char* path, bool executable, bool in_files) {
    if (fs_is_directory(path)) {
        browser_open(path);
        return;
    }
    const char* name = path_name(path);
    if (name_has_extension(name, SHORTCUT_EXTENSION)) {
        char target[BROWSER_PATH_SIZE];
        if (!read_shortcut(path, target, sizeof(target)))
            open_note(in_files, "This shortcut is broken", true);
        else if (!fs_exists(target))
            open_note(in_files, "The shortcut's target no longer exists",
                      true);
        else
            open_file(target, false, in_files);
        return;
    }
    if (name_has_extension(name, ".qoi")) {
        set_wallpaper_image(path);
        return;
    }
    if (executable || is_run_name(name)) {
        if ((int64_t)mos_syscall3(SYS_EXEC,
                (uint64_t)(uintptr_t)path, 0, 0) < 0)
            open_note(in_files, "Unable to run this item", true);
        return;
    }
    if (name_has_extension(name, ".vid") || is_picture_name(name)) {
        bool video = name_has_extension(name, ".vid");
        const char* app = video ? MOSDESK_VIDEO_PATH : MOSDESK_PHOTOS_PATH;
        if (!fs_exists(app)) {
            open_note(in_files, video ? "The video player is not installed"
                                      : "The picture viewer is not installed", true);
            return;
        }
        const char* arguments[1] = {path};
        if ((int64_t)mos_syscall3(SYS_EXEC, (uint64_t)(uintptr_t)app,
                (uint64_t)(uintptr_t)arguments, 1u) < 0)
            open_note(in_files, video ? "Unable to open the video player"
                                      : "Unable to open the picture viewer", true);
        return;
    }
    if (is_archive_name(name) && fs_exists(MOSDESK_ARCHIVES_PATH)) {
        run_with_path(MOSDESK_ARCHIVES_PATH, path, "Archives");
        return;
    }
    if (name_has_extension(name, ".adi")) {
        if (!fs_exists(MOSDESK_PLAYER_PATH)) {
            open_note(in_files, "The audio player is not installed", true);
            return;
        }
        const char* arguments[1] = {path};
        if ((int64_t)mos_syscall3(SYS_EXEC,
                (uint64_t)(uintptr_t)MOSDESK_PLAYER_PATH,
                (uint64_t)(uintptr_t)arguments, 1u) < 0)
            open_note(in_files, "Unable to open the audio player", true);
        return;
    }
    if (is_code_name(name) && fs_exists(MOSDESK_CODE_PATH)) {
        run_with_path(MOSDESK_CODE_PATH, path, "Code");
        return;
    }
    if (is_text_name(name) && fs_exists(MOSDESK_EDITOR_PATH)) {
        const char* arguments[1] = {path};
        if ((int64_t)mos_syscall3(SYS_EXEC,
                (uint64_t)(uintptr_t)MOSDESK_EDITOR_PATH,
                (uint64_t)(uintptr_t)arguments, 1u) < 0)
            open_note(in_files, "Unable to open the text editor", true);
        return;
    }
    open_note(in_files, "Nothing is set up to open this file", false);
}

static void open_path(click_action_t action, const char* path) {
    if (action == CLICK_ACTION_HOME) {
        browser_open(user_home);
    } else if (action == CLICK_ACTION_SYSTEM) {
        browser_open("0:/");
    } else if (action == CLICK_ACTION_APPLICATION) {
        if ((int64_t)mos_syscall3(SYS_EXEC,
                (uint64_t)(uintptr_t)path, 0, 0) < 0)
            open_note(false, "Unable to open this application", true);
    } else if (action == CLICK_ACTION_DESKTOP_FILE) {
        bool executable = false;
        for (uint32_t i = 0; i < desktop_file_count; i++)
            if (!strcmp(desktop_files[i].path, path))
                executable = desktop_files[i].type ==
                    SYSCALL_DIRENT_TYPE_EXECUTABLE;
        open_file(path, executable, false);
    } else if (action == CLICK_ACTION_BROWSER_ENTRY) {
        bool executable = false;
        for (uint32_t i = 0; i < browser_entry_count && !executable; i++) {
            char entry_path[BROWSER_PATH_SIZE];
            executable = browser_entries[i].type ==
                             SYSCALL_DIRENT_TYPE_EXECUTABLE &&
                path_join(entry_path, sizeof(entry_path), browser_path,
                          browser_entries[i].name) &&
                !strcmp(entry_path, path);
        }
        open_file(path, executable, true);
    }
}

static void activate_pending_click(uint32_t time_ms) {
    if (pending_click_action == CLICK_ACTION_NONE) return;
    click_action_t action = pending_click_action;
    char path[BROWSER_PATH_SIZE];
    memcpy(path, pending_click_path, strlen(pending_click_path) + 1u);
    pending_click_action = CLICK_ACTION_NONE;
    bool activate = desktop_settings.click_once_open != 0u;
    if (!activate && last_click_valid &&
        last_click_action == action && !strcmp(last_click_path, path) &&
        (uint32_t)(time_ms - last_click_time) <= 500u) {
        activate = true;
        last_click_valid = false;
    } else {
        last_click_action = action;
        memcpy(last_click_path, path, strlen(path) + 1u);
        last_click_time = time_ms;
        last_click_valid = true;
    }
    if (activate) open_path(action, path);
}

static uint32_t isqrt_u64(uint64_t value) {
    uint64_t result = 0, bit = 1ull << 62;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)result;
}

/* ------------------------------------------------- anti-aliased corners
 *
 * How much of each pixel of a corner square lies inside the rounded corner,
 * 0-255, from 4x4 samples per pixel. aa_corner(r)[fy * r + fx] is the pixel
 * fx columns and fy rows in from the corner's outer edges. Built once per
 * radius. */
#define AA_MAX_RADIUS 64
static uint8_t* aa_tables[AA_MAX_RADIUS + 1];

static const uint8_t* aa_corner(int32_t r) {
    if (r <= 0 || r > AA_MAX_RADIUS) return NULL;
    if (aa_tables[r]) return aa_tables[r];
    uint8_t* table = (uint8_t*)wm_malloc((size_t)r * (size_t)r);
    if (!table) return NULL;
    int64_t limit = (int64_t)(8 * r) * (8 * r);
    for (int32_t fy = 0; fy < r; fy++) {
        for (int32_t fx = 0; fx < r; fx++) {
            uint32_t inside = 0;
            for (int32_t j = 0; j < 4; j++) {
                int64_t dy = 8 * r - (8 * fy + 2 * j + 1);
                for (int32_t i = 0; i < 4; i++) {
                    int64_t dx = 8 * r - (8 * fx + 2 * i + 1);
                    if (dx * dx + dy * dy <= limit) inside++;
                }
            }
            table[fy * r + fx] = (uint8_t)(inside * 255u / 16u);
        }
    }
    aa_tables[r] = table;
    return table;
}

/* `color` with its alpha scaled by `coverage` (0-255). */
static inline uint32_t aa_scale(uint32_t color, uint32_t coverage) {
    return (color & 0x00FFFFFFu) |
           ((((color >> 24) * coverage + 127u) / 255u) << 24);
}

/* Row `row` of a rounded rectangle `height` tall: how many rows in from
 * the nearer of its top and bottom edge (r or more: outside the corners). */
static inline int32_t aa_row_from_edge(int32_t row, int32_t height, int32_t r) {
    return row < r ? row : (row >= height - r ? height - 1 - row : r);
}

/* One row of a filled rounded rectangle, edge pixels blended by coverage. */
static void aa_fill_row(int32_t x, int32_t y, int32_t width, int32_t row,
                        int32_t height, int32_t r, uint32_t color) {
    int32_t from_edge = aa_row_from_edge(row, height, r);
    const uint8_t* table = from_edge < r ? aa_corner(r) : NULL;
    if (!table) {
        fill_rect(x, y + row, width, 1, color);
        return;
    }
    const uint8_t* line = table + from_edge * r;
    for (int32_t c = 0; c < r; c++) {
        if (!line[c]) continue;
        uint32_t shade = line[c] == 255u ? color : aa_scale(color, line[c]);
        fill_rect(x + c, y + row, 1, 1, shade);
        fill_rect(x + width - 1 - c, y + row, 1, 1, shade);
    }
    fill_rect(x + r, y + row, width - 2 * r, 1, color);
}

/* Each pixel is painted exactly once, so translucent colours stay even. */
/* A rounded rectangle, minus the pixels inside `hole` (left, top, right,
 * bottom; NULL for none). Window shadows use it to skip the area the window
 * itself is about to cover, which is nearly all of them. */
static void fill_rounded_rect_around(int32_t x, int32_t y, int32_t width,
                                     int32_t height, uint32_t radius,
                                     uint32_t color, const int32_t* hole) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2u > (uint32_t)width) radius = (uint32_t)width / 2u;
    if (radius * 2u > (uint32_t)height) radius = (uint32_t)height / 2u;
    if (!radius && !hole) {
        fill_rect(x, y, width, height, color);
        return;
    }
    int32_t r = (int32_t)radius;
    if (!hole && r <= AA_MAX_RADIUS) {
        for (int32_t row = 0; row < height; row++)
            aa_fill_row(x, y, width, row, height, r, color);
        return;
    }
    for (int32_t row = 0; row < height; row++) {
        /* Rows clear of the hole are drawn exactly as without one (the
         * corners anti-aliased), so a window looks the same whether its
         * content is opaque or not. */
        bool in_hole = hole && y + row >= hole[1] && y + row < hole[3];
        if (!in_hole && r <= AA_MAX_RADIUS) {
            aa_fill_row(x, y, width, row, height, r, color);
            continue;
        }
        int32_t inset = 0;
        int32_t from_edge = row < r ? row : (row >= height - r ? height - 1 - row : r);
        if (from_edge < r) {
            int64_t dy2 = 2 * (int64_t)r - 2 * (int64_t)from_edge - 1;
            int64_t span2 = 4 * (int64_t)r * r - dy2 * dy2;
            inset = r - (int32_t)((isqrt_u64((uint64_t)span2) + 1u) / 2u);
            if (inset < 0) inset = 0;
        }
        int32_t left = x + inset;
        int32_t right = x + width - inset;
        if (hole && y + row >= hole[1] && y + row < hole[3] &&
            hole[0] < right && hole[2] > left) {
            fill_rect(left, y + row, hole[0] - left, 1, color);
            fill_rect(hole[2], y + row, right - hole[2], 1, color);
        } else {
            fill_rect(left, y + row, right - left, 1, color);
        }
    }
}

static void fill_rounded_rect(int32_t x, int32_t y, int32_t width,
                              int32_t height, uint32_t radius,
                              uint32_t color) {
    fill_rounded_rect_around(x, y, width, height, radius, color, NULL);
}

static uint32_t* wallpaper;

/* --------------------------------------------------------------- Aero glass
 *
 * The "2000s Aero" style (Settings > Appearance > Window style) draws window
 * frames, the panel and the launcher as tinted glass. Glass shows a blurred
 * copy of the wallpaper (made once per wallpaper, so a partial repaint looks
 * exactly like a full one) with a little of whatever is underneath, the
 * accent colour as a tint and a glossy highlight on its upper part. */
static uint32_t* glass_source;
static uint32_t glass_generation = UINT32_MAX;

static inline uint32_t mix_color(uint32_t from, uint32_t to, uint32_t t) {
    uint32_t inverse = 255u - t;
    return 0xFF000000u |
        div255(((from >> 16) & 255u) * inverse + ((to >> 16) & 255u) * t) << 16 |
        div255(((from >> 8) & 255u) * inverse + ((to >> 8) & 255u) * t) << 8 |
        div255((from & 255u) * inverse + (to & 255u) * t);
}

/* One box-blur pass of `radius` along rows (step 1) or columns (step =
 * width), from `source` into `target`. */
static void box_blur_pass(uint32_t* target, const uint32_t* source,
                          uint32_t lines, uint32_t length, size_t line_step,
                          size_t step, uint32_t radius) {
    uint32_t span = radius * 2u + 1u;
    for (uint32_t line = 0; line < lines; line++) {
        const uint32_t* in = source + line * line_step;
        uint32_t* out = target + line * line_step;
        uint32_t r = 0, g = 0, b = 0;
        /* Edges repeat the first and last pixel. */
        for (int32_t i = -(int32_t)radius; i <= (int32_t)radius; i++) {
            uint32_t at = i < 0 ? 0u : (uint32_t)i >= length ? length - 1u
                                                          : (uint32_t)i;
            uint32_t c = in[at * step];
            r += (c >> 16) & 255u;
            g += (c >> 8) & 255u;
            b += c & 255u;
        }
        for (uint32_t i = 0; i < length; i++) {
            out[i * step] = 0xFF000000u | (r / span) << 16 |
                            (g / span) << 8 | (b / span);
            uint32_t leave = i < radius ? 0u : i - radius;
            uint32_t enter = i + radius + 1u >= length ? length - 1u
                                                       : i + radius + 1u;
            uint32_t old = in[leave * step], add = in[enter * step];
            r += ((add >> 16) & 255u) - ((old >> 16) & 255u);
            g += ((add >> 8) & 255u) - ((old >> 8) & 255u);
            b += (add & 255u) - (old & 255u);
        }
    }
}

/* How far row `row` of a rounded rectangle `height` tall with corner
 * radius `r` is inset at each end. */
static int32_t rounded_inset(int32_t row, int32_t height, int32_t r) {
    int32_t from_edge = row < r ? row
        : (row >= height - r ? height - 1 - row : r);
    if (from_edge >= r) return 0;
    int64_t dy2 = 2 * (int64_t)r - 2 * (int64_t)from_edge - 1;
    int64_t span2 = 4 * (int64_t)r * r - dy2 * dy2;
    int32_t inset = r - (int32_t)((isqrt_u64((uint64_t)span2) + 1u) / 2u);
    return inset < 0 ? 0 : inset;
}

/* Keeps glass_source a blurred copy of the current wallpaper. */
static void ensure_glass(void) {
    if (ui_style == MOSDESK_UI_STYLE_MODERN || !wallpaper ||
        glass_generation == wallpaper_generation)
        return;
    size_t pixels = (size_t)display.width * display.height;
    if (!glass_source) {
        glass_source = (uint32_t*)wm_malloc(pixels * sizeof(uint32_t));
        if (!glass_source) return;
    }
    uint32_t* scratch = (uint32_t*)wm_malloc(pixels * sizeof(uint32_t));
    if (!scratch) return;
    /* Two box passes each way come close to a Gaussian blur. */
    box_blur_pass(scratch, wallpaper, display.height, display.width,
                  display.width, 1u, 7u);
    box_blur_pass(glass_source, scratch, display.width, display.height,
                  1u, display.width, 7u);
    box_blur_pass(scratch, glass_source, display.height, display.width,
                  display.width, 1u, 7u);
    box_blur_pass(glass_source, scratch, display.width, display.height,
                  1u, display.width, 7u);
    wm_free(scratch);
    glass_generation = wallpaper_generation;
}

/* One row of glass from x0 to x1: `tint` at `tint_alpha` over the blurred
 * wallpaper (with a quarter of what is already there), then `shine` of
 * white. */
static void glass_span(int32_t x0, int32_t x1, int32_t y, uint32_t tint,
                       uint32_t tint_alpha, uint32_t shine) {
    rect_t bounds = draw_bounds();
    if (y < bounds.top || y >= bounds.bottom) return;
    if (x0 < bounds.left) x0 = bounds.left;
    if (x1 > bounds.right) x1 = bounds.right;
    uint32_t* row = canvas + (size_t)y * display.width;
    const uint32_t* blur = glass_source && glass_generation ==
        wallpaper_generation ? glass_source + (size_t)y * display.width : NULL;
    for (int32_t x = x0; x < x1; x++) {
        uint32_t color = blur ? mix_color(row[x], blur[x], 190u) : row[x];
        color = mix_color(color, tint, tint_alpha);
        if (shine) color = mix_color(color, 0xFFFFFFFFu, shine);
        row[x] = color;
    }
}

/* One glass pixel blended over what is there by `coverage` (0-255). */
static void glass_pixel(int32_t px, int32_t py, uint32_t tint,
                        uint32_t tint_alpha, uint32_t shine, uint32_t coverage,
                        const int32_t* hole) {
    if (hole && py >= hole[1] && py < hole[3] && px >= hole[0] && px < hole[2])
        return;
    rect_t bounds = draw_bounds();
    if (px < bounds.left || py < bounds.top || px >= bounds.right ||
        py >= bounds.bottom)
        return;
    uint32_t* at = canvas + (size_t)py * display.width + px;
    uint32_t before = *at;
    glass_span(px, px + 1, py, tint, tint_alpha, shine);
    if (coverage < 255u) *at = mix_color(before, *at, coverage);
}

/* A rounded glass panel, minus `hole` (left, top, right, bottom; NULL for
 * none). The top `gloss_rows` rows shine with `gloss` fading to half; below
 * them the glass keeps a faint sheen. */
static void glass_rounded(int32_t x, int32_t y, int32_t width, int32_t height,
                          uint32_t radius, uint32_t tint, uint32_t tint_alpha,
                          uint32_t gloss, int32_t gloss_rows,
                          const int32_t* hole) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2u > (uint32_t)width) radius = (uint32_t)width / 2u;
    if (radius * 2u > (uint32_t)height) radius = (uint32_t)height / 2u;
    int32_t r = (int32_t)radius;
    if (gloss_rows < 1) gloss_rows = 1;
    const uint8_t* table = r <= AA_MAX_RADIUS ? aa_corner(r) : NULL;
    for (int32_t row = 0; row < height; row++) {
        int32_t inset = rounded_inset(row, height, r);
        uint32_t shine = row < gloss_rows
            ? gloss - gloss * (uint32_t)row / (2u * (uint32_t)gloss_rows)
            : gloss / 6u;
        int32_t from_edge = aa_row_from_edge(row, height, r);
        if (table && from_edge < r) {
            /* Corner rows: whole glass in the middle, blended edges. */
            const uint8_t* line = table + from_edge * r;
            for (int32_t c = 0; c < r; c++) {
                if (!line[c]) continue;
                glass_pixel(x + c, y + row, tint, tint_alpha, shine, line[c],
                            hole);
                glass_pixel(x + width - 1 - c, y + row, tint, tint_alpha,
                            shine, line[c], hole);
            }
            inset = r;
        }
        int32_t left = x + inset, right = x + width - inset;
        if (hole && y + row >= hole[1] && y + row < hole[3] &&
            hole[0] < right && hole[2] > left) {
            glass_span(left, hole[0], y + row, tint, tint_alpha, shine);
            glass_span(hole[2], right, y + row, tint, tint_alpha, shine);
        } else {
            glass_span(left, right, y + row, tint, tint_alpha, shine);
        }
    }
}

/* A vertical gradient from `top` to `bottom` (alpha included) in a rounded
 * rectangle. */
static void fill_gradient_rounded(int32_t x, int32_t y, int32_t width,
                                  int32_t height, uint32_t radius,
                                  uint32_t top, uint32_t bottom) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2u > (uint32_t)width) radius = (uint32_t)width / 2u;
    if (radius * 2u > (uint32_t)height) radius = (uint32_t)height / 2u;
    int32_t r = (int32_t)radius;
    for (int32_t row = 0; row < height; row++) {
        uint32_t t = height > 1 ? (uint32_t)(row * 255 / (height - 1)) : 0u;
        uint32_t alpha = div255((top >> 24) * (255u - t) + (bottom >> 24) * t);
        uint32_t color = (mix_color(top, bottom, t) & 0x00FFFFFFu) |
                         alpha << 24;
        aa_fill_row(x, y, width, row, height, r, color);
    }
}

/* A one-pixel outline of a rounded rectangle. */
static void stroke_rounded_rect(int32_t x, int32_t y, int32_t width,
                                int32_t height, uint32_t radius,
                                uint32_t color) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2u > (uint32_t)width) radius = (uint32_t)width / 2u;
    if (radius * 2u > (uint32_t)height) radius = (uint32_t)height / 2u;
    int32_t r = (int32_t)radius;
    const uint8_t* outer = r >= 2 && r <= AA_MAX_RADIUS ? aa_corner(r) : NULL;
    const uint8_t* inner = outer ? aa_corner(r - 1) : NULL;
    if (outer && inner) {
        /* Corners: the outer rounded shape minus the inner one, 1 px in. */
        for (int32_t fy = 0; fy < r; fy++) {
            for (int32_t fx = 0; fx < r; fx++) {
                int32_t cover = outer[fy * r + fx];
                if (fx >= 1 && fy >= 1)
                    cover -= inner[(fy - 1) * (r - 1) + (fx - 1)];
                if (cover <= 0) continue;
                uint32_t shade = aa_scale(color, (uint32_t)cover);
                fill_rect(x + fx, y + fy, 1, 1, shade);
                fill_rect(x + width - 1 - fx, y + fy, 1, 1, shade);
                fill_rect(x + fx, y + height - 1 - fy, 1, 1, shade);
                fill_rect(x + width - 1 - fx, y + height - 1 - fy, 1, 1, shade);
            }
        }
        fill_rect(x + r, y, width - 2 * r, 1, color);
        fill_rect(x + r, y + height - 1, width - 2 * r, 1, color);
        fill_rect(x, y + r, 1, height - 2 * r, color);
        fill_rect(x + width - 1, y + r, 1, height - 2 * r, color);
        return;
    }
    for (int32_t row = 0; row < height; row++) {
        int32_t inset = rounded_inset(row, height, r);
        if (row == 0 || row == height - 1) {
            fill_rect(x + inset, y + row, width - 2 * inset, 1, color);
            continue;
        }
        /* Reach the neighbouring rows' edges so curves stay unbroken. */
        int32_t above = rounded_inset(row - 1, height, r);
        int32_t below = rounded_inset(row + 1, height, r);
        int32_t reach = (above > below ? above : below) - inset;
        if (reach < 1) reach = 1;
        fill_rect(x + inset, y + row, reach, 1, color);
        fill_rect(x + width - inset - reach, y + row, reach, 1, color);
    }
}

/* Liquid Glass: whatever is already on the canvas behind the rounded
 * rectangle, blurred and tinted, lit from the top, with a bright rim. The
 * blur reads only inside the area being repainted. */
static uint32_t* liquid_scratch;
static size_t liquid_scratch_pixels;

static uint32_t liquid_cover(int32_t px, int32_t py, int32_t w, int32_t h,
                             int32_t r) {
    int32_t cx = px < r ? r : px >= w - r ? w - r - 1 : px;
    int32_t cy = py < r ? r : py >= h - r ? h - r - 1 : py;
    if (cx == px || cy == py) return 255u;
    /* 1/16 pixel units, measured from the pixel centre. */
    int64_t dx = (int64_t)(px - cx) * 16, dy = (int64_t)(py - cy) * 16;
    if (px < r) dx += 8; else dx -= 8;
    if (py < r) dy += 8; else dy -= 8;
    int64_t d = isqrt_u64((uint64_t)(dx * dx + dy * dy));
    int64_t edge = (int64_t)r * 16 - d;
    if (edge <= -8) return 0u;
    if (edge >= 8) return 255u;
    return (uint32_t)((edge + 8) * 255 / 16);
}

static void liquid_glass(int32_t x, int32_t y, int32_t width, int32_t height,
                         int32_t radius, uint32_t tint, uint32_t tint_alpha) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2 > width) radius = width / 2;
    if (radius * 2 > height) radius = height / 2;
    rect_t b = draw_bounds();
    int32_t left = x > b.left ? x : b.left;
    int32_t top = y > b.top ? y : b.top;
    int32_t right = x + width < b.right ? x + width : b.right;
    int32_t bottom = y + height < b.bottom ? y + height : b.bottom;
    if (right <= left || bottom <= top) return;
    uint32_t rw = (uint32_t)(right - left), rh = (uint32_t)(bottom - top);
    size_t need = (size_t)rw * rh * 2u;
    if (need > liquid_scratch_pixels) {
        if (liquid_scratch) wm_free(liquid_scratch);
        liquid_scratch = (uint32_t*)wm_malloc(need * sizeof(uint32_t));
        liquid_scratch_pixels = liquid_scratch ? need : 0;
    }
    uint32_t* blur = liquid_scratch;
    if (blur) {
        uint32_t* other = blur + (size_t)rw * rh;
        for (uint32_t row = 0; row < rh; row++)
            copy_pixels(blur + (size_t)row * rw,
                        canvas + (size_t)(top + (int32_t)row) * display.width +
                            left, rw);
        for (int pass = 0; pass < 2; pass++) {
            box_blur_pass(other, blur, rh, rw, rw, 1u, 6u);
            box_blur_pass(blur, other, rw, rh, 1u, rw, 6u);
        }
    }
    int32_t lit_rows = height < 36 ? height / 2 : 18;
    for (int32_t py = top; py < bottom; py++) {
        int32_t ry = py - y;
        uint32_t shine = ry < lit_rows
            ? 8u + 44u * (uint32_t)(lit_rows - ry) / (uint32_t)lit_rows : 8u;
        if (ry >= height - 3) shine += 16u;   /* light caught by the lower edge */
        uint32_t* row = canvas + (size_t)py * display.width;
        const uint32_t* src = blur ? blur + (size_t)(py - top) * rw : NULL;
        for (int32_t px = left; px < right; px++) {
            uint32_t cover = liquid_cover(px - x, ry, width, height, radius);
            if (!cover) continue;
            uint32_t color = src ? src[px - left] : row[px];
            color = mix_color(color, tint, tint_alpha);
            color = mix_color(color, 0xFFFFFFFFu, shine);
            row[px] = cover < 255u ? mix_color(row[px], color, cover) : color;
        }
    }
    /* Rim: brighter along the top, a soft dark line outside it. */
    stroke_rounded_rect(x - 1, y - 1, width + 2, height + 2, (uint32_t)radius + 1u,
                        0x30000000u);
    stroke_rounded_rect(x, y, width, height, (uint32_t)radius, 0x50FFFFFFu);
    fill_rect(x + radius, y, width - 2 * radius, 1, 0x60FFFFFFu);
    stroke_rounded_rect(x + 1, y + 1, width - 2, height - 2,
                        radius > 1 ? (uint32_t)radius - 1u : 0u, 0x14FFFFFFu);
}

/* A Liquid Glass panel for menus: a soft shadow, then dark glass. */
static void liquid_menu(int32_t x, int32_t y, int32_t width, int32_t height,
                        int32_t radius) {
    fill_rounded_rect(x - 6, y - 2, width + 12, height + 12,
                      (uint32_t)radius + 6u, 0x26000000u);
    fill_rounded_rect(x - 2, y + 1, width + 4, height + 4,
                      (uint32_t)radius + 2u, 0x30000000u);
    liquid_glass(x, y, width, height, radius, 0xFF161A1Fu, 0xA8u);
}

/* An Aero push button: grey glass, or pale blue when hovered or default. */
static void aero_button(int32_t x, int32_t y, int32_t width, int32_t height,
                        bool hover, bool emphasis) {
    stroke_rounded_rect(x, y, width, height, 3u,
                        hover ? 0xFF3C7FB1u : emphasis ? 0xFF3C7FB1u
                                                       : 0xFF707070u);
    int32_t half = (height - 2) / 2;
    if (hover) {
        fill_gradient_rounded(x + 1, y + 1, width - 2, half, 2u,
                              0xFFEAF6FDu, 0xFFD9F0FCu);
        fill_gradient_rounded(x + 1, y + 1 + half, width - 2,
                              height - 2 - half, 2u, 0xFFBEE6FDu, 0xFFA7D9F5u);
    } else {
        fill_gradient_rounded(x + 1, y + 1, width - 2, half, 2u,
                              0xFFF2F2F2u, 0xFFEBEBEBu);
        fill_gradient_rounded(x + 1, y + 1 + half, width - 2,
                              height - 2 - half, 2u, 0xFFDDDDDDu, 0xFFCFCFCFu);
    }
    stroke_rounded_rect(x + 1, y + 1, width - 2, height - 2, 2u,
                        emphasis && !hover ? 0x9048C6F4u : 0x70FFFFFFu);
}

/* Where the caption buttons are, in window coordinates (`right` is the
 * width + 1). Modern: three 24 px round buttons. Aero: Windows 7 style,
 * hanging from the top edge, with a wide close button. */
typedef struct {
    int32_t minimize_x, maximize_x, close_x;
    int32_t small_width, close_width;
} caption_layout_t;

static caption_layout_t caption_layout(int32_t right) {
    if (ui_style == MOSDESK_UI_STYLE_AERO)
        return (caption_layout_t){right - 101, right - 75, right - 49, 26, 43};
    return (caption_layout_t){right - 72, right - 48, right - 24, 24, 24};
}

/* The caption button under (x, y) in window coordinates: 0 none,
 * 1 minimize, 2 maximize, 3 close. */
static uint32_t caption_button_at(int32_t x, int32_t y, int32_t right) {
    if (y < 0 || y >= (int32_t)TITLE_HEIGHT) return 0u;
    caption_layout_t layout = caption_layout(right);
    if (x >= layout.close_x && x < layout.close_x + layout.close_width)
        return 3u;
    if (x >= layout.maximize_x && x < layout.maximize_x + layout.small_width)
        return 2u;
    if (x >= layout.minimize_x && x < layout.minimize_x + layout.small_width)
        return 1u;
    return 0u;
}

static uint32_t lerp_channel(uint32_t from, uint32_t to, uint32_t t) {
    return (from * (255u - t) + to * t) / 255u;
}

/* `target` is where the screen begins in a surface of display.width. */
static void paint_image_wallpaper(uint32_t* target, uint32_t screen_width,
                                  uint32_t screen_height) {
    uint32_t rotation = wallpaper_rotation % 4u;
    uint32_t rotated_width = rotation & 1u
        ? wallpaper_source_height : wallpaper_source_width;
    uint32_t rotated_height = rotation & 1u
        ? wallpaper_source_width : wallpaper_source_height;
    int32_t output_width = (int32_t)screen_width;
    int32_t output_height = (int32_t)screen_height;
    if (wallpaper_mode != MOSDESK_WALLPAPER_STRETCH) {
        bool screen_narrower = (uint64_t)screen_width * rotated_height <=
                               (uint64_t)screen_height * rotated_width;
        bool use_width = wallpaper_mode == MOSDESK_WALLPAPER_FILL
            ? screen_narrower : !screen_narrower;
        if (use_width) {
            output_width = (int32_t)screen_width;
            output_height = (int32_t)((uint64_t)screen_width *
                rotated_height / rotated_width);
        } else {
            output_height = (int32_t)screen_height;
            output_width = (int32_t)((uint64_t)screen_height *
                rotated_width / rotated_height);
        }
    }
    int32_t offset_x = ((int32_t)screen_width - output_width) / 2;
    int32_t offset_y = ((int32_t)screen_height - output_height) / 2;
    for (int32_t y = 0; y < (int32_t)screen_height; y++) {
        for (uint32_t x = 0; x < screen_width; x++)
            target[(size_t)y * display.width + x] = 0xFF11191Eu;
        int32_t mapped_y = y - offset_y;
        if (mapped_y < 0 || mapped_y >= output_height) continue;
        uint32_t rotated_y = (uint32_t)((uint64_t)mapped_y *
                                        rotated_height / output_height);
        for (int32_t x = 0; x < (int32_t)screen_width; x++) {
            int32_t mapped_x = x - offset_x;
            if (mapped_x < 0 || mapped_x >= output_width) continue;
            uint32_t rotated_x = (uint32_t)((uint64_t)mapped_x *
                                            rotated_width / output_width);
            uint32_t source_x, source_y;
            if (rotation == 1u) {
                source_x = rotated_y;
                source_y = wallpaper_source_height - 1u - rotated_x;
            } else if (rotation == 2u) {
                source_x = wallpaper_source_width - 1u - rotated_x;
                source_y = wallpaper_source_height - 1u - rotated_y;
            } else if (rotation == 3u) {
                source_x = wallpaper_source_width - 1u - rotated_y;
                source_y = rotated_x;
            } else {
                source_x = rotated_x;
                source_y = rotated_y;
            }
            target[(size_t)y * display.width + (uint32_t)x] =
                wallpaper_source[(size_t)source_y * wallpaper_source_width +
                                 source_x];
        }
    }
}

/* Anti-aliased thick line with round caps, written as max-coverage into an
 * 8-bit mask so crossing strokes never double-darken where they meet.
 * Coordinates are in mask space; half16 is half the stroke width in 1/16 px. */
static void mask_thick_line(uint8_t* mask, int32_t mw, int32_t mh,
                            int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                            int32_t half16) {
    int64_t dx = x1 - x0, dy = y1 - y0;
    int64_t len2 = dx * dx + dy * dy;
    if (!len2) return;
    int32_t pad = half16 / 16 + 2;
    int32_t min_x = (x0 < x1 ? x0 : x1) - pad, max_x = (x0 > x1 ? x0 : x1) + pad;
    int32_t min_y = (y0 < y1 ? y0 : y1) - pad, max_y = (y0 > y1 ? y0 : y1) + pad;
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= mw) max_x = mw - 1;
    if (max_y >= mh) max_y = mh - 1;
    int64_t reach = (int64_t)(half16 / 16 + 2);
    for (int32_t y = min_y; y <= max_y; y++) {
        for (int32_t x = min_x; x <= max_x; x++) {
            int64_t px = x - x0, py = y - y0;
            int64_t t = px * dx + py * dy, d2;
            if (t <= 0) {
                d2 = px * px + py * py;
            } else if (t >= len2) {
                int64_t qx = x - x1, qy = y - y1;
                d2 = qx * qx + qy * qy;
            } else {
                int64_t cross = px * dy - py * dx;
                d2 = cross * cross / len2;
            }
            if (d2 > reach * reach) continue;
            int32_t distance16 = (int32_t)isqrt_u64((uint64_t)d2 * 256u);
            int32_t coverage = half16 + 8 - distance16;
            if (coverage <= 0) continue;
            if (coverage > 16) coverage = 16;
            uint8_t value = (uint8_t)(coverage * 255 / 16);
            uint8_t* cell = mask + (size_t)y * (uint32_t)mw + (uint32_t)x;
            if (value > *cell) *cell = value;
        }
    }
}

/* The Minimal-OS hourglass: top bar, bottom bar, one long diagonal, and two
 * short diagonals that stop just before the centre. Units follow the
 * 370x353 logo artwork so every stroke meets its neighbours exactly. */
static void draw_logo_mask(uint8_t* mask, int32_t mw, int32_t mh,
                           int32_t pad, int32_t scale_num, int32_t scale_den,
                           int32_t half16) {
#define LX(v) (pad + (v) * scale_num / scale_den)
    mask_thick_line(mask, mw, mh, LX(0), LX(0), LX(370), LX(0), half16);
    mask_thick_line(mask, mw, mh, LX(0), LX(353), LX(370), LX(353), half16);
    mask_thick_line(mask, mw, mh, LX(370), LX(0), LX(0), LX(353), half16);
    mask_thick_line(mask, mw, mh, LX(0), LX(0), LX(167), LX(155), half16);
    mask_thick_line(mask, mw, mh, LX(370), LX(353), LX(203), LX(197), half16);
#undef LX
}

static void paint_screen_wallpaper(uint32_t* target, const rect_t* area) {
    uint32_t* corner = target + (size_t)area->top * display.width +
                       (uint32_t)area->left;
    uint32_t w = (uint32_t)(area->right - area->left);
    uint32_t h = (uint32_t)(area->bottom - area->top);
    if (wallpaper_source) {
        paint_image_wallpaper(corner, w, h);
        return;
    }
    static const uint8_t colors[6][6] = {
        {9u, 20u, 38u, 31u, 104u, 158u},
        {7u, 27u, 31u, 20u, 111u, 105u},
        {35u, 19u, 12u, 139u, 79u, 39u},
        {12u, 31u, 20u, 83u, 132u, 76u},
        {37u, 17u, 25u, 166u, 72u, 104u},
        {39u, 30u, 12u, 155u, 119u, 47u}
    };
    const uint8_t* palette = colors[wallpaper_style <= 5u
        ? wallpaper_style : 0u];

    /* Diagonal glass gradients with Plasma-style angled light bands. */
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint32_t t = (x * 255u / w + y * 255u / h) / 2u;
            uint32_t red, green, blue;
            if (t < 140u) {
                uint32_t k = t * 255u / 140u;
                red = lerp_channel(palette[0], palette[3] * 3u / 5u, k);
                green = lerp_channel(palette[1], palette[4] / 2u, k);
                blue = lerp_channel(palette[2], palette[5] / 2u, k);
            } else {
                uint32_t k = (t - 140u) * 255u / 115u;
                red = lerp_channel(palette[3] * 3u / 5u, palette[3], k);
                green = lerp_channel(palette[4] / 2u, palette[4], k);
                blue = lerp_channel(palette[5] / 2u, palette[5], k);
            }
            uint32_t nx = x * 1000u / w, ny = y * 1000u / h;
            uint32_t band = 2u * nx + ny;
            uint32_t lift = 0;
            if (band > 1350u && band < 2150u && ny > 140u) lift += 7;
            if (band > 1800u && band < 2600u) lift += 6;
            if (band > 2250u && band < 2750u && ny < 900u) lift += 5;
            red += lift; green += lift * 2u; blue += lift * 2u;
            if (red > 255u) red = 255u;
            if (green > 255u) green = 255u;
            if (blue > 255u) blue = 255u;
            corner[(size_t)y * display.width + x] =
                0xFF000000u | red << 16 | green << 8 | blue;
        }
    }

    /* Hourglass logo, right of centre, built from one connected stroke set. */
    int32_t logo_h = (int32_t)(h * 46u / 100u);
    int32_t scale_num = logo_h, scale_den = 353;
    int32_t logo_w = 370 * scale_num / scale_den;
    int32_t pad = 12;
    int32_t mw = logo_w + pad * 2, mh = logo_h + pad * 2;
    int32_t half16 = (int32_t)(14 * scale_num * 8 / scale_den);
    if (half16 < 24) half16 = 24;
    uint8_t* mask = wm_malloc((size_t)mw * (size_t)mh);
    if (mask) {
        memset(mask, 0, (size_t)mw * (size_t)mh);
        draw_logo_mask(mask, mw, mh, pad, scale_num, scale_den, half16);
        int32_t ox = area->left + (int32_t)(w * 74u / 100u) - mw / 2;
        int32_t oy = area->top + (int32_t)(h * 47u / 100u) - mh / 2;
        for (int32_t y = 0; y < mh; y++) {
            for (int32_t x = 0; x < mw; x++) {
                uint32_t cover = mask[(size_t)y * (uint32_t)mw + (uint32_t)x];
                if (!cover) continue;
                put_pixel(ox + x, oy + y,
                          ((cover * 0x34u / 255u) << 24) | 0x00DCEBF7u);
            }
        }
        wm_free(mask);
    }
}

/* Every screen shows the whole picture. */
static void paint_wallpaper(uint32_t* target) {
    uint32_t* saved = canvas;
    rect_t saved_clip = clip;
    canvas = target;
    if (screen_count > 1u)
        for (size_t i = 0; i < (size_t)display.width * display.height; i++)
            target[i] = 0xFF000000u;
    for (uint32_t i = 0; i < screen_count; i++) {
        clip = screens[i].area;
        paint_screen_wallpaper(target, &screens[i].area);
    }
    canvas = saved;
    clip = saved_clip;
}

static void draw_desktop_icons(void);
static rect_t desktop_icon_highlight(uint32_t index);

/* Desktop icons: 0 Home, 1 System, then the items of the user's Desktop
 * folder. Applications are not put on the desktop by themselves; the user
 * adds them there (Add to desktop makes a shortcut in the Desktop folder). */
static uint32_t desktop_icon_count(void) {
    return MOSDESK_DESKTOP_ICON_FIRST_ITEM + desktop_file_count;
}

static void ensure_wallpaper(void) {
    if (!wallpaper || painted_wallpaper_style == wallpaper_style) return;
    paint_wallpaper(wallpaper);
    painted_wallpaper_style = wallpaper_style;
    wallpaper_generation++;
}

static void copy_wallpaper(uint32_t* target) {
    if (wallpaper)
        copy_pixels(target, wallpaper,
                    (size_t)display.width * display.height);
    else
        paint_wallpaper(target);
}

static uint64_t desktop_signature(void) {
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, wallpaper_generation);
    hash = hash_u64(hash, desktop_apps_generation);
    hash = hash_u64(hash, ((uint64_t)display.width << 32) | display.height);
    hash = hash_bytes(hash, &desk, sizeof(desk));
    /* Without a desktop layer the icons are drawn straight into the scene,
     * hover highlight included. */
    if (!desktop_layer) hash = hash_u64(hash, hover_desktop_icon);
    hash = hash_bytes(hash, desktop_settings.desktop_icon_x,
                      sizeof(desktop_settings.desktop_icon_x));
    hash = hash_bytes(hash, desktop_settings.desktop_icon_y,
                      sizeof(desktop_settings.desktop_icon_y));
    return hash;
}

static void draw_desktop(uint32_t* target) {
    uint32_t* saved = canvas;
    rect_t saved_clip = clip;
    clip = (rect_t){0};
    copy_wallpaper(target);
    canvas = target;
    draw_desktop_icons();
    canvas = saved;
    clip = saved_clip;
}

/* Keeps the desktop layer (wallpaper and icons) current. A change of layout
 * redraws all of it; the hover highlight moving redraws only the one or two
 * icons involved and reports them in `changed` (two rectangles). */
static uint32_t desktop_layer_hover = UINT32_MAX;

static uint32_t update_desktop_layer(rect_t* changed) {
    if (!desktop_layer) return 0;
    uint64_t signature = desktop_signature();
    if (signature != desktop_layer_signature) {
        draw_desktop(desktop_layer);
        desktop_layer_signature = signature;
        desktop_layer_hover = hover_desktop_icon;
        return 0;
    }
    if (desktop_layer_hover == hover_desktop_icon) return 0;
    const uint32_t icons[2] = {desktop_layer_hover, hover_desktop_icon};
    desktop_layer_hover = hover_desktop_icon;
    uint32_t count = 0;
    uint32_t* saved = canvas;
    canvas = desktop_layer;
    for (uint32_t i = 0; i < 2u; i++) {
        if (icons[i] >= desktop_icon_count()) continue;
        rect_t area = desktop_icon_highlight(icons[i]);
        if (area.left < 0) area.left = 0;
        if (area.top < 0) area.top = 0;
        if (area.right > (int32_t)display.width)
            area.right = (int32_t)display.width;
        if (area.bottom > (int32_t)display.height)
            area.bottom = (int32_t)display.height;
        if (area.left >= area.right || area.top >= area.bottom) continue;
        for (int32_t y = area.top; y < area.bottom; y++) {
            size_t offset = (size_t)y * display.width + (uint32_t)area.left;
            copy_pixels(desktop_layer + offset, wallpaper + offset,
                        (size_t)(area.right - area.left));
        }
        clip = area;
        draw_desktop_icons();
        changed[count++] = area;
    }
    clip = (rect_t){0};
    canvas = saved;
    return count;
}

/* The desktop into the canvas (the part of it inside the clip). */
static void compose_desktop(void) {
    if (!desktop_layer) {
        draw_desktop(canvas);
        return;
    }
    if (!clip.right) {
        copy_pixels(canvas, desktop_layer,
                    (size_t)display.width * display.height);
        return;
    }
    for (int32_t y = clip.top; y < clip.bottom; y++) {
        size_t offset = (size_t)y * display.width + (uint32_t)clip.left;
        copy_pixels(canvas + offset, desktop_layer + offset,
                    (size_t)(clip.right - clip.left));
    }
}

static void draw_custom_icon(const uint32_t* icon, int32_t x, int32_t y,
                             uint32_t size) {
    if (!icon || !size) return;
    for (uint32_t dy = 0; dy < size; dy++) {
        uint32_t source_y = dy * DESKTOP_ICON_SIZE / size;
        for (uint32_t dx = 0; dx < size; dx++) {
            uint32_t source_x = dx * DESKTOP_ICON_SIZE / size;
            uint32_t color = icon[source_y * DESKTOP_ICON_SIZE + source_x];
            if (color >> 24u)
                put_pixel(x + (int32_t)dx, y + (int32_t)dy, color);
        }
    }
}

static void desktop_icon_position(uint32_t index, int32_t* x, int32_t* y) {
    if (index < MOSDESK_DESKTOP_ICON_COUNT &&
        desktop_settings.desktop_icon_x[index] != UINT32_MAX &&
        desktop_settings.desktop_icon_y[index] != UINT32_MAX) {
        uint32_t max_x = desk_width() > 84 ? (uint32_t)desk_width() - 84u : 0u;
        uint32_t work_height = (uint32_t)(panel_top() - desk.top);
        uint32_t max_y = work_height > 90u ? work_height - 90u : 0u;
        uint32_t saved_x = desktop_settings.desktop_icon_x[index];
        uint32_t saved_y = desktop_settings.desktop_icon_y[index];
        *x = desk.left + (int32_t)(saved_x > max_x ? max_x : saved_x);
        *y = desk.top + (int32_t)(saved_y > max_y ? max_y : saved_y);
        return;
    }
    if (index < 2u) {
        *x = desk.left + 24;
        *y = desk.top + 14 + (int32_t)index * 98;
        return;
    }
    index -= 2u;
    uint32_t desk_w = (uint32_t)desk_width(), desk_h = (uint32_t)desk_height();
    uint32_t columns = desk_w > 112u ? (desk_w - 112u) / 88u : 1u;
    uint32_t rows = desk_h > TASKBAR_HEIGHT + 24u
        ? (desk_h - TASKBAR_HEIGHT - 24u) / 98u : 1u;
    if (!columns) columns = 1u;
    if (!rows) rows = 1u;
    uint32_t column = index / rows;
    uint32_t row = index % rows;
    *x = desk.left + 112 + (int32_t)column * 88;
    *y = desk.top + 14 + (int32_t)row * 98;
}

/* Index of the desktop icon under a point (see desktop_icon_count). */
static uint32_t desktop_icon_at(int32_t px, int32_t py) {
    for (uint32_t i = 0; i < desktop_icon_count(); i++) {
        int32_t x, y;
        desktop_icon_position(i, &x, &y);
        if (px >= x - 10 && px < x + 74 && py >= y - 4 && py < y + 90)
            return i;
    }
    return UINT32_MAX;
}

static click_action_t desktop_shortcut_at(int32_t px, int32_t py,
                                          uint32_t* app_index) {
    uint32_t index = desktop_icon_at(px, py);
    if (index == UINT32_MAX) return CLICK_ACTION_NONE;
    if (index == 0u) return CLICK_ACTION_HOME;
    if (index == 1u) return CLICK_ACTION_SYSTEM;
    if (app_index) *app_index = index - MOSDESK_DESKTOP_ICON_FIRST_ITEM;
    return CLICK_ACTION_DESKTOP_FILE;
}

/* The path a desktop shortcut stands for, or NULL. */
static const char* desktop_shortcut_path(click_action_t action,
                                         uint32_t index) {
    if (action == CLICK_ACTION_HOME) return user_home;
    if (action == CLICK_ACTION_SYSTEM) return "0:/";
    if (action == CLICK_ACTION_APPLICATION && index < desktop_app_count)
        return desktop_apps[index].path;
    if (action == CLICK_ACTION_DESKTOP_FILE && index < desktop_file_count)
        return desktop_files[index].path;
    return NULL;
}

/* The hover highlight behind desktop icon `index`. */
static rect_t desktop_icon_highlight(uint32_t index) {
    int32_t x = 0, y = 0;
    desktop_icon_position(index, &x, &y);
    return (rect_t){x - 10, y - 4, x + 74, y + 90};
}

static void draw_desktop_icons(void) {
    rect_t bounds = draw_bounds();
    for (uint32_t i = 0; i < desktop_icon_count(); i++) {
        int32_t x, y;
        desktop_icon_position(i, &x, &y);
        /* Icon, label and highlight all sit well inside this box. */
        if (x - 48 >= bounds.right || x + 112 <= bounds.left ||
            y - 16 >= bounds.bottom || y + 104 <= bounds.top)
            continue;
        if (hover_desktop_icon == i) {
            if (ui_style == MOSDESK_UI_STYLE_AERO) {
                /* Windows 7 style: pale blue glass with a light edge. */
                fill_rounded_rect(x - 10, y - 4, 84, 94, 4, 0x90B9D7F3u);
                fill_rounded_rect(x - 9, y - 3, 82, 92, 3, 0x38569DE5u);
                fill_rounded_rect(x - 8, y - 2, 80, 44, 3, 0x22FFFFFFu);
            } else {
                fill_rounded_rect(x - 10, y - 4, 84, 94, 8, 0x30FFFFFFu);
                fill_rounded_rect(x - 9, y - 3, 82, 92, 7, 0x18000000u);
            }
        }
        const desktop_file_t* file = i >= MOSDESK_DESKTOP_ICON_FIRST_ITEM
            ? &desktop_files[i - MOSDESK_DESKTOP_ICON_FIRST_ITEM] : NULL;
        const char* name = i == 0u ? "Home" : i == 1u ? "System"
            : file->label;
        if (!file) {
            wm_icon(x, y, i == 0u ? MOSWM_ICON_HOME : MOSWM_ICON_COMPUTER, 64u);
        } else if (file->has_icon) {
            draw_custom_icon(file->icon_pixels, x + 8, y + 6, 48u);
        } else if (file->target[0]) {
            wm_icon(x + 4, y + 2,
                    icon_for_entry(file->target_type, file->target), 56u);
        } else {
            wm_icon(x + 4, y + 2, icon_for_entry(file->type, file->name),
                    56u);
        }
        if (file && file->target[0]) {
            /* Shortcut badge: a small arrow in the bottom-left corner. */
            fill_rounded_rect(x + 6, y + 42, 17, 17, 3, 0xFFFFFFFFu);
            stroke_rect(x + 6, y + 42, 17, 17, 0xFF8899A6u);
            for (int32_t t = 0; t < 2; t++) {
                draw_wallpaper_line(x + 10, y + 54 + t, x + 18, y + 46 + t,
                                    0xFF2F6FB5u);
                draw_wallpaper_line(x + 13 + t, y + 46, x + 19, y + 46,
                                    0xFF2F6FB5u);
                draw_wallpaper_line(x + 18 + t, y + 46, x + 18 + t, y + 52,
                                    0xFF2F6FB5u);
            }
        }
        char label[DESKTOP_APP_NAME_SIZE];
        fit_text_px(label, sizeof(label), name, 86, 2u);
        int32_t label_x = x + 32 - (int32_t)moswm_text_width(label, 2u) / 2;
        if (label_x < 2) label_x = 2;
        wm_text(label_x, y + 68, label, 0xFFF2F6F8u, 0x99000000u, 2u);
    }
}

static cached_window_t* cache_for(uint32_t id) {
    for (uint32_t i = 0; i < MAX_WINDOWS; i++) {
        if (cache[i].id == id) return &cache[i];
    }
    for (uint32_t i = 0; i < MAX_WINDOWS; i++) {
        if (!cache[i].id) {
            cache[i].id = id;
            start_open_animation(&cache[i]);
            return &cache[i];
        }
    }
    return NULL;
}

static void release_mapping(cached_window_t* entry);

static void remove_missing_cache(const syscall_window_info_t* windows,
                                 uint64_t count) {
    for (uint32_t i = 0; i < MAX_WINDOWS; i++) {
        cached_window_t* entry = &cache[i];
        if (!entry->id) continue;
        bool found = false;
        for (uint64_t j = 0; j < count; j++) {
            if (windows[j].id == entry->id) {
                found = true;
                break;
            }
        }
        if (!found) {
            /* A closing animation takes over the pixels. */
            if (!start_close_animation(entry)) wm_free(entry->pixels);
            release_mapping(entry);
            memset(entry, 0, sizeof(*entry));
        }
    }
}

/* Unmaps the shared frames of a window (the ghost of a closing window has
 * its own copy by then). */
static void release_mapping(cached_window_t* entry) {
    if (entry->map_base) mos_vm_unmap(entry->map_base, entry->map_len);
    entry->map_base = NULL;
    entry->map_len = 0;
    entry->view = NULL;
}

static void note_damage(cached_window_t* entry, uint32_t x, uint32_t y,
                        uint32_t w, uint32_t h) {
    if (!w || !h) return;
    if (!entry->damage_w) {
        entry->damage_x = x; entry->damage_y = y;
        entry->damage_w = w; entry->damage_h = h;
        return;
    }
    uint32_t x2 = entry->damage_x + entry->damage_w;
    uint32_t y2 = entry->damage_y + entry->damage_h;
    if (x < entry->damage_x) entry->damage_x = x;
    if (y < entry->damage_y) entry->damage_y = y;
    if (x + w > x2) x2 = x + w;
    if (y + h > y2) y2 = y + h;
    entry->damage_w = x2 - entry->damage_x;
    entry->damage_h = y2 - entry->damage_y;
}

/* Does every pixel of the rectangle have full alpha? */
static bool rect_opaque(const uint32_t* pixels, uint32_t stride_px,
                        uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    for (uint32_t row = y; row < y + h; row++) {
        const uint32_t* line = pixels + (size_t)row * stride_px;
        for (uint32_t col = x; col < x + w; col++)
            if (line[col] >> 24 != 255u) return false;
    }
    return true;
}

static bool refresh_frame(cached_window_t* entry,
                          const syscall_window_info_t* info) {
    bool resized = entry->width != info->width || entry->height != info->height;
    if (!resized && entry->frame_version == info->frame_version) return true;
    if (info->width > SIZE_MAX / info->height / sizeof(uint32_t))
        return false;

    /* What changed, and whether the program shares its frames (a kernel
     * without the call just uses the copy path below). */
    syscall_window_shared_t state;
    bool have_state = mos_window_take_damage(info->id, &state) == SYS_SUCCESS;
    if (resized || !have_state || entry->frame_version == UINT32_MAX) {
        entry->damage_w = 0;
        note_damage(entry, 0, 0, info->width, info->height);
    } else {
        uint32_t dx = state.damage_x, dy = state.damage_y;
        uint32_t dw = state.damage_width, dh = state.damage_height;
        if (dx > info->width || dy > info->height ||
            dw > info->width - dx || dh > info->height - dy) {
            dx = 0; dy = 0; dw = info->width; dh = info->height;
        }
        note_damage(entry, dx, dy, dw, dh);
    }

    bool shared = have_state && state.buffer_count == SYSCALL_WINDOW_SHARED_BUFFERS;
    if (shared && (!entry->map_base || entry->map_generation != state.generation)) {
        syscall_window_shared_t mapped;
        memset(&mapped, 0, sizeof(mapped));
        if (mos_window_map_frame(info->id, &mapped) != SYS_SUCCESS) {
            shared = false;                 /* out of memory, say: copy instead */
        } else if (mapped.width != info->width || mapped.height != info->height) {
            /* Resized again since the list was read: next frame. */
            mos_vm_unmap((void*)(uintptr_t)mapped.address,
                         (size_t)(mapped.buffer_stride * 2u));
            return false;
        } else {
            release_mapping(entry);
            entry->map_base = (uint8_t*)(uintptr_t)mapped.address;
            entry->map_len = (size_t)(mapped.buffer_stride * 2u);
            entry->map_stride = (uint32_t)mapped.buffer_stride;
            entry->map_generation = mapped.generation;
            /* No private copy any more. */
            wm_free(entry->pixels);
            entry->pixels = NULL;
            entry->damage_w = 0;
            note_damage(entry, 0, 0, info->width, info->height);
        }
    }
    if (shared) {
        entry->width = info->width;
        entry->height = info->height;
        entry->view = (const uint32_t*)(entry->map_base +
                      (size_t)(state.front < 2u ? state.front : 0u) * entry->map_stride);
        /* Only the damaged part can have changed its alpha. */
        if (entry->frame_version == UINT32_MAX || !entry->opaque) {
            entry->opaque = rect_opaque(entry->view, info->width, 0, 0,
                                        info->width, info->height);
        } else {
            entry->opaque = rect_opaque(entry->view, info->width, entry->damage_x,
                                        entry->damage_y, entry->damage_w,
                                        entry->damage_h);
        }
        entry->frame_version = info->frame_version;
        return true;
    }

    /* Copy path: the kernel copies the whole frame out. */
    if (entry->map_base) {
        release_mapping(entry);
        resized = true;
    }
    if (resized || !entry->pixels) {
        size_t bytes = (size_t)info->width * info->height * sizeof(uint32_t);
        uint32_t* pixels = wm_malloc(bytes);
        if (!pixels) return false;
        memset(pixels, 0, bytes);
        wm_free(entry->pixels);
        entry->pixels = pixels;
        entry->width = info->width;
        entry->height = info->height;
        entry->frame_version = UINT32_MAX;
        entry->damage_w = 0;
        note_damage(entry, 0, 0, info->width, info->height);
    }
    syscall_window_frame_t frame = {
        .width = info->width,
        .height = info->height,
        .pitch = info->width * sizeof(uint32_t),
        .pixels = entry->pixels
    };
    if (mos_window_get_frame(info->id, &frame) != SYS_SUCCESS) return false;
    entry->frame_version = info->frame_version;
    size_t pixel_count = (size_t)info->width * info->height;
    size_t checked = 0;
    while (checked < pixel_count && entry->pixels[checked] >> 24 == 255u)
        checked++;
    entry->opaque = checked == pixel_count;
    return true;
}

static void refresh_window_icon(cached_window_t* entry, bool force) {
    if (!entry || (entry->icon_checked && !force)) return;
    uint64_t result = mos_window_get_icon(entry->id, entry->icon_pixels);
    if (result == SYS_SUCCESS) {
        entry->has_icon = true;
        entry->icon_sum = 0;
        for (uint32_t i = 0; i < SYSCALL_WINDOW_ICON_PIXELS; i++)
            entry->icon_sum = entry->icon_sum * 31u + entry->icon_pixels[i];
    } else {
        /* No icon set, or a kernel without window icons: use the default. */
        entry->has_icon = false;
    }
    entry->icon_checked = true;
}

/* A program that sets no window icon gets the one in its .run file, found
 * through the process that owns the window. Looked up once per window. */
#define PROGRAM_ICON_UNKNOWN 0u
#define PROGRAM_ICON_NONE 1u
#define PROGRAM_ICON_FOUND 2u
#define PROGRAM_ICON_SETTINGS 3u        /* one of mosWM's own icons */
#ifdef SYS_TASK_LIST
static uint32_t find_program_icon(uint64_t pid, uint32_t* pixels) {
    static syscall_task_info_t tasks[128];
    int64_t count = (int64_t)mos_syscall3(SYS_TASK, SYS_TASK_LIST,
        (uint64_t)(uintptr_t)tasks, sizeof(tasks) / sizeof(tasks[0]));
    for (int64_t i = 0; i < count &&
         i < (int64_t)(sizeof(tasks) / sizeof(tasks[0])); i++) {
        if (tasks[i].pid != pid) continue;
        /* "0:/programs/mos_edit.run@1000000005B [pid 8]" */
        char path[sizeof(tasks[i].name)];
        uint32_t length = 0;
        while (length + 1u < sizeof(path) && tasks[i].name[length] &&
               tasks[i].name[length] != '@') {
            path[length] = tasks[i].name[length];
            length++;
        }
        path[length] = '\0';
        for (uint32_t k = 0; k < desktop_app_count; k++) {
            if (strcmp(desktop_apps[k].path, path)) continue;
            if (desktop_apps[k].has_icon)
                memcpy(pixels, desktop_apps[k].icon_pixels,
                       sizeof(desktop_apps[k].icon_pixels));
            if (desktop_apps[k].has_icon) return PROGRAM_ICON_FOUND;
        }
        return !strcmp(path, SETTINGS_PROGRAM) ? PROGRAM_ICON_SETTINGS
            : read_bundle_icon(path, pixels) ? PROGRAM_ICON_FOUND
                                             : PROGRAM_ICON_NONE;
    }
    return PROGRAM_ICON_NONE;
}
#else
static uint32_t find_program_icon(uint64_t pid, uint32_t* pixels) {
    (void)pid;
    (void)pixels;
    return PROGRAM_ICON_NONE;
}
#endif

static void use_program_icon(cached_window_t* entry, uint64_t pid) {
    if (!entry || entry->has_icon || entry->id == browser_window_id) return;
    if (entry->program_icon == PROGRAM_ICON_UNKNOWN)
        entry->program_icon = find_program_icon(pid, entry->icon_pixels);
    if (entry->program_icon != PROGRAM_ICON_FOUND) return;
    entry->has_icon = true;
    entry->icon_sum = 1u;
}

static uint32_t window_mode(const syscall_window_info_t* info) {
    if (info->flags & SYSCALL_WINDOW_MINIMIZED) return MODE_MINIMIZED;
    if (info->flags & SYSCALL_WINDOW_FULLSCREEN) return MODE_FULLSCREEN;
    if (info->flags & SYSCALL_WINDOW_MAXIMIZED) return MODE_MAXIMIZED;
    return MODE_NORMAL;
}

static void save_bounds(cached_window_t* entry,
                        const syscall_window_info_t* info) {
    entry->saved_x = info->x;
    entry->saved_y = info->y;
    entry->saved_width = info->width;
    entry->saved_height = info->height;
}

static uint32_t mode_event(uint32_t mode) {
    if (mode == MODE_MINIMIZED) return SYSCALL_WINDOW_EVENT_MINIMIZED;
    if (mode == MODE_MAXIMIZED) return SYSCALL_WINDOW_EVENT_MAXIMIZED;
    if (mode == MODE_NORMAL) return SYSCALL_WINDOW_EVENT_RESTORED;
    return 0;
}

static void post_simple_event(uint32_t id, uint32_t type) {
    syscall_window_event_t event = {.type = type};
    uint64_t result = mos_window_post_event(id, &event);
    if (result == SYS_ERR_BUSY)
        strcpy(status_message, "The program is not responding");
}

/* The screen a window belongs to: the one its middle is on, or the pointer
 * while it is being dragged. */
static const screen_t* window_screen(const syscall_window_info_t* info) {
    if (dragging_id && dragging_id == info->id)
        return screen_at(cursor_x, cursor_y);
    return screen_at((int32_t)info->x + (int32_t)info->width / 2,
                     (int32_t)info->y + (int32_t)info->height / 2);
}

static bool set_window_mode(const syscall_window_info_t* info,
                            cached_window_t* entry, uint32_t mode) {
    if (!info || !entry) return false;
    uint32_t previous_mode = entry->last_mode;
    uint32_t flags = info->flags & ~(SYSCALL_WINDOW_MINIMIZED |
                                     SYSCALL_WINDOW_MAXIMIZED |
                                     SYSCALL_WINDOW_FULLSCREEN);
    if (mode == MODE_MINIMIZED) flags |= SYSCALL_WINDOW_MINIMIZED;
    else if (mode == MODE_MAXIMIZED) flags |= SYSCALL_WINDOW_MAXIMIZED;
    else if (mode == MODE_FULLSCREEN) flags |= SYSCALL_WINDOW_FULLSCREEN;

    if (mode != MODE_NORMAL && previous_mode == MODE_NORMAL)
        save_bounds(entry, info);
    if (mode == MODE_MINIMIZED && previous_mode != MODE_MINIMIZED)
        start_minimize_animation(info, entry);
    if (mos_window_set_flags(info->id, flags) != SYS_SUCCESS) return false;
    entry->last_mode = mode;
    if (previous_mode == MODE_MINIMIZED && mode != MODE_MINIMIZED)
        start_restore_animation(entry);

    if (mode == MODE_FULLSCREEN || mode == MODE_MAXIMIZED) {
        const screen_t* screen = window_screen(info);
        rect_t area = mode == MODE_FULLSCREEN ? screen->area
                                              : work_area(screen);
        uint32_t width = (uint32_t)(area.right - area.left);
        uint32_t height = (uint32_t)(area.bottom - area.top);
        if (mode == MODE_MAXIMIZED) {
            if (width <= 2u || height <= TITLE_HEIGHT + 2u) return false;
            width -= 2u;
            height -= TITLE_HEIGHT + 2u;
        }
        return mos_window_set_bounds(info->id, (uint32_t)area.left,
                                     (uint32_t)area.top, width, height) ==
               SYS_SUCCESS;
    }
    if (mode == MODE_NORMAL && previous_mode != MODE_NORMAL &&
        entry->saved_width && entry->saved_height) {
        bool restored = mos_window_set_bounds(info->id, entry->saved_x,
            entry->saved_y, entry->saved_width, entry->saved_height) ==
            SYS_SUCCESS;
        entry->saved_width = 0;
        entry->saved_height = 0;
        return restored;
    }
    return true;
}

static void sync_window_modes(syscall_window_info_t* windows, uint64_t count) {
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t* info = &windows[i];
        cached_window_t* entry = cache_for(info->id);
        if (!entry) continue;
        uint32_t requested = window_mode(info);
        if (requested == entry->last_mode) continue;
        uint32_t event = mode_event(requested);
        if (!set_window_mode(info, entry, requested)) {
            strcpy(status_message, "Window state update failed");
            continue;
        }
        if (event) post_simple_event(info->id, event);
    }
}

static void draw_chrome_text(const syscall_window_info_t* info,
                             const cached_window_t* entry);

/* Frosted glass behind a see-through window's content (the rows above
 * the rounded bottom corners; those belong to the frame). */
/* A full-screen window has no frame: its content is the whole screen.
 * Every other window has a title bar and a one-pixel border, and its
 * position is the frame's top-left corner. */
static bool borderless(const syscall_window_info_t* info) {
    return (info->flags & SYSCALL_WINDOW_FULLSCREEN) &&
           !(info->flags & SYSCALL_WINDOW_MINIMIZED);
}
static int32_t content_left(const syscall_window_info_t* info) {
    return (int32_t)info->x + (borderless(info) ? 0 : 1);
}
static int32_t content_top(const syscall_window_info_t* info) {
    return (int32_t)info->y + (borderless(info) ? 0 : (int32_t)TITLE_HEIGHT + 1);
}
static int32_t frame_right(const syscall_window_info_t* info) {
    return (int32_t)info->x + (int32_t)info->width + (borderless(info) ? 0 : 2);
}
static int32_t frame_bottom(const syscall_window_info_t* info) {
    return (int32_t)info->y + (int32_t)info->height +
           (borderless(info) ? 0 : (int32_t)TITLE_HEIGHT + 2);
}
static int32_t title_height_of(const syscall_window_info_t* info) {
    return borderless(info) ? 0 : (int32_t)TITLE_HEIGHT;
}

/* The window that fills the main screen when nothing (another window, a
 * menu, a dialog) is over it: the taskbar is hidden and clicks there are
 * its. It has the focus, or the focus is on another screen. */
static const syscall_window_info_t* fullscreen_front(
        const syscall_window_info_t* windows, uint64_t count);

static void window_content_glass(int32_t x, int32_t y, int32_t width, int32_t height,
                                 uint32_t tint, uint32_t alpha) {
    int32_t rows = height - (int32_t)CORNER_RADIUS;
    for (int32_t row = 0; row < rows; row++)
        glass_span(x, x + width, y + row, tint, alpha, 0u);
}

static void composite_borderless(const syscall_window_info_t* info,
                                 cached_window_t* entry) {
    int32_t x = (int32_t)info->x, y = (int32_t)info->y;
    rect_t bounds = draw_bounds();
    if (!entry || !ENTRY_PIXELS(entry)) {
        fill_rect(x, y, (int32_t)info->width, (int32_t)info->height, 0xFF000000u);
        return;
    }
    int32_t first = x < bounds.left ? bounds.left - x : 0;
    int32_t last = (int32_t)info->width;
    if (x + last > bounds.right) last = bounds.right - x;
    if (last <= first) return;
    for (uint32_t py = 0; py < info->height; py++) {
        int32_t dy = y + (int32_t)py;
        if (dy < bounds.top || dy >= bounds.bottom) continue;
        const uint32_t* source = ENTRY_PIXELS(entry) + (size_t)py * info->width;
        uint32_t* target = canvas + (size_t)dy * display.width + x;
        if (entry->opaque) {
            copy_pixels(target + first, source + first, (size_t)(last - first));
            continue;
        }
        for (int32_t px = first; px < last; px++) {
            uint32_t color = source[px];
            target[px] = color >> 24 == 255u ? color : alpha_blend(color, target[px]);
        }
    }
}

static void composite_window(const syscall_window_info_t* info,
                             cached_window_t* entry) {
    if (borderless(info)) {
        composite_borderless(info, entry);
        return;
    }
    int32_t x = (int32_t)info->x;
    int32_t y = (int32_t)info->y;
    int32_t outer_width = (int32_t)info->width + 2;
    int32_t outer_height = (int32_t)info->height + (int32_t)TITLE_HEIGHT + 2;
    if (x >= (int32_t)display.width || y >= (int32_t)display.height ||
        x + outer_width <= 0 || y + outer_height <= 0)
        return;

    bool window_focused = info->id == focused_id;
    /* Only the fringe of the two shadows is ever seen: an opaque border
     * covers everything between the window's rounded corners. */
    const int32_t body[4] = {x, y + (int32_t)CORNER_RADIUS, x + outer_width,
                             y + outer_height - (int32_t)CORNER_RADIUS};
    const int32_t* covered = info->style.border >> 24 == 255u ? body : NULL;
    /* Likewise the frame and background behind an opaque window surface:
     * only the edge and the rounded bottom corners show. */
    const int32_t content[4] = {
        x + 1, y + (int32_t)TITLE_HEIGHT + 1, x + 1 + (int32_t)info->width,
        y + (int32_t)TITLE_HEIGHT + 1 + (int32_t)info->height -
            (int32_t)CORNER_RADIUS};
    const int32_t* filled = entry && ENTRY_PIXELS(entry) && entry->opaque
        ? content : NULL;
    if (ui_style == MOSDESK_UI_STYLE_AERO) {
        /* Glass frame: the title bar plus a border a few pixels wide that
         * reaches outside the window (inside the shadow margin, so damage
         * tracking still covers it). Its colour comes from the accent,
         * whatever style the application asked for, as in Windows 7. */
        const int32_t border = 4;
        const int32_t glass_hole[4] = {
            x + 1, y + (int32_t)TITLE_HEIGHT + 1,
            x + 1 + (int32_t)info->width,
            y + (int32_t)TITLE_HEIGHT + 1 + (int32_t)info->height -
                (int32_t)CORNER_RADIUS};
        fill_rounded_rect_around(x - border - 3, y - border, outer_width +
                                 2 * border + 6, outer_height + 2 * border + 7,
                                 12u, 0x14000000u, glass_hole);
        fill_rounded_rect_around(x - border - 1, y - border + 1, outer_width +
                                 2 * border + 2, outer_height + 2 * border + 2,
                                 10u, window_focused ? 0x40000000u
                                                     : 0x22000000u,
                                 glass_hole);
        glass_rounded(x - border, y - border, outer_width + 2 * border,
                      outer_height + 2 * border, 8u,
                      0xFF000000u | (accent_color & 0x00FFFFFFu),
                      window_focused ? 0x78u : 0x48u,
                      window_focused ? 0x58u : 0x30u,
                      (int32_t)TITLE_HEIGHT / 2 + border, glass_hole);
        /* Dark outer edge, light inner edge. */
        stroke_rounded_rect(x - border, y - border, outer_width + 2 * border,
                            outer_height + 2 * border, 8u,
                            window_focused ? 0xB0182838u : 0x80304050u);
        stroke_rounded_rect(x - border + 1, y - border + 1,
                            outer_width + 2 * border - 2,
                            outer_height + 2 * border - 2, 7u, 0x60FFFFFFu);
        if (!filled) {
            if (window_background == MOSDESK_WINDOW_BG_GLASS)
                /* glass in the accent colour, like the frame */
                window_content_glass(x + 1, y + (int32_t)TITLE_HEIGHT + 1,
                                     (int32_t)info->width, (int32_t)info->height,
                                     0xFF000000u | (accent_color & 0x00FFFFFFu),
                                     window_focused ? 0x60u : 0x48u);
            else
                fill_rect(x + 1, y + (int32_t)TITLE_HEIGHT + 1,
                          (int32_t)info->width, (int32_t)info->height,
                          0xFF000000u | info->style.content_background);
        }
        stroke_rect(x - 1, y + (int32_t)TITLE_HEIGHT - 1, outer_width + 2,
                    (int32_t)info->height + 4, 0x58FFFFFFu);
        stroke_rect(x, y + (int32_t)TITLE_HEIGHT, outer_width,
                    (int32_t)info->height + 2, 0xA0243447u);
    } else if (liquid_style()) {
        /* Liquid Glass: a dark glass frame with large corners and a lit
         * rim; the title bar is part of the glass. */
        const int32_t glass_hole[4] = {
            x + 1, y + (int32_t)TITLE_HEIGHT + 1,
            x + 1 + (int32_t)info->width,
            y + (int32_t)TITLE_HEIGHT + 1 + (int32_t)info->height -
                (int32_t)CORNER_RADIUS};
        fill_rounded_rect_around(x - 6, y - 2, outer_width + 12,
                                 outer_height + 14, 18u, 0x18000000u,
                                 glass_hole);
        fill_rounded_rect_around(x - 3, y + 1, outer_width + 6,
                                 outer_height + 6, 15u,
                                 window_focused ? 0x40000000u : 0x24000000u,
                                 glass_hole);
        glass_rounded(x - 2, y - 2, outer_width + 4, outer_height + 4, 14u,
                      0xFF161A1Fu, window_focused ? 0x90u : 0x70u,
                      window_focused ? 0x20u : 0x10u,
                      (int32_t)TITLE_HEIGHT / 2, glass_hole);
        fill_gradient_rounded(x - 1, y - 1, outer_width + 2, 14, 13u,
                              window_focused ? 0x2CFFFFFFu : 0x18FFFFFFu,
                              0x00FFFFFFu);
        stroke_rounded_rect(x - 3, y - 3, outer_width + 6, outer_height + 6,
                            15u, 0x38000000u);
        stroke_rounded_rect(x - 2, y - 2, outer_width + 4, outer_height + 4,
                            14u, window_focused ? 0x70FFFFFFu : 0x40FFFFFFu);
        fill_rect(x + 12, y - 2, outer_width - 24, 1,
                  window_focused ? 0x90FFFFFFu : 0x50FFFFFFu);
        if (!filled) {
            /* A see-through window (easyui's Liquid look, say) has the
             * glass behind its content too, not a flat colour - unless
             * Settings asks for solid window backgrounds. The rows by the
             * rounded bottom corners are the frame's glass. */
            if (window_background == MOSDESK_WINDOW_BG_SOLID)
                fill_rect(x + 1, y + (int32_t)TITLE_HEIGHT + 1, (int32_t)info->width,
                          (int32_t)info->height - (int32_t)CORNER_RADIUS, 0xFF161A1Fu);
            else
                window_content_glass(x + 1, y + (int32_t)TITLE_HEIGHT + 1,
                                     (int32_t)info->width, (int32_t)info->height,
                                     0xFF161A1Fu, window_focused ? 0x70u : 0x58u);
        }
        fill_rect(x + 1, y + (int32_t)TITLE_HEIGHT, outer_width - 2, 1,
                  0x28FFFFFFu);
    } else {
    fill_rounded_rect_around(x - 4, y - 1, outer_width + 8,
                             outer_height + 10, CORNER_RADIUS + 4u,
                             0x16000000u, covered);
    fill_rounded_rect_around(x - 1, y + 2, outer_width + 2, outer_height + 4,
                             CORNER_RADIUS + 1u,
                             window_focused ? 0x40000000u : 0x24000000u,
                             covered);
    /* Glass backgrounds: a see-through window gets frosted glass behind
     * its content instead of the flat content colour. */
    bool modern_glass = !filled && window_background == MOSDESK_WINDOW_BG_GLASS &&
                        entry && ENTRY_PIXELS(entry);
    const int32_t* behind = modern_glass ? content : filled;
    fill_rounded_rect_around(x, y, outer_width, outer_height, CORNER_RADIUS,
                             info->style.border, behind);
    fill_rounded_rect_around(x + 1, y + 1, outer_width - 2, outer_height - 2,
                             CORNER_RADIUS - 1u,
                             info->style.content_background, behind);
    if (modern_glass)
        window_content_glass(x + 1, y + (int32_t)TITLE_HEIGHT + 1, (int32_t)info->width,
                             (int32_t)info->height,
                             0xFF000000u | (info->style.content_background & 0x00FFFFFFu),
                             window_focused ? 0x90u : 0x78u);
    fill_rect(x + 1, y + (int32_t)TITLE_HEIGHT, outer_width - 2, 2,
              info->style.title_bar);
    fill_rounded_rect(x + 1, y + 1, outer_width - 2,
                      (int32_t)TITLE_HEIGHT, CORNER_RADIUS - 1u,
                      info->style.title_bar);
    fill_rect(x + 1,
              y + 1 + (int32_t)TITLE_HEIGHT -
                  (int32_t)(CORNER_RADIUS - 1u),
              outer_width - 2, (int32_t)(CORNER_RADIUS - 1u),
              info->style.title_bar);
    fill_rect(x + 1, y + (int32_t)TITLE_HEIGHT - 1, outer_width - 2, 1,
              0x30000000u);
    fill_rect(x + (int32_t)CORNER_RADIUS, y + 1,
              outer_width - (int32_t)CORNER_RADIUS * 2, 1, 0x1CFFFFFFu);
    }

    if (entry && ENTRY_PIXELS(entry)) {
        int32_t content_x = x + 1;
        int32_t content_y = y + (int32_t)TITLE_HEIGHT + 1;
        rect_t bounds = draw_bounds();
        int32_t first = content_x < bounds.left ? bounds.left - content_x : 0;
        int32_t last = (int32_t)info->width;
        if (content_x + last > bounds.right) last = bounds.right - content_x;
        for (uint32_t py = 0; py < info->height; py++) {
            int32_t dy = content_y + (int32_t)py;
            if (dy < bounds.top || dy >= bounds.bottom) continue;
            const uint32_t* source =
                ENTRY_PIXELS(entry) + (size_t)py * info->width;
            uint32_t* target = canvas + (size_t)dy * display.width +
                               content_x;
            if (py + CORNER_RADIUS < info->height) {
                /* Straight rows: no per-pixel bounds or corner tests. */
                if (entry->opaque) {
                    if (last > first)
                        copy_pixels(target + first, source + first,
                                    (size_t)(last - first));
                    continue;
                }
                for (int32_t px = first; px < last; px++) {
                    uint32_t color = source[px];
                    target[px] = color >> 24 == 255u
                        ? color : alpha_blend(color, target[px]);
                }
                continue;
            }
            for (int32_t px = first; px < last; px++) {
                if ((uint32_t)px < CORNER_RADIUS ||
                    (uint32_t)px + CORNER_RADIUS >= info->width) {
                    int32_t corner_x = (uint32_t)px < CORNER_RADIUS
                        ? (int32_t)CORNER_RADIUS - 1
                        : (int32_t)info->width - (int32_t)CORNER_RADIUS;
                    int32_t corner_y =
                        (int32_t)info->height - (int32_t)CORNER_RADIUS;
                    int32_t dxr = px - corner_x;
                    int32_t dyr = (int32_t)py - corner_y;
                    if (dxr * dxr + dyr * dyr >
                        (int32_t)(CORNER_RADIUS * CORNER_RADIUS))
                        continue;
                }
                target[px] = alpha_blend(source[px], target[px]);
            }
        }
    }
    draw_chrome_text(info, entry);
}

static uint32_t opaque(uint32_t color) {
    return 0xFF000000u | (color & 0x00FFFFFFu);
}

/* Hovered caption button of the window under the pointer (0 none,
 * 1 minimize, 2 maximize, 3 close), for the Aero highlight. */
static uint32_t caption_hover_button;
static uint32_t caption_hover_window;

/* Windows 7 style title: icon, left-aligned dark text on a soft white glow,
 * and the caption buttons hanging from the top edge. */
static void draw_chrome_aero(const syscall_window_info_t* info,
                             const cached_window_t* entry) {
    int32_t x = (int32_t)info->x;
    int32_t y = (int32_t)info->y;
    bool focused = info->id == focused_id;
    caption_layout_t layout = caption_layout((int32_t)info->width + 1);
    int32_t min_x = x + layout.minimize_x;
    int32_t max_x = x + layout.maximize_x;
    int32_t close_x = x + layout.close_x;
    int32_t bw = layout.small_width, cw = layout.close_width;
    int32_t top = y - 3, bh = 20;

    char title[SYSCALL_WINDOW_MAX_TITLE];
    int32_t title_x = x + (entry && entry->has_icon ? 30 : 8);
    fit_text_px(title, sizeof(title), info->title, min_x - title_x - 10, 2);
    if (entry && entry->has_icon)
        draw_custom_icon(entry->icon_pixels, x + 6, y + 4, 20u);
    int32_t text_width = (int32_t)moswm_text_width(title, 2);
    if (text_width > 0) {
        /* The glow: two soft white pills behind the text. */
        fill_rounded_rect(title_x - 10, y + 2, text_width + 20, 24, 12u,
                          focused ? 0x30FFFFFFu : 0x1CFFFFFFu);
        fill_rounded_rect(title_x - 5, y + 5, text_width + 10, 18, 9u,
                          focused ? 0x40FFFFFFu : 0x22FFFFFFu);
    }
    wm_text(title_x, y + ((int32_t)TITLE_HEIGHT - 16) / 2, title,
            focused ? 0xFF0B1A2Bu : 0xFF3F4F5Fu, 0, 2);

    uint32_t hover = caption_hover_window == info->id
        ? caption_hover_button : 0u;
    /* Minimize and maximize share one glass strip; close is red. */
    stroke_rounded_rect(min_x - 1, top, bw * 2 + 2, bh + 1, 4u, 0xC0203040u);
    fill_gradient_rounded(min_x, top + 1, bw * 2, bh / 2, 0u,
                          hover == 1u || hover == 2u ? 0xC0E8F4FFu
                                                     : 0x90E4EEF6u,
                          hover == 1u || hover == 2u ? 0xB0C6E2F8u
                                                     : 0x70C3D3E0u);
    fill_gradient_rounded(min_x, top + 1 + bh / 2, bw * 2, bh - bh / 2, 0u,
                          0x60708A9Eu, 0x80A6C3D8u);
    if (hover == 1u || hover == 2u)
        fill_rect(hover == 1u ? min_x : max_x, top + 1, bw, bh,
                  0x5040A8F0u);
    fill_rect(max_x, top + 1, 1, bh, 0x90304050u);
    stroke_rounded_rect(close_x - 1, top, cw + 1, bh + 1, 4u, 0xC0401010u);
    fill_gradient_rounded(close_x, top + 1, cw - 1, bh / 2, 0u,
                          hover == 3u ? 0xFFF0A08Cu : 0xFFE6A08Fu,
                          hover == 3u ? 0xFFE45B47u : 0xFFD06451u);
    fill_gradient_rounded(close_x, top + 1 + bh / 2, cw - 1, bh - bh / 2, 0u,
                          hover == 3u ? 0xFFD3321Bu : 0xFFB72F1Bu,
                          hover == 3u ? 0xFFF07A4Cu : 0xFFD0603Eu);
    /* Glyphs, white with a dark outline. */
    uint32_t glyph = 0xFFFFFFFFu, edge = 0xA0101820u;
    int32_t gy = top + 6;
    fill_rect(min_x + bw / 2 - 5, gy + 6, 10, 4, edge);
    fill_rect(min_x + bw / 2 - 4, gy + 7, 8, 2, glyph);
    stroke_rect(max_x + bw / 2 - 6, gy - 1, 12, 10, edge);
    stroke_rect(max_x + bw / 2 - 5, gy, 10, 8, glyph);
    fill_rect(max_x + bw / 2 - 5, gy + 1, 10, 2, glyph);
    int32_t cx = close_x + cw / 2 - 1;
    for (int32_t t = -1; t <= 1; t++) {
        uint32_t c = t ? edge : glyph;
        draw_wallpaper_line(cx - 4 + t, gy, cx + 4 + t, gy + 8, c);
        draw_wallpaper_line(cx + 4 + t, gy, cx - 4 + t, gy + 8, c);
    }
    draw_wallpaper_line(cx - 4, gy, cx + 4, gy + 8, glyph);
    draw_wallpaper_line(cx + 4, gy, cx - 4, gy + 8, glyph);
    draw_wallpaper_line(cx - 3, gy, cx + 5, gy + 8, glyph);
    draw_wallpaper_line(cx + 5, gy, cx - 3, gy + 8, glyph);
}

/* Liquid Glass title: centred light text and round glass buttons that
 * light up under the pointer (close turns red). */
static void draw_chrome_liquid(const syscall_window_info_t* info,
                               const cached_window_t* entry) {
    int32_t x = (int32_t)info->x;
    int32_t y = (int32_t)info->y;
    int32_t right = x + (int32_t)info->width + 1;
    int32_t by = y + 5;
    int32_t close_x = right - 24, max_x = right - 48, min_x = right - 72;
    bool focused = info->id == focused_id;
    char title[SYSCALL_WINDOW_MAX_TITLE];
    int32_t title_left = x + (entry && entry->has_icon ? 32 : 12);
    int32_t room = min_x - 10 - title_left;
    fit_text_px(title, sizeof(title), info->title, room, 2);
    int32_t text_width = (int32_t)moswm_text_width(title, 2);
    if (entry && entry->has_icon)
        draw_custom_icon(entry->icon_pixels, x + 7, y + 4, 20u);
    wm_text(title_left + (room - text_width) / 2,
            y + ((int32_t)TITLE_HEIGHT - 16) / 2, title,
            focused ? 0xFFF4F7FAu : 0xA0E4EAEFu, focused ? 0x50000000u : 0u, 2);
    uint32_t hover = caption_hover_window == info->id
        ? caption_hover_button : 0u;
    const int32_t xs[3] = {min_x, max_x, close_x};
    (void)hover;
    for (uint32_t i = 0; i < 3u; i++) {
        uint32_t lit = hover_amount(caption_hover_key(info, i + 1u));
        uint32_t fill = hover_mix(focused ? 0x26FFFFFFu : 0x16FFFFFFu,
                                  i == 2u ? 0xFFE5484Du : 0x58FFFFFFu, lit);
        fill_rounded_rect(xs[i], by, 18, 18, 9, fill);
        stroke_rounded_rect(xs[i], by, 18, 18, 9u,
                            hover_mix(0x30FFFFFFu, 0x60FFFFFFu, lit));
    }
    uint32_t glyph = focused ? 0xFFF4F7FAu : 0xB0E4EAEFu;
    fill_rect(min_x + 5, by + 9, 8, 2, glyph);
    stroke_rect(max_x + 5, by + 5, 8, 8, glyph);
    draw_wallpaper_line(close_x + 6, by + 6, close_x + 11, by + 11, glyph);
    draw_wallpaper_line(close_x + 7, by + 6, close_x + 12, by + 11, glyph);
    draw_wallpaper_line(close_x + 11, by + 6, close_x + 6, by + 11, glyph);
    draw_wallpaper_line(close_x + 12, by + 6, close_x + 7, by + 11, glyph);
}

static void draw_chrome_text(const syscall_window_info_t* info,
                             const cached_window_t* entry) {
    int32_t x = (int32_t)info->x;
    int32_t y = (int32_t)info->y;
    int32_t outer_width = (int32_t)info->width + 2;
    int32_t right = x + (int32_t)info->width + 1;
    int32_t by = y + 5;
    int32_t close_x = right - 24;
    int32_t max_x = right - 48;
    int32_t min_x = right - 72;
    bool focused = info->id == focused_id;
    if (ui_style == MOSDESK_UI_STYLE_AERO) {
        draw_chrome_aero(info, entry);
        return;
    }
    if (liquid_style()) {
        draw_chrome_liquid(info, entry);
        return;
    }

    /* Breeze-style centred title, dimmed when the window is not focused. */
    char title[SYSCALL_WINDOW_MAX_TITLE];
    int32_t title_left = x + (entry && entry->has_icon ? 32 : 12);
    int32_t title_right = min_x - 10;
    int32_t room = title_right - title_left;
    fit_text_px(title, sizeof(title), info->title, room, 2);
    int32_t text_width = (int32_t)moswm_text_width(title, 2);
    int32_t text_x = title_left + (room - text_width) / 2;
    if (entry && entry->has_icon)
        draw_custom_icon(entry->icon_pixels, x + 7, y + 4, 20u);
    uint32_t title_color = (info->style.title_text & 0x00FFFFFFu) |
                           (focused ? 0xFF000000u : 0xA0000000u);
    wm_text(text_x, y + ((int32_t)TITLE_HEIGHT - 16) / 2, title,
            title_color, 0, 2);

    /* Round window buttons with crisp glyphs. Hovered, close turns red
     * and the others light up. */
    uint32_t close_lit = hover_amount(caption_hover_key(info, 3u));
    uint32_t max_lit = hover_amount(caption_hover_key(info, 2u));
    uint32_t min_lit = hover_amount(caption_hover_key(info, 1u));
    fill_rounded_rect(close_x, by, 18, 18, 9,
                      mix_color(opaque(info->style.close_button), 0xFFE5484Du,
                                close_lit));
    uint32_t close_icon = mix_color(opaque(info->style.close_icon),
                                    0xFFFFFFFFu, close_lit);
    draw_wallpaper_line(close_x + 6, by + 6, close_x + 11, by + 11,
                        close_icon);
    draw_wallpaper_line(close_x + 7, by + 6, close_x + 12, by + 11,
                        close_icon);
    draw_wallpaper_line(close_x + 11, by + 6, close_x + 6, by + 11,
                        close_icon);
    draw_wallpaper_line(close_x + 12, by + 6, close_x + 7, by + 11,
                        close_icon);
    fill_rounded_rect(max_x, by, 18, 18, 9,
                      mix_color(opaque(info->style.maximize_button),
                                mix_color(opaque(info->style.maximize_button),
                                          0xFFFFFFFFu, 70u), max_lit));
    stroke_rect(max_x + 5, by + 5, 8, 8, opaque(info->style.maximize_icon));
    fill_rect(max_x + 5, by + 5, 8, 2, opaque(info->style.maximize_icon));
    fill_rounded_rect(min_x, by, 18, 18, 9,
                      mix_color(opaque(info->style.minimize_button),
                                mix_color(opaque(info->style.minimize_button),
                                          0xFFFFFFFFu, 70u), min_lit));
    fill_rect(min_x + 5, by + 11, 8, 2, opaque(info->style.minimize_icon));
}

static void prepare_cursor_pixels(void) {
    if (cursor_width && cursor_height) return;
    static const char* fallback[] = {
        "#...........", "##..........", "#x#.........",
        "#xx#........", "#xxx#.......", "#xxxx#......",
        "#xxxxx#.....", "#xxxxxx#....", "#xxxxxxx#...",
        "#xxxxxxxx#..", "#xxxxx###...", "#xx#xx#......"
    };
    cursor_width = 12;
    cursor_height = 12;
    memset(cursor_pixels, 0, sizeof(cursor_pixels));
    for (uint32_t y = 0; y < cursor_height; y++) {
        for (uint32_t x = 0; x < cursor_width; x++) {
            char pixel = fallback[y][x];
            if (pixel == '#')
                cursor_pixels[y * CURSOR_MAX_SIZE + x] = 0xFF10191Du;
            else if (pixel == 'x')
                cursor_pixels[y * CURSOR_MAX_SIZE + x] = 0xFFFFFFFFu;
        }
    }
}

static bool screen_blit(const uint32_t* pixels, uint32_t stride,
                        uint32_t rows, int32_t sx, int32_t sy, int32_t width,
                        int32_t height, int32_t dx, int32_t dy);
static bool screen_present(int32_t x, int32_t y, int32_t width,
                           int32_t height);

static bool blit_canvas_rect(int32_t x, int32_t y, int32_t width,
                             int32_t height) {
    return screen_blit(canvas, display.width, display.height, x, y, width,
                       height, x, y);
}

/* Sends the finished scene to the screen with the pointer on top. `full`
 * pushes the whole canvas and `areas` the repainted parts of it; otherwise
 * only the pixels the pointer left and the ones it now covers are updated,
 * and nothing at all if it is still. */
static void present_frame(bool full, const rect_t* areas,
                          uint32_t area_count) {
    prepare_cursor_pixels();
    uint32_t scale = cursor_scale ? cursor_scale : 1u;
    uint32_t frame = 0;
    if (cursor_animation_pixels) {
        cursor_animation_elapsed_ms = mos_syscall1(SYS_UPTIME, 0);
        frame = (uint32_t)((cursor_animation_elapsed_ms /
                            cursor_animation_frame_delay_ms) %
                           cursor_animation_frame_count);
    }
    const uint32_t* pixels = cursor_animation_pixels
        ? cursor_animation_pixels +
              (size_t)frame * CURSOR_MAX_SIZE * CURSOR_MAX_SIZE
        : cursor_pixels;
    int32_t origin_x = cursor_x - (int32_t)(cursor_hotspot_x * scale);
    int32_t origin_y = cursor_y - (int32_t)(cursor_hotspot_y * scale);

    uint64_t signature = 0xCBF29CE484222325ull;
    signature = hash_u64(signature, ((uint64_t)(uint32_t)origin_x << 32) |
                                    (uint32_t)origin_y);
    signature = hash_u64(signature, ((uint64_t)cursor_width << 32) |
                                    cursor_height);
    signature = hash_u64(signature, ((uint64_t)cached_cursor_status << 32) |
                                    frame);
    signature = hash_u64(signature, ((uint64_t)cursor_fill_color << 32) |
                                    scale);
    signature = hash_text(signature, cached_cursor_pack);
    signature = hash_u64(signature, pointer_locked || cursor_hidden);
    if (!full && !area_count && cursor_drawn &&
        signature == cursor_drawn_signature)
        return;

    bool ok = true;
    if (full) {
        ok = blit_canvas_rect(0, 0, (int32_t)display.width,
                              (int32_t)display.height);
    } else {
        for (uint32_t i = 0; i < area_count; i++)
            ok = blit_canvas_rect(areas[i].left, areas[i].top,
                                  areas[i].right - areas[i].left,
                                  areas[i].bottom - areas[i].top) && ok;
        if (cursor_drawn && cursor_drawn_width > 0 && cursor_drawn_height > 0)
            ok = blit_canvas_rect(cursor_drawn_x, cursor_drawn_y,
                                  cursor_drawn_width, cursor_drawn_height) &&
                 ok;
    }

    int32_t left = origin_x < 0 ? 0 : origin_x;
    int32_t top = origin_y < 0 ? 0 : origin_y;
    int32_t right = origin_x + (int32_t)(cursor_width * scale);
    int32_t bottom = origin_y + (int32_t)(cursor_height * scale);
    if (right > (int32_t)display.width) right = (int32_t)display.width;
    if (bottom > (int32_t)display.height) bottom = (int32_t)display.height;
    int32_t width = right - left;
    int32_t height = bottom - top;
    if (width > (int32_t)CURSOR_PATCH_SIZE) width = (int32_t)CURSOR_PATCH_SIZE;
    if (height > (int32_t)CURSOR_PATCH_SIZE)
        height = (int32_t)CURSOR_PATCH_SIZE;
    if (pointer_locked || cursor_hidden) width = height = 0;
    if (width > 0 && height > 0) {
        for (int32_t row = 0; row < height; row++)
            copy_pixels(cursor_patch + (size_t)row * CURSOR_PATCH_SIZE,
                canvas + (size_t)(top + row) * display.width + left,
                (size_t)width);
        for (uint32_t y = 0; y < cursor_height; y++) {
            for (uint32_t x = 0; x < cursor_width; x++) {
                uint32_t color = pixels[y * CURSOR_MAX_SIZE + x];
                if (!(color >> 24u)) continue;
                if (((color >> 16u) & 255u) > 210u &&
                    ((color >> 8u) & 255u) > 210u && (color & 255u) > 210u)
                    color = (color & 0xFF000000u) |
                            (cursor_fill_color & 0x00FFFFFFu);
                for (uint32_t sy = 0; sy < scale; sy++) {
                    int32_t py = origin_y + (int32_t)(y * scale + sy) - top;
                    if (py < 0 || py >= height) continue;
                    for (uint32_t sx = 0; sx < scale; sx++) {
                        int32_t px = origin_x + (int32_t)(x * scale + sx) -
                                     left;
                        if (px < 0 || px >= width) continue;
                        uint32_t* target = cursor_patch +
                            (size_t)py * CURSOR_PATCH_SIZE + px;
                        *target = alpha_blend(color, *target);
                    }
                }
            }
        }
        ok = ok && screen_blit(cursor_patch, CURSOR_PATCH_SIZE,
                               (uint32_t)height, 0, 0, width, height, left,
                               top);
    }
    if (!ok) {
        strcpy(status_message, "Framebuffer update failed");
        scene_valid = false;
        return;
    }

    if (full) {
        ok = screen_present(0, 0, (int32_t)display.width,
                            (int32_t)display.height);
    } else {
        for (uint32_t i = 0; i < area_count; i++)
            ok = screen_present(areas[i].left, areas[i].top,
                                areas[i].right - areas[i].left,
                                areas[i].bottom - areas[i].top) && ok;
        if (cursor_drawn && cursor_drawn_width > 0 && cursor_drawn_height > 0)
            ok = screen_present(cursor_drawn_x, cursor_drawn_y,
                                cursor_drawn_width, cursor_drawn_height) &&
                 ok;
        if (width > 0 && height > 0)
            ok = screen_present(left, top, width, height) && ok;
    }
    if (!ok) {
        strcpy(status_message, "Display present failed");
        scene_valid = false;
        return;
    }
    if (full) debug_repaints++;
    else if (area_count) debug_partial_repaints++;
    else debug_pointer_draws++;
    cursor_drawn = true;
    cursor_drawn_x = left;
    cursor_drawn_y = top;
    cursor_drawn_width = width;
    cursor_drawn_height = height;
    cursor_drawn_signature = signature;
}

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
} moswm_datetime_t;

static moswm_datetime_t clock_time;
static bool clock_valid;
static uint32_t clock_frames = 30u;

static void update_clock(void) {
    if (++clock_frames < 30u) return;
    clock_frames = 0;
    moswm_datetime_t now;
    memset(&now, 0, sizeof(now));
    clock_valid = mos_syscall1(SYS_GETTIME, (uint64_t)(uintptr_t)&now) ==
                  SYS_SUCCESS && now.month >= 1 && now.month <= 12;
    /* The panel shows hours and minutes; a ticking seconds field would
     * change the scene signature and repaint everything once a second. */
    now.second = 0;
    if (clock_valid) clock_time = now;
}

/* The Minimal-OS hourglass at panel size: same geometry as the wallpaper. */
static void draw_mini_logo(int32_t x, int32_t y, uint32_t color) {
    for (int32_t i = 0; i < 2; i++) {
        draw_wallpaper_line(x, y + i, x + 24, y + i, color);
        draw_wallpaper_line(x, y + 24 - i, x + 24, y + 24 - i, color);
        draw_wallpaper_line(x + 24 - i, y, x - i, y + 24, color);
        draw_wallpaper_line(x + i, y, x + 11 + i, y + 11, color);
        draw_wallpaper_line(x + 24 - i, y + 24, x + 13 - i, y + 13, color);
    }
}

/* Launcher: a header, pinned rows (Files, Settings, Terminal), then every
 * other entry A-Z under letter headings. Only the A-Z list scrolls. */
#define LAUNCHER_ROW 38
#define LAUNCHER_HEADING 24
#define LAUNCHER_SEARCH_Y 64        /* the search box, below the header */
#define LAUNCHER_SEARCH_H 32
#define LAUNCHER_TOP (66 + 38 + 26) /* header, search, "SYSTEM" label */
#define LAUNCHER_LIST_GAP 30        /* "APPLICATIONS" label */
#define LAUNCHER_FOOT 40
#define LAUNCHER_MAX_ITEMS (4u + MAX_DESKTOP_APPS)

typedef enum {
    LAUNCHER_FILES,
    LAUNCHER_SETTINGS,
    LAUNCHER_WALLPAPER,
    LAUNCHER_APP
} launcher_kind_t;

typedef struct {
    launcher_kind_t kind;
    uint32_t app;          /* desktop_apps index, LAUNCHER_APP only */
    char heading;          /* first entry of its letter: the letter, else 0 */
    int32_t offset;        /* list items: top of the row inside the list */
} launcher_item_t;

static launcher_item_t launcher_items[LAUNCHER_MAX_ITEMS];
static uint32_t launcher_pinned;   /* items[0 .. pinned-1] */
static uint32_t launcher_count;
static int32_t launcher_list_height;
static int32_t launcher_scroll;    /* pixels the A-Z list is scrolled */
static int32_t launcher_full_height;   /* of the menu without a search */
/* What was typed with the menu open; the list then shows what matches. */
static char launcher_query[32];
static uint32_t launcher_query_length;
static uint32_t launcher_selected = UINT32_MAX;     /* arrow keys */

static const char* launcher_label(const launcher_item_t* item) {
    switch (item->kind) {
    case LAUNCHER_FILES: return "Files";
    case LAUNCHER_SETTINGS: return "Settings";
    case LAUNCHER_WALLPAPER: return "Wallpaper";
    default: return desktop_apps[item->app].name;
    }
}

static char launcher_upper(char c) {
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

static int launcher_compare(const launcher_item_t* a,
                            const launcher_item_t* b) {
    const char* x = launcher_label(a);
    const char* y = launcher_label(b);
    for (;; x++, y++) {
        char cx = launcher_upper(*x), cy = launcher_upper(*y);
        if (cx != cy || !cx) return (int)(unsigned char)cx - (int)(unsigned char)cy;
    }
}

/* How well a name fits the search: 0 starts with it, 1 has a word that
 * does, 2 has it somewhere, 3 not at all. */
static uint32_t launcher_rank(const char* name) {
    uint32_t best = 3u;
    for (uint32_t at = 0; name[at]; at++) {
        uint32_t k = 0;
        while (k < launcher_query_length && name[at + k] &&
               launcher_upper(name[at + k]) ==
                   launcher_upper(launcher_query[k]))
            k++;
        if (k < launcher_query_length) continue;
        uint32_t rank = !at ? 0u
            : name[at - 1u] == ' ' || name[at - 1u] == '-' ? 1u : 2u;
        if (rank < best) best = rank;
    }
    return best;
}

static void launcher_build_search(void) {
    uint32_t n = 0;
    uint32_t ranks[LAUNCHER_MAX_ITEMS];
    for (uint32_t i = 0; i < desktop_app_count + 3u &&
         n < LAUNCHER_MAX_ITEMS; i++) {
        launcher_item_t item = {
            i == 0u ? LAUNCHER_FILES : i == 1u ? LAUNCHER_SETTINGS
                : i == 2u ? LAUNCHER_WALLPAPER : LAUNCHER_APP,
            i < 3u ? 0u : i - 3u, 0, 0};
        uint32_t rank = launcher_rank(launcher_label(&item));
        if (rank > 2u ||
            (item.kind == LAUNCHER_APP &&
             !strcmp(desktop_apps[item.app].name, "mosdesk")))
            continue;
        uint32_t at = n++;
        while (at > 0 && (ranks[at - 1u] > rank ||
               (ranks[at - 1u] == rank &&
                launcher_compare(&launcher_items[at - 1u], &item) > 0))) {
            launcher_items[at] = launcher_items[at - 1u];
            ranks[at] = ranks[at - 1u];
            at--;
        }
        launcher_items[at] = item;
        ranks[at] = rank;
    }
    for (uint32_t i = 0; i < n; i++)
        launcher_items[i].offset = (int32_t)i * LAUNCHER_ROW;
    launcher_pinned = 0;
    launcher_count = n;
    launcher_list_height = (int32_t)n * LAUNCHER_ROW;
}

static void launcher_build(void) {
    if (launcher_query_length) {
        launcher_build_search();
        return;
    }
    uint32_t n = 0, terminal = UINT32_MAX;
    for (uint32_t i = 0; i < desktop_app_count; i++)
        if (!strcmp(desktop_apps[i].name, "Terminal")) terminal = i;
    launcher_items[n++] = (launcher_item_t){LAUNCHER_FILES, 0, 0, 0};
    launcher_items[n++] = (launcher_item_t){LAUNCHER_SETTINGS, 0, 0, 0};
    if (terminal != UINT32_MAX)
        launcher_items[n++] = (launcher_item_t){LAUNCHER_APP, terminal, 0, 0};
    launcher_pinned = n;
    launcher_items[n++] = (launcher_item_t){LAUNCHER_WALLPAPER, 0, 0, 0};
    for (uint32_t i = 0; i < desktop_app_count && n < LAUNCHER_MAX_ITEMS; i++) {
        if (i == terminal || !strcmp(desktop_apps[i].name, "mosdesk")) continue;
        /* Command-line programs have no icon: the search finds them. */
        if (!desktop_apps[i].has_icon) continue;
        launcher_items[n++] = (launcher_item_t){LAUNCHER_APP, i, 0, 0};
    }
    /* Insertion sort: a few dozen entries at most. */
    for (uint32_t i = launcher_pinned + 1u; i < n; i++) {
        launcher_item_t item = launcher_items[i];
        uint32_t j = i;
        while (j > launcher_pinned &&
               launcher_compare(&launcher_items[j - 1u], &item) > 0) {
            launcher_items[j] = launcher_items[j - 1u];
            j--;
        }
        launcher_items[j] = item;
    }
    int32_t offset = 0;
    char last = 0;
    for (uint32_t i = launcher_pinned; i < n; i++) {
        char letter = launcher_upper(launcher_label(&launcher_items[i])[0]);
        if (!((letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9')))
            letter = '#';
        launcher_items[i].heading = letter != last ? letter : 0;
        last = letter;
        if (launcher_items[i].heading) offset += LAUNCHER_HEADING;
        launcher_items[i].offset = offset;
        offset += LAUNCHER_ROW;
    }
    launcher_count = n;
    launcher_list_height = offset;
}

static void start_menu_bounds(int32_t* x, int32_t* y, int32_t* width,
                              int32_t* height) {
    launcher_build();
    *width = 286;
    /* The menu keeps its size while a search makes the list shorter. */
    if (!launcher_query_length || !launcher_full_height)
        launcher_full_height = LAUNCHER_TOP +
            (int32_t)launcher_pinned * LAUNCHER_ROW + LAUNCHER_LIST_GAP +
            launcher_list_height + LAUNCHER_FOOT;
    *height = launcher_full_height;
    *x = desk.left + 12;
    if (*height > panel_top() - desk.top - 18)
        *height = panel_top() - desk.top - 18;
    *y = panel_top() - 10 - *height;
}

/* The scrolling part of the launcher, in screen coordinates. */
static void launcher_list_area(int32_t* top, int32_t* bottom) {
    int32_t x, y, width, height;
    start_menu_bounds(&x, &y, &width, &height);
    *top = y + LAUNCHER_TOP + (launcher_query_length ? 0
        : (int32_t)launcher_pinned * LAUNCHER_ROW + LAUNCHER_LIST_GAP);
    *bottom = y + height - LAUNCHER_FOOT;
}

static int32_t launcher_max_scroll(void) {
    int32_t top, bottom;
    launcher_list_area(&top, &bottom);
    int32_t extra = launcher_list_height - (bottom - top);
    return extra > 0 ? extra : 0;
}

/* The A-Z list's scrollbar thumb: screen y and height. */
static bool launcher_dragging;      /* the thumb follows the pointer */
static int32_t launcher_grab;       /* where on the thumb it was taken */

static void launcher_thumb(int32_t* thumb_y, int32_t* thumb_height) {
    int32_t top, bottom;
    launcher_list_area(&top, &bottom);
    int32_t track = bottom - top, max = launcher_max_scroll();
    int32_t thumb = launcher_list_height > 0
        ? track * track / launcher_list_height : track;
    if (thumb < 24) thumb = 24;
    if (thumb > track) thumb = track;
    *thumb_height = thumb;
    *thumb_y = top + (max > 0 ? (track - thumb) * launcher_scroll / max : 0);
}

/* Scrolls so the thumb's grab point sits at screen y `py`. */
static void launcher_drag_to(int32_t py) {
    int32_t top, bottom, thumb_y, thumb;
    launcher_list_area(&top, &bottom);
    launcher_thumb(&thumb_y, &thumb);
    int32_t travel = bottom - top - thumb, max = launcher_max_scroll();
    int32_t position = py - launcher_grab - top;
    if (position < 0) position = 0;
    if (position > travel) position = travel;
    launcher_scroll = travel > 0 ? position * max / travel : 0;
}

/* A press on the scrollbar (16 px wide strip at the list's right edge)
 * takes the thumb, or jumps there when it lands on the track. */
static bool launcher_scrollbar_press(int32_t px, int32_t py) {
    int32_t x, y, width, height, top, bottom;
    start_menu_bounds(&x, &y, &width, &height);
    launcher_list_area(&top, &bottom);
    if (launcher_max_scroll() <= 0 || px < x + width - 18 ||
        px >= x + width || py < top || py >= bottom)
        return false;
    int32_t thumb_y, thumb;
    launcher_thumb(&thumb_y, &thumb);
    launcher_grab = py >= thumb_y && py < thumb_y + thumb ? py - thumb_y
                                                          : thumb / 2;
    launcher_dragging = true;
    launcher_drag_to(py);
    return true;
}

static void launcher_scroll_by(int32_t pixels) {
    int32_t max = launcher_max_scroll();
    launcher_scroll += pixels;
    if (launcher_scroll > max) launcher_scroll = max;
    if (launcher_scroll < 0) launcher_scroll = 0;
}

/* Screen y of an item's row (list rows may be scrolled out of view). */
static int32_t start_menu_row_y(uint32_t item) {
    int32_t x, y, width, height;
    start_menu_bounds(&x, &y, &width, &height);
    if (item < launcher_pinned)
        return y + LAUNCHER_TOP + (int32_t)item * LAUNCHER_ROW;
    int32_t top, bottom;
    launcher_list_area(&top, &bottom);
    return top + launcher_items[item].offset - launcher_scroll;
}

/* The launcher item under a point, or UINT32_MAX. */
static uint32_t start_menu_row_at(int32_t px, int32_t py) {
    int32_t x, y, width, height;
    start_menu_bounds(&x, &y, &width, &height);
    if (px < x + 8 || px >= x + width - 8) return UINT32_MAX;
    int32_t top, bottom;
    launcher_list_area(&top, &bottom);
    for (uint32_t item = 0; item < launcher_count; item++) {
        if (item >= launcher_pinned && (py < top || py >= bottom)) break;
        int32_t row_y = start_menu_row_y(item);
        if (py >= row_y && py < row_y + 36) return item;
    }
    return UINT32_MAX;
}

static void launcher_open(bool open) {
    start_menu_open = open;
    launcher_scroll = 0;
    launcher_query[0] = '\0';
    launcher_query_length = 0;
    launcher_selected = UINT32_MAX;
    if (open) menu_open = false;
}

static void launcher_select(int32_t step) {
    launcher_build();
    if (!launcher_count) return;
    if (launcher_selected >= launcher_count)
        launcher_selected = step > 0 ? 0u : launcher_count - 1u;
    else if (step > 0)
        launcher_selected = (launcher_selected + 1u) % launcher_count;
    else
        launcher_selected = (launcher_selected + launcher_count - 1u) %
                            launcher_count;
    if (launcher_selected < launcher_pinned) return;
    /* Bring it into view. */
    int32_t top, bottom;
    launcher_list_area(&top, &bottom);
    int32_t offset = launcher_items[launcher_selected].offset;
    if (offset + LAUNCHER_ROW - launcher_scroll > bottom - top)
        launcher_scroll = offset + LAUNCHER_ROW - (bottom - top);
    if (offset - LAUNCHER_HEADING < launcher_scroll)
        launcher_scroll = offset > LAUNCHER_HEADING
            ? offset - LAUNCHER_HEADING : 0;
}

/* Opens a launcher item; menu_for_app asks for the right-click menu. */
static void launcher_activate(uint32_t item, bool menu_for_app);

/* Power button: top right of the launcher header, beside the badge. */
#define LAUNCHER_POWER_SIZE 30
static void launcher_power_rect(int32_t* px, int32_t* py) {
    int32_t x, y, width, height;
    start_menu_bounds(&x, &y, &width, &height);
    *px = x + width - 12 - LAUNCHER_POWER_SIZE;
    *py = y + 12;
}

static bool launcher_power_hit(int32_t cx, int32_t cy) {
    int32_t x, y;
    launcher_power_rect(&x, &y);
    return cx >= x && cx < x + LAUNCHER_POWER_SIZE && cy >= y &&
           cy < y + LAUNCHER_POWER_SIZE;
}

static uint32_t isqrt_u32(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* The power symbol: a ring open at the top with a bar through the gap,
 * anti-aliased (distances in 1/16 pixel). */
static void draw_power_symbol(int32_t cx, int32_t cy, uint32_t color) {
    const int32_t radius = 7 * 16, half = 12;        /* ring centre line, half width */
    uint32_t base_alpha = color >> 24, rgb = color & 0x00FFFFFFu;
    for (int32_t y = -10; y <= 10; y++)
        for (int32_t x = -10; x <= 10; x++) {
            int32_t fx = x * 16, fy = y * 16;
            int32_t d = (int32_t)isqrt_u32((uint32_t)(fx * fx + fy * fy));
            int32_t off = d > radius ? d - radius : radius - d;
            int32_t cover = half + 8 - off;              /* 16 = full pixel */
            /* the gap: 45 degrees either side of straight up */
            if (y < 0 && (x < 0 ? -x : x) * 10 < -y * 10 && -y > 2) cover = 0;
            if (x >= -1 && x <= 0 && y >= -10 && y <= -1) cover = 16;  /* the bar */
            if (cover <= 0) continue;
            if (cover > 16) cover = 16;
            put_pixel(cx + x, cy + y, ((base_alpha * (uint32_t)cover / 16u) << 24) | rgb);
        }
}

static void menu_show_for_power(void);

/* ------------------------------------------------------------ sound tray
 *
 * A speaker next to the clock. Clicking it opens a panel with mute, the
 * master volume and the outputs (jacks) to play to (SYS_AUDIO_MIXER).
 * The choices are saved in settings.dat and applied again at start.
 */

#define SOUND_ICON_WIDTH 40
#define SOUND_MENU_WIDTH 330
#define SOUND_ROW 34
#define SOUND_HOVER_MUTE 100u
#define SOUND_TASKBAR_HOVER 1000u        /* hover_taskbar: the speaker */

static bool sound_menu_open;
static bool sound_dragging;              /* the volume slider follows the pointer */
static uint32_t sound_hover = UINT32_MAX; /* output row, or SOUND_HOVER_MUTE */
static syscall_audio_mixer_t sound_state;
static bool sound_state_valid;
static uint32_t sound_poll_frames;

/* Runs one mixer op; sound_state holds the state afterwards. */
static bool sound_call(uint32_t op, uint32_t value) {
    syscall_audio_mixer_t request;
    memset(&request, 0, sizeof(request));
    request.op = op;
    request.value = value;
    uint64_t result = mos_syscall1(SYS_AUDIO_MIXER, (uint64_t)(uintptr_t)&request);
    /* A failed switch still reports the state; an older kernel does not. */
    if (result == SYS_SUCCESS || op == SYS_AUDIO_MIXER_OUTPUT) {
        sound_state = request;
        sound_state_valid = result == SYS_SUCCESS || request.driver[0];
    } else if (op == SYS_AUDIO_MIXER_GET) {
        sound_state_valid = false;
    }
    return result == SYS_SUCCESS;
}

/* Keeps volume, mute and the output in settings.dat. Read fresh, so a
 * change Settings just saved is not overwritten. */
static void sound_save(void) {
    if (!sound_state_valid) return;
    mosdesk_settings_t settings = mosdesk_settings_load();
    settings.audio_volume = sound_state.volume;
    settings.audio_muted = sound_state.muted ? 1u : 0u;
    memset(settings.audio_output, 0, sizeof(settings.audio_output));
    if (sound_state.output >= 0 &&
        (uint32_t)sound_state.output < sound_state.output_count)
        for (uint32_t i = 0; i + 1u < sizeof(settings.audio_output) &&
             sound_state.outputs[sound_state.output][i]; i++)
            settings.audio_output[i] = sound_state.outputs[sound_state.output][i];
    if (mosdesk_settings_save(&settings)) desktop_settings = settings;
}

/* At start: the saved volume, mute and output. */
static void sound_restore(void) {
    if (!sound_call(SYS_AUDIO_MIXER_GET, 0)) return;
    sound_call(SYS_AUDIO_MIXER_VOLUME, desktop_settings.audio_volume);
    sound_call(SYS_AUDIO_MIXER_MUTE, desktop_settings.audio_muted);
    if (!desktop_settings.audio_output[0]) return;
    for (uint32_t i = 0; i < sound_state.output_count; i++)
        if (!strcmp(sound_state.outputs[i], desktop_settings.audio_output)) {
            if ((int32_t)i != sound_state.output) sound_call(SYS_AUDIO_MIXER_OUTPUT, i);
            break;
        }
}

static void sound_icon_rect(int32_t* x, int32_t* y) {
    *x = desk.right - 124 - SOUND_ICON_WIDTH - 6;
    *y = panel_top() + 4;
}

static bool sound_icon_hit(int32_t px, int32_t py) {
    int32_t x, y;
    sound_icon_rect(&x, &y);
    return px >= x && px < x + SOUND_ICON_WIDTH && py >= y && py < y + 40;
}

static uint32_t sound_rows(void) {
    return sound_state.output_count ? sound_state.output_count : 1u;
}

static void sound_menu_bounds(int32_t* x, int32_t* y, int32_t* width,
                              int32_t* height) {
    *width = SOUND_MENU_WIDTH;
    *height = 136 + (int32_t)sound_rows() * SOUND_ROW;
    *x = desk.right - *width - 8;
    *y = panel_top() - *height - 8;
}

static bool sound_menu_hit(int32_t px, int32_t py) {
    if (!sound_menu_open) return false;
    int32_t x, y, w, h;
    sound_menu_bounds(&x, &y, &w, &h);
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* The volume slider's track, in screen coordinates. */
static void sound_track(int32_t* x0, int32_t* x1, int32_t* cy) {
    int32_t x, y, w, h;
    sound_menu_bounds(&x, &y, &w, &h);
    *x0 = x + 70;
    *x1 = x + w - 66;
    *cy = y + 66;
}

/* A Material Symbols icon (wm_panel_icons.h) tinted with `color`. */
static void draw_panel_icon(uint32_t id, uint32_t size, int32_t x, int32_t y,
                            uint32_t color) {
    if (id >= WM_ICON_COUNT) return;
    const uint8_t* mask = size >= 24u ? wm_icons_24[id] : wm_icons_20[id];
    uint32_t n = size >= 24u ? 24u : 20u;
    uint32_t a = color >> 24, rgb = color & 0x00FFFFFFu;
    for (uint32_t py = 0; py < n; py++)
        for (uint32_t px = 0; px < n; px++) {
            uint32_t c = mask[py * n + px];
            if (c) put_pixel(x + (int32_t)px, y + (int32_t)py,
                             ((a * c / 255u) << 24) | rgb);
        }
}

/* The speaker in a 20x20 box at (x, y): muted, or by how loud it is. */
static void draw_speaker(int32_t x, int32_t y, uint32_t color, uint32_t waves,
                         bool muted) {
    uint32_t id = muted ? WM_ICON_VOLUME_OFF
                : waves == 0u ? WM_ICON_VOLUME_MUTE
                : waves == 1u ? WM_ICON_VOLUME_DOWN : WM_ICON_VOLUME_UP;
    draw_panel_icon(id, 20u, x, y, color);
}

static uint32_t sound_waves(void) {
    uint32_t v = sound_state.volume;
    return v == 0 ? 0u : v < 34u ? 1u : v < 67u ? 2u : 3u;
}

static void draw_sound_icon(bool aero) {
    int32_t x, y;
    sound_icon_rect(&x, &y);
    bool lit = sound_menu_open || hover_taskbar == SOUND_TASKBAR_HOVER;
    if (lit)
        fill_rounded_rect(x, y + (liquid_style() ? 3 : 0), SOUND_ICON_WIDTH,
                          liquid_style() ? 34 : 40, liquid_style() ? 17 : 8,
                          aero ? 0x40FFFFFFu : 0x26FFFFFFu);
    bool muted = !sound_state_valid || sound_state.muted ||
                 !sound_state.output_count;
    draw_speaker(x + 10, y + 10, sound_state_valid && sound_state.output_count
                                     ? 0xFFEAF2F8u : 0x90EAF2F8u,
                 sound_waves(), muted);
}

/* The frame of a tray menu (sound, network) in the current style. */
static void draw_tray_frame(int32_t x, int32_t y, int32_t w, int32_t h,
                            bool aero) {
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    if (aero) {
        fill_rounded_rect(x - 5, y - 3, w + 10, h + 10, 12, 0x2E000000u);
        glass_rounded(x, y, w, h, 8u, accent, 0x80u, 0x50u, 30, NULL);
        fill_rounded_rect(x + 8, y + 8, w - 16, h - 16, 5, 0xF4FFFFFFu);
        stroke_rounded_rect(x, y, w, h, 8u, 0xC0102030u);
    } else if (liquid_style()) {
        liquid_menu(x, y, w, h, 20);
    } else {
        fill_rounded_rect(x - 4, y - 2, w + 8, h + 8, 12, 0x40000000u);
        fill_rounded_rect(x, y, w, h, 10, 0xF41F2327u);
        stroke_rounded_rect(x, y, w, h, 10u, 0x30FFFFFFu);
    }
}

static void draw_sound_menu(bool aero) {
    if (!sound_menu_open) return;
    int32_t x, y, w, h;
    sound_menu_bounds(&x, &y, &w, &h);
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    uint32_t text = aero ? 0xFF1E2A33u : 0xFFF2F6F9u;
    uint32_t dim = aero ? 0xFF5C6B76u : 0xFF9BAFBCu;
    draw_tray_frame(x, y, w, h, aero);
    wm_text(x + 20, y + 18, "Sound", text, 0, 2);
    if (sound_state_valid && sound_state.driver[0]) {
        uint32_t tw = moswm_text_width(sound_state.driver, 1);
        wm_text(x + w - 20 - (int32_t)tw, y + 22, sound_state.driver, dim, 0, 1);
    }

    /* Mute button and volume slider. */
    bool muted = sound_state.muted != 0;
    uint32_t button = muted ? accent
                    : sound_hover == SOUND_HOVER_MUTE ? (aero ? 0x30000000u : 0x30FFFFFFu)
                                                      : (aero ? 0x18000000u : 0x18FFFFFFu);
    fill_rounded_rect(x + 18, y + 48, 38, 38, 19, button);
    draw_speaker(x + 27, y + 57, muted ? 0xFFFFFFFFu : text, sound_waves(), muted);
    int32_t x0, x1, cy;
    sound_track(&x0, &x1, &cy);
    int32_t knob = x0 + (x1 - x0) * (int32_t)sound_state.volume / 100;
    fill_rounded_rect(x0, cy - 2, x1 - x0, 5, 2, aero ? 0x40000000u : 0x40FFFFFFu);
    fill_rounded_rect(x0, cy - 2, knob - x0, 5, 2, muted ? dim : accent);
    fill_rounded_rect(knob - 9, cy - 9, 19, 19, 9, muted ? dim : accent);
    fill_rounded_rect(knob - 4, cy - 4, 9, 9, 4, 0xFFFFFFFFu);
    char percent[8];
    uint32_t v = sound_state.volume, at = 0;
    if (v >= 100u) percent[at++] = '1';
    if (v >= 10u) percent[at++] = (char)('0' + v / 10u % 10u);
    percent[at++] = (char)('0' + v % 10u);
    percent[at++] = '%';
    percent[at] = '\0';
    wm_text(x1 + 16, cy - 8, percent, text, 0, 2);

    /* Outputs. */
    int32_t list_y = y + 104;
    fill_rect(x + 18, list_y - 6, w - 36, 1, aero ? 0x20000000u : 0x20FFFFFFu);
    wm_text(x + 20, list_y + 2, "Output", dim, 0, 1);
    list_y += 22;
    if (!sound_state_valid || !sound_state.output_count) {
        wm_text(x + 20, list_y + 10, "No sound card found", dim, 0, 2);
        return;
    }
    for (uint32_t i = 0; i < sound_state.output_count; i++) {
        int32_t row = list_y + (int32_t)i * SOUND_ROW;
        bool current = (int32_t)i == sound_state.output;
        if (sound_hover == i && !current)
            fill_rounded_rect(x + 10, row, w - 20, SOUND_ROW - 4, 7,
                              aero ? 0x18000000u : 0x18FFFFFFu);
        else if (current)
            fill_rounded_rect(x + 10, row, w - 20, SOUND_ROW - 4, 7,
                              (accent & 0x00FFFFFFu) | 0x38000000u);
        /* Radio button. */
        fill_rounded_rect(x + 20, row + 7, 16, 16, 8, current ? accent : dim);
        fill_rounded_rect(x + 22, row + 9, 12, 12, 6,
                          current ? 0xFFFFFFFFu : (aero ? 0xFFFFFFFFu : 0xFF1F2327u));
        if (current) fill_rounded_rect(x + 25, row + 12, 6, 6, 3, accent);
        char name[SYSCALL_AUDIO_OUTPUT_NAME];
        fit_text_px(name, sizeof(name), sound_state.outputs[i], (uint32_t)(w - 70), 2u);
        wm_text(x + 46, row + 7, name, text, 0, 2);
    }
}

static void sound_set_volume_at(int32_t px) {
    int32_t x0, x1, cy;
    sound_track(&x0, &x1, &cy);
    int32_t v = (px - x0) * 100 / (x1 - x0 > 0 ? x1 - x0 : 1);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    if ((uint32_t)v == sound_state.volume) return;
    sound_call(SYS_AUDIO_MIXER_VOLUME, (uint32_t)v);
    if (sound_state.muted && v > 0) sound_call(SYS_AUDIO_MIXER_MUTE, 0);
}

static void sound_wheel(int32_t wheel) {
    if (!sound_state_valid) return;
    int32_t v = (int32_t)sound_state.volume + (wheel > 0 ? 5 : -5);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    sound_call(SYS_AUDIO_MIXER_VOLUME, (uint32_t)v);
    if (sound_state.muted && wheel > 0) sound_call(SYS_AUDIO_MIXER_MUTE, 0);
    sound_save();
}

/* What is under the pointer in the open menu. */
static uint32_t sound_menu_item_at(int32_t px, int32_t py) {
    int32_t x, y, w, h;
    sound_menu_bounds(&x, &y, &w, &h);
    if (px >= x + 18 && px < x + 56 && py >= y + 48 && py < y + 86)
        return SOUND_HOVER_MUTE;
    int32_t list_y = y + 126;
    if (py >= list_y && px >= x + 10 && px < x + w - 10) {
        uint32_t row = (uint32_t)((py - list_y) / SOUND_ROW);
        if (row < sound_state.output_count) return row;
    }
    return UINT32_MAX;
}

/* A press inside the open menu. */
static void sound_menu_press(int32_t px, int32_t py) {
    int32_t x0, x1, cy;
    sound_track(&x0, &x1, &cy);
    if (px >= x0 - 12 && px <= x1 + 12 && py >= cy - 14 && py <= cy + 14) {
        sound_dragging = true;
        sound_set_volume_at(px);
        return;
    }
    uint32_t item = sound_menu_item_at(px, py);
    if (item == SOUND_HOVER_MUTE) {
        sound_call(SYS_AUDIO_MIXER_MUTE, sound_state.muted ? 0u : 1u);
        sound_save();
    } else if (item != UINT32_MAX && (int32_t)item != sound_state.output) {
        if (!sound_call(SYS_AUDIO_MIXER_OUTPUT, item))
            strcpy(status_message, "Unable to switch the sound output");
        sound_save();
    }
}

static void sound_tick(void) {
    if (sound_dragging) {
        if (sound_menu_open) sound_set_volume_at(cursor_x);
        else sound_dragging = false;
    }
    if (sound_menu_open)
        sound_hover = sound_menu_item_at(cursor_x, cursor_y);
    if (++sound_poll_frames >= (sound_menu_open ? 30u : 120u) && !sound_dragging) {
        sound_poll_frames = 0;
        sound_call(SYS_AUDIO_MIXER_GET, 0);
    }
}

static uint64_t sound_signature(void) {
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, ((uint64_t)sound_menu_open << 40) |
                          ((uint64_t)sound_dragging << 39) |
                          ((uint64_t)sound_state_valid << 38) |
                          ((uint64_t)sound_state.muted << 37) |
                          ((uint64_t)(uint32_t)sound_state.output << 8) |
                          sound_state.volume);
    hash = hash_u64(hash, ((uint64_t)sound_hover << 32) | sound_state.output_count);
    return hash;
}

/*
 * Network
 *
 * A button left of the speaker. Its menu (like Plasma's) shows Wi-Fi and
 * each wired adapter: its link, speed and the network it is on (address,
 * gateway, DNS). Read with SYS_NET_STATUS and SYS_NET_ADAPTERS.
 */

#define NET_ICON_WIDTH 40
#define NET_MENU_WIDTH 360
#define NET_TASKBAR_HOVER 1001u          /* hover_taskbar: the network button */
#define NET_SECTION_LABEL 24
#define NET_CARD 54
#define NET_DETAIL_ROW 21

#ifndef SYSCALL_NET_MAX_ADAPTERS
/* Built against an SDK without SYS_NET_ADAPTERS: only SYS_NET_STATUS. */
#define SYSCALL_NET_MAX_ADAPTERS 4
#define SYSCALL_NET_ADAPTER_ETHERNET 0
#define SYSCALL_NET_ADAPTER_WIFI 1
#define SYSCALL_NET_LINK_UNKNOWN 0
#define SYSCALL_NET_LINK_DOWN 1
#define SYSCALL_NET_LINK_UP 2
typedef struct {
    char name[24];
    uint8_t kind, active, link, full_duplex;
    uint8_t mac[6];
    uint16_t reserved;
    uint32_t speed_mbps;
} syscall_net_adapter_t;
typedef struct {
    uint32_t count, reserved;
    syscall_net_adapter_t adapters[SYSCALL_NET_MAX_ADAPTERS];
} syscall_net_adapters_t;
#define NET_HAVE_ADAPTERS_OP 0
#else
#define NET_HAVE_ADAPTERS_OP 1
#endif

static bool net_menu_open;
static syscall_net_status_t net_status;
static syscall_net_adapters_t net_adapters;
static uint32_t net_poll_frames = UINT32_MAX / 2u; /* read on the first tick */

static void net_refresh(void) {
    memset(&net_status, 0, sizeof(net_status));
    if (mos_net_status(&net_status) != (long)SYS_SUCCESS)
        memset(&net_status, 0, sizeof(net_status));
    memset(&net_adapters, 0, sizeof(net_adapters));
    long result = -1;
#if NET_HAVE_ADAPTERS_OP
    syscall_net_request_t request;
    memset(&request, 0, sizeof(request));
    request.op = SYS_NET_ADAPTERS;
    request.buf = &net_adapters;
    request.len = sizeof(net_adapters);
    result = mos_net_call(&request);
#endif
    if (result != (long)SYS_SUCCESS) {
        /* An older kernel: one wired adapter if a driver runs. */
        memset(&net_adapters, 0, sizeof(net_adapters));
        if (net_status.has_driver) {
            syscall_net_adapter_t* a = &net_adapters.adapters[0];
            strcpy(a->name, "Ethernet");
            a->active = 1;
            memcpy(a->mac, net_status.mac, 6);
            net_adapters.count = 1;
        }
    }
    if (net_adapters.count > SYSCALL_NET_MAX_ADAPTERS)
        net_adapters.count = SYSCALL_NET_MAX_ADAPTERS;
}

static uint32_t net_count_kind(uint8_t kind) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < net_adapters.count; i++)
        n += net_adapters.adapters[i].kind == kind;
    return n;
}

static bool net_adapter_connected(const syscall_net_adapter_t* a) {
    return a->link != SYSCALL_NET_LINK_DOWN && a->active &&
           net_status.configured;
}

/* Details shown under an adapter: the network it is on. */
static bool net_adapter_details(const syscall_net_adapter_t* a) {
    return a->active && net_status.configured &&
           a->link != SYSCALL_NET_LINK_DOWN;
}

static void net_icon_rect(int32_t* x, int32_t* y) {
    int32_t sx, sy;
    sound_icon_rect(&sx, &sy);
    *x = sx - NET_ICON_WIDTH - 2;
    *y = sy;
}

static bool net_icon_hit(int32_t px, int32_t py) {
    int32_t x, y;
    net_icon_rect(&x, &y);
    return px >= x && px < x + NET_ICON_WIDTH && py >= y && py < y + 40;
}

static int32_t net_wired_height(void) {
    uint32_t wired = net_count_kind(SYSCALL_NET_ADAPTER_ETHERNET);
    if (!wired) return NET_CARD;
    int32_t h = 0;
    for (uint32_t i = 0; i < net_adapters.count; i++) {
        const syscall_net_adapter_t* a = &net_adapters.adapters[i];
        if (a->kind != SYSCALL_NET_ADAPTER_ETHERNET) continue;
        h += NET_CARD + 6;
        if (net_adapter_details(a)) h += 5 * NET_DETAIL_ROW + 8;
    }
    return h - 6;
}

static void net_menu_bounds(int32_t* x, int32_t* y, int32_t* width,
                            int32_t* height) {
    *width = NET_MENU_WIDTH;
    *height = 52 + NET_SECTION_LABEL + NET_CARD + 12 + NET_SECTION_LABEL +
              net_wired_height() + 16;
    *x = desk.right - *width - 8;
    *y = panel_top() - *height - 8;
}

static bool net_menu_hit(int32_t px, int32_t py) {
    if (!net_menu_open) return false;
    int32_t x, y, w, h;
    net_menu_bounds(&x, &y, &w, &h);
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* Small text builders (there is no snprintf in the SDK). */
static void net_append(char* dst, size_t size, const char* src) {
    size_t at = strlen(dst);
    while (*src && at + 1 < size) dst[at++] = *src++;
    dst[at] = '\0';
}

static void net_append_uint(char* dst, size_t size, uint32_t value) {
    char digits[12];
    uint32_t n = 0;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && n < sizeof(digits));
    char text[12];
    for (uint32_t i = 0; i < n; i++) text[i] = digits[n - 1 - i];
    text[n] = '\0';
    net_append(dst, size, text);
}

static void net_append_ip(char* dst, size_t size, uint32_t ip) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        net_append_uint(dst, size, (ip >> shift) & 0xFFu);
        if (shift) net_append(dst, size, ".");
    }
}

static uint32_t net_prefix(uint32_t mask) {
    uint32_t n = 0;
    while (n < 32u && (mask & (0x80000000u >> n))) n++;
    return n;
}

static void net_format_mac(char* dst, size_t size, const uint8_t mac[6]) {
    static const char hex[] = "0123456789ABCDEF";
    dst[0] = '\0';
    for (int i = 0; i < 6; i++) {
        char part[4] = {hex[mac[i] >> 4], hex[mac[i] & 15u],
                        i < 5 ? ':' : '\0', '\0'};
        net_append(dst, size, part);
    }
}

static void net_format_speed(char* dst, size_t size,
                             const syscall_net_adapter_t* a) {
    dst[0] = '\0';
    if (!a->speed_mbps) return;
    if (a->speed_mbps >= 1000u && a->speed_mbps % 1000u == 0) {
        net_append_uint(dst, size, a->speed_mbps / 1000u);
        net_append(dst, size, " Gbit/s");
    } else {
        net_append_uint(dst, size, a->speed_mbps);
        net_append(dst, size, " Mbit/s");
    }
    net_append(dst, size, a->full_duplex ? ", full duplex" : ", half duplex");
}

/* Colours shared by the tray menus. */
typedef struct {
    uint32_t text, dim, line, hover, accent, good;
} tray_palette_t;

static tray_palette_t tray_palette(bool aero) {
    tray_palette_t p;
    p.accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    p.text = aero ? 0xFF1E2A33u : 0xFFF2F6F9u;
    p.dim = aero ? 0xFF5C6B76u : 0xFF9BAFBCu;
    p.line = aero ? 0x20000000u : 0x20FFFFFFu;
    p.hover = aero ? 0x14000000u : 0x14FFFFFFu;
    p.good = aero ? 0xFF1E8A4Cu : 0xFF5FD38Du;
    return p;
}

static void draw_net_icon(bool aero) {
    (void)aero;
    int32_t x, y;
    net_icon_rect(&x, &y);
    bool lit = net_menu_open || hover_taskbar == NET_TASKBAR_HOVER;
    if (lit)
        fill_rounded_rect(x, y + (liquid_style() ? 3 : 0), NET_ICON_WIDTH,
                          liquid_style() ? 34 : 40, liquid_style() ? 17 : 8,
                          aero ? 0x40FFFFFFu : 0x26FFFFFFu);
    bool connected = false, any = net_adapters.count != 0, wifi_only = true;
    for (uint32_t i = 0; i < net_adapters.count; i++) {
        connected |= net_adapter_connected(&net_adapters.adapters[i]);
        wifi_only &= net_adapters.adapters[i].kind == SYSCALL_NET_ADAPTER_WIFI;
    }
    uint32_t id = !any ? WM_ICON_SIGNAL_WIFI_OFF
                : wifi_only ? (connected ? WM_ICON_WIFI : WM_ICON_WIFI_OFF)
                : WM_ICON_LAN;
    draw_panel_icon(id, 20u, x + 10, y + 10,
                    connected ? 0xFFEAF2F8u : 0x90EAF2F8u);
    if (any && !connected && !wifi_only) {
        /* A small "not connected" mark on the wired icon. */
        fill_rounded_rect(x + 24, y + 22, 10, 10, 5, 0xFF1B1E20u);
        fill_rect(x + 26, y + 26, 6, 2, 0xFFE0A040u);
    }
}

/* One adapter card: icon, title, status and the adapter on the right. */
static void draw_net_card(int32_t x, int32_t y, int32_t w, uint32_t icon,
                          bool lit, const char* title, const char* status,
                          uint32_t status_color, const char* right,
                          const tray_palette_t* p, bool aero) {
    fill_rounded_rect(x, y, w, NET_CARD, 10,
                      lit ? ((p->accent & 0x00FFFFFFu) | 0x30000000u)
                          : (aero ? 0x10000000u : 0x10FFFFFFu));
    fill_rounded_rect(x + 10, y + 9, 36, 36, 18,
                      lit ? p->accent : (aero ? 0x18000000u : 0x1CFFFFFFu));
    draw_panel_icon(icon, 20u, x + 18, y + 17,
                    lit ? 0xFFFFFFFFu : p->dim);
    int32_t text_w = w - 66;
    if (right && right[0]) {
        uint32_t rw = moswm_text_width(right, 1);
        wm_text(x + w - 12 - (int32_t)rw, y + 11, right, p->dim, 0, 1);
        text_w -= (int32_t)rw + 10;
    }
    char line[64];
    fit_text_px(line, sizeof(line), title, (uint32_t)(text_w > 40 ? text_w : 40), 2u);
    wm_text(x + 56, y + 8, line, p->text, 0, 2);
    fit_text_px(line, sizeof(line), status, (uint32_t)(w - 68), 1u);
    wm_text(x + 56, y + 32, line, status_color, 0, 1);
}

static void draw_net_menu(bool aero) {
    if (!net_menu_open) return;
    int32_t x, y, w, h;
    net_menu_bounds(&x, &y, &w, &h);
    tray_palette_t p = tray_palette(aero);
    draw_tray_frame(x, y, w, h, aero);
    bool connected = false;
    for (uint32_t i = 0; i < net_adapters.count; i++)
        connected |= net_adapter_connected(&net_adapters.adapters[i]);
    wm_text(x + 20, y + 18, "Network", p.text, 0, 2);
    const char* summary = connected ? "Connected" : "Not connected";
    uint32_t sw = moswm_text_width(summary, 1);
    wm_text(x + w - 20 - (int32_t)sw, y + 22, summary,
            connected ? p.good : p.dim, 0, 1);

    int32_t cx = x + 14, cw = w - 28;
    int32_t at = y + 52;

    /* Wi-Fi. */
    wm_text(x + 20, at + 4, "Wi-Fi", p.dim, 0, 1);
    at += NET_SECTION_LABEL;
    uint32_t wifi = net_count_kind(SYSCALL_NET_ADAPTER_WIFI);
    if (!wifi) {
        draw_net_card(cx, at, cw, WM_ICON_WIFI_OFF, false, "Wi-Fi",
                      "No supported wireless adapter", p.dim, "Unavailable",
                      &p, aero);
    } else {
        draw_net_card(cx, at, cw, WM_ICON_WIFI, false, "Wi-Fi",
                      "Scanning for networks is not supported yet", p.dim,
                      "", &p, aero);
    }
    at += NET_CARD + 12;

    /* Wired adapters. */
    fill_rect(x + 18, at - 6, w - 36, 1, p.line);
    wm_text(x + 20, at + 4, "Ethernet", p.dim, 0, 1);
    at += NET_SECTION_LABEL;
    if (!net_count_kind(SYSCALL_NET_ADAPTER_ETHERNET)) {
        draw_net_card(cx, at, cw, WM_ICON_SETTINGS_ETHERNET, false,
                      "No wired adapter",
                      "No supported network card was found", p.dim, "", &p,
                      aero);
        return;
    }
    uint32_t port = 0;
    for (uint32_t i = 0; i < net_adapters.count; i++) {
        const syscall_net_adapter_t* a = &net_adapters.adapters[i];
        if (a->kind != SYSCALL_NET_ADAPTER_ETHERNET) continue;
        port++;
        bool up = net_adapter_connected(a);
        char title[40] = "Wired connection";
        if (net_count_kind(SYSCALL_NET_ADAPTER_ETHERNET) > 1) {
            net_append(title, sizeof(title), " ");
            net_append_uint(title, sizeof(title), port);
        }
        char status[64] = "";
        uint32_t color = p.dim;
        if (a->link == SYSCALL_NET_LINK_DOWN) {
            strcpy(status, "Cable unplugged");
        } else if (!a->active) {
            strcpy(status, "Not in use");
        } else if (!net_status.configured) {
            strcpy(status, a->link == SYSCALL_NET_LINK_UP
                               ? "Cable connected, no address yet"
                               : "Not connected");
        } else {
            strcpy(status, "Connected");
            color = p.good;
            char speed[40];
            net_format_speed(speed, sizeof(speed), a);
            if (speed[0]) {
                net_append(status, sizeof(status), " - ");
                net_append(status, sizeof(status), speed);
            }
        }
        draw_net_card(cx, at, cw, WM_ICON_LAN, up, title, status, color,
                      a->name, &p, aero);
        at += NET_CARD;
        if (net_adapter_details(a)) {
            static const char* labels[5] = {"Network", "Address", "Gateway",
                                            "DNS", "MAC"};
            char values[5][40];
            for (int r = 0; r < 5; r++) values[r][0] = '\0';
            uint32_t prefix = net_prefix(net_status.netmask);
            net_append_ip(values[0], 40, net_status.local_ip & net_status.netmask);
            net_append(values[0], 40, "/");
            net_append_uint(values[0], 40, prefix);
            net_append_ip(values[1], 40, net_status.local_ip);
            if (net_status.gateway) net_append_ip(values[2], 40, net_status.gateway);
            else strcpy(values[2], "None");
            if (net_status.dns) net_append_ip(values[3], 40, net_status.dns);
            else strcpy(values[3], "None");
            net_format_mac(values[4], 40, a->mac);
            int32_t row = at + 6;
            for (int r = 0; r < 5; r++) {
                wm_text(cx + 56, row + 3, labels[r], p.dim, 0, 1);
                wm_text(cx + 134, row, values[r], r == 4 ? p.dim : p.text, 0, 2);
                row += NET_DETAIL_ROW;
            }
            at += 5 * NET_DETAIL_ROW + 8;
        }
        at += 6;
    }
}

static void net_tick(void) {
    if (++net_poll_frames >= (net_menu_open ? 30u : 150u)) {
        net_poll_frames = 0;
        net_refresh();
    }
}

static uint64_t net_signature(void) {
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, net_menu_open);
    hash = hash_bytes(hash, &net_status, sizeof(net_status));
    hash = hash_bytes(hash, &net_adapters, sizeof(net_adapters));
    return hash;
}

#define MORE_TASKBAR_HOVER 1002u         /* hover_taskbar: the "+N" button */

/* The window buttons, between the launcher and the tray. */
static taskbar_layout_t taskbar_windows(uint64_t count) {
    int32_t x, y;
    net_icon_rect(&x, &y);
    return taskbar_layout(desk.left + 60, x - 10, (uint32_t)count);
}

/* For a window whose program has no icon of its own. */
static moswm_file_icon_t standard_window_icon(uint32_t id) {
    const cached_window_t* entry = cache_for(id);
    return id == browser_window_id ? MOSWM_ICON_FOLDER
        : entry && entry->program_icon == PROGRAM_ICON_SETTINGS
            ? MOSWM_ICON_SETTINGS : MOSWM_ICON_APP;
}

static void draw_window_icon(const syscall_window_info_t* info, int32_t x,
                             int32_t y, uint32_t size) {
    const cached_window_t* entry = cache_for(info->id);
    if (entry && entry->has_icon)
        draw_custom_icon(entry->icon_pixels, x, y, size);
    else
        wm_icon(x, y, standard_window_icon(info->id), size);
}

/* The title of a window whose button shows only its icon, while the pointer
 * is on it. */
static char taskbar_tip_text[SYSCALL_WINDOW_MAX_TITLE];

static rect_t taskbar_tip(const syscall_window_info_t* windows,
                          uint64_t count) {
    taskbar_layout_t layout = taskbar_windows(count);
    if (layout.labels || !hover_taskbar || hover_taskbar > layout.shown ||
        menu_open || start_menu_open)
        return (rect_t){0};
    fit_text_px(taskbar_tip_text, sizeof(taskbar_tip_text),
                windows[hover_taskbar - 1u].title, 260u, 1u);
    int32_t width = (int32_t)moswm_text_width(taskbar_tip_text, 1u) + 20;
    int32_t left = taskbar_button_x(&layout, hover_taskbar - 1u) +
                   (taskbar_button_width(&layout) - width) / 2;
    if (left < desk.left + 4) left = desk.left + 4;
    int32_t bottom = panel_top() - 6;
    return (rect_t){left, bottom - 28, left + width, bottom};
}

static void draw_taskbar_tip(const syscall_window_info_t* windows,
                             uint64_t count) {
    rect_t box = taskbar_tip(windows, count);
    int32_t width = box.right - box.left;
    if (width <= 0) return;
    fill_rounded_rect(box.left, box.top, width, 28, 6, 0xFF3A4249u);
    fill_rounded_rect(box.left + 1, box.top + 1, width - 2, 26, 5,
                      0xFF1F2428u);
    wm_text(box.left + 10, box.top + 8, taskbar_tip_text, 0xFFF2F6F9u, 0, 1);
}

static void draw_taskbar(const syscall_window_info_t* windows,
                         uint64_t count) {
    int32_t top = panel_top(), left = desk.left, width = desk_width();
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);

    bool aero = ui_style == MOSDESK_UI_STYLE_AERO;
    if (aero) {
        /* Glass panel: dark tinted glass, a bright top edge and a gloss on
         * its upper half. */
        glass_rounded(left, top, width, (int32_t)TASKBAR_HEIGHT, 0u,
                      mix_color(accent, 0xFF000000u, 150u), 0xA0u, 0x30u,
                      (int32_t)TASKBAR_HEIGHT / 2, NULL);
        fill_rect(left, top, width, 1, 0xA0FFFFFFu);
        fill_rect(left, top + 1, width, 1, 0x40000000u);
        /* The start orb. */
        uint32_t lit = start_menu_open ? 255u
                                       : hover_amount(HOVER_KEY_TASKBAR);
        uint32_t orb = mix_color(accent, 0xFFFFFFFFu, lit * 60u / 255u);
        fill_rounded_rect(left + 3, top + 3, 42, 42, 21u, 0x70000000u);
        for (int32_t ring = 0; ring < 19; ring++) {
            /* Darker at the rim, brighter towards the middle. */
            uint32_t shade = ring < 10
                ? mix_color(orb, 0xFF000000u, (uint32_t)(150 - ring * 15))
                : mix_color(orb, 0xFFFFFFFFu, (uint32_t)((ring - 10) * 9));
            fill_rounded_rect(left + 5 + ring, top + 5 + ring, 38 - 2 * ring,
                              38 - 2 * ring, (uint32_t)(19 - ring), shade);
        }
        fill_gradient_rounded(left + 9, top + 7, 30, 17, 9u, 0xB8FFFFFFu,
                              0x20FFFFFFu);
        stroke_rounded_rect(left + 5, top + 5, 38, 38, 19u, 0xC0FFFFFFu);
        stroke_rounded_rect(left + 4, top + 4, 40, 40, 20u, 0x90001020u);
        draw_mini_logo(left + 12, top + 12, 0xFFFFFFFFu);
    } else if (liquid_style()) {
        /* A floating glass capsule; the start button is a lit bubble. */
        fill_rounded_rect(left + 4, top + 4, width - 8, (int32_t)TASKBAR_HEIGHT - 4,
                          22u, 0x30000000u);
        liquid_glass(left + 6, top + 3, width - 12, (int32_t)TASKBAR_HEIGHT - 6, 21,
                     0xFF14181Cu, 0x88u);
        uint32_t lit = start_menu_open ? 255u
                                       : hover_amount(HOVER_KEY_TASKBAR);
        fill_rounded_rect(left + 9, top + 6, 36, 36, 18u,
                          hover_mix(0x22FFFFFFu,
                                    0xC0000000u | (accent & 0xFFFFFFu), lit));
        stroke_rounded_rect(left + 9, top + 6, 36, 36, 18u, 0x40FFFFFFu);
        draw_mini_logo(left + 15, top + 12, 0xFFF4F7FAu);
    } else {
    /* Panel: dark, slightly translucent, with a faint highlight edge. */
    fill_rect(left, top, width, (int32_t)TASKBAR_HEIGHT, 0xEC1B1E20u);
    fill_rect(left, top, width, 1, 0x2CFFFFFFu);

    /* Application launcher button. */
    if (start_menu_open)
        fill_rounded_rect(left + 4, top + 4, 40, 40, 8,
                          0x66000000u | (accent & 0xFFFFFFu));
    else if (hover_amount(HOVER_KEY_TASKBAR))
        fill_rounded_rect(left + 4, top + 4, 40, 40, 8,
                          hover_alpha(0x26FFFFFFu,
                                      hover_amount(HOVER_KEY_TASKBAR)));
    draw_mini_logo(left + 12, top + 12, 0xFFEAF2F8u);
    if (start_menu_open) fill_rect(left + 8, top + 45, 32, 2, accent);
    }

    /* Task manager: one rounded entry per window, Plasma-style indicator. */
    taskbar_layout_t layout = taskbar_windows(count);
    int32_t w = taskbar_button_width(&layout);
    for (uint32_t i = 0; i < layout.shown; i++) {
        int32_t x = taskbar_button_x(&layout, i);
        const syscall_window_info_t* info = &windows[i];
        bool focused = info->id == focused_id;
        bool minimized = (info->flags & SYSCALL_WINDOW_MINIMIZED) != 0;
        uint32_t hover = hover_amount(HOVER_KEY_TASKBAR | (i + 1u));
        if (aero) {
            /* Windows 7 task buttons: framed glass, brighter when active. */
            if (focused || hover || !minimized) {
                fill_gradient_rounded(x, top + 4, w, 40, 3u,
                                      focused ? 0x70FFFFFFu
                                              : hover_mix(0x28FFFFFFu,
                                                          0x50FFFFFFu, hover),
                                      focused ? 0x30FFFFFFu
                                              : hover_mix(0x08FFFFFFu,
                                                          0x20FFFFFFu, hover));
                fill_rect(x + 2, top + 24, w - 4, 18,
                          focused ? 0x30000000u : 0x18000000u);
                stroke_rounded_rect(x, top + 4, w, 40, 3u, 0xB0101820u);
                stroke_rounded_rect(x + 1, top + 5, w - 2, 38, 2u,
                                    focused ? 0x90FFFFFFu : 0x50FFFFFFu);
            }
        } else if (liquid_style()) {
            if (focused || hover) {
                fill_rounded_rect(x, top + 7, w, 34, 17u,
                                  focused ? 0x30FFFFFFu
                                          : hover_alpha(0x1CFFFFFFu, hover));
                stroke_rounded_rect(x, top + 7, w, 34, 17u,
                                    focused ? 0x48FFFFFFu
                                            : hover_alpha(0x24FFFFFFu, hover));
            }
            if (!minimized)
                fill_rounded_rect(x + w / 2 - 4, top + 40, 8, 3, 1u,
                                  focused ? accent : 0x90FFFFFFu);
        } else {
        if (focused)
            fill_rounded_rect(x, top + 5, w, 38, 6, 0x38FFFFFFu);
        else if (hover)
            fill_rounded_rect(x, top + 5, w, 38, 6,
                              hover_alpha(0x24FFFFFFu, hover));
        if (focused)
            fill_rect(x + 6, top + 44, w - 12, 3, accent);
        else
            fill_rect(x + w / 2 - 10, top + 45, 20, 2,
                      minimized ? 0x50FFFFFFu : 0xA0FFFFFFu);
        }
        draw_window_icon(info, layout.labels ? x + 8 : x + (w - 24) / 2,
                         top + 12, 24u);
        if (!layout.labels) continue;
        char label[SYSCALL_WINDOW_MAX_TITLE];
        fit_text_px(label, sizeof(label), info->title, w - 50, 2);
        wm_text(x + 40, top + 16, label,
                minimized ? 0xFF8C9BA6u : 0xFFEAF2F8u,
                aero ? 0xA0000000u : 0u, 2);
    }
    if (layout.shown < layout.total) {
        /* The windows that do not fit are in a menu behind this button. */
        int32_t x = taskbar_button_x(&layout, TASKBAR_MORE);
        uint32_t hover = hover_amount(HOVER_KEY_TASKBAR | MORE_TASKBAR_HOVER);
        fill_rounded_rect(x, top + 8, w, 32, liquid_style() ? 16u : 6u,
                          hover_mix(0x20FFFFFFu, 0x40FFFFFFu, hover));
        char more[12];
        strcpy(more, "+");
        net_append_uint(more, sizeof(more), layout.total - layout.shown);
        wm_text(x + (w - (int32_t)moswm_text_width(more, 2)) / 2, top + 16,
                more, 0xFFEAF2F8u, aero ? 0xA0000000u : 0u, 2);
    }
    if (!count)
        wm_text(left + 60, top + 16, "MOSdesk", 0x80EAF2F8u, 0, 2);

    /* System tray: separator + two-line clock. */
    if (clock_valid) {
        /* The kernel clock runs in UTC; Settings > Time gives the offset
         * and the formats. */
        uint16_t year = clock_time.year;
        uint8_t month = clock_time.month, day = clock_time.day;
        uint8_t hour = clock_time.hour, minute = clock_time.minute;
        mosdesk_apply_utc_offset(&year, &month, &day, &hour, &minute,
                                 desktop_settings.utc_offset_minutes);
        char hhmm[12];
        mosdesk_format_time(hhmm, hour, minute,
                            desktop_settings.clock_24h != 0u);
        char date[12];
        mosdesk_format_date(date, year, month, day,
                            desktop_settings.date_format);
        int32_t center = desk.right - 62;
        fill_rect(desk.right - 124, top + 10, 1, 28, 0x24FFFFFFu);
        wm_text(center - (int32_t)moswm_text_width(hhmm, 2) / 2, top + 9,
                hhmm, 0xFFEAF2F8u, aero ? 0xA0000000u : 0u, 2);
        wm_text(center - (int32_t)moswm_text_width(date, 1) / 2, top + 30,
                date, aero ? 0xFFDCE8F2u : 0xFF9BAFBCu,
                aero ? 0xA0000000u : 0u, 1);
    }

    draw_net_icon(aero);
    draw_sound_icon(aero);
    popup_layer_begin(POPUP_NET);
    draw_net_menu(aero);
    popup_layer_end(POPUP_NET);
    popup_layer_begin(POPUP_SOUND);
    draw_sound_menu(aero);
    popup_layer_end(POPUP_SOUND);

    popup_layer_begin(POPUP_START);
    if (start_menu_open) {
        /* Kickoff-style launcher: header, system entries, applications. */
        int32_t mx, my, mw, mh;
        start_menu_bounds(&mx, &my, &mw, &mh);
        uint32_t row_text = 0xFFF2F6F9u, label_color = accent;
        char user[MOSDESK_USERNAME_SIZE];
        fit_text_px(user, sizeof(user), desktop_settings.username[0]
                        ? desktop_settings.username : "MOSdesk",
                    mw - 110, 2u);
        char initial[2] = {launcher_upper(user[0]), 0};
        if (aero) {
            /* Windows 7 style: a glass frame around a white list. */
            fill_rounded_rect(mx - 5, my - 3, mw + 10, mh + 10, 12,
                              0x2E000000u);
            glass_rounded(mx, my, mw, mh, 8u, accent, 0x80u, 0x50u, 30,
                          NULL);
            stroke_rounded_rect(mx, my, mw, mh, 8u, 0xC0102030u);
            stroke_rounded_rect(mx + 1, my + 1, mw - 2, mh - 2, 7u,
                                0x70FFFFFFu);
            fill_rect(mx + 8, my + 60, mw - 16, mh - 60 - 38, 0xFFFFFFFFu);
            stroke_rect(mx + 7, my + 59, mw - 14, mh - 59 - 37,
                        0xFF6A7F94u);
            fill_rounded_rect(mx + 12, my + 12, 30, 30, 15, accent);
            fill_gradient_rounded(mx + 15, my + 13, 24, 13, 7u, 0xA0FFFFFFu,
                                  0x10FFFFFFu);
            wm_text(mx + 27 - (int32_t)moswm_text_width(initial, 2) / 2,
                    my + 19, initial, 0xFFFFFFFFu, 0x80000000u, 2);
            wm_text(mx + 52, my + 10, user, 0xFFFFFFFFu, 0xA0000000u, 2);
            wm_text(mx + 52, my + 30, "Minimal-OS", 0xFFE4EEF6u,
                    0xA0000000u, 1);
            row_text = 0xFF1E2A36u;
            label_color = 0xFF1E5AA0u;
        } else {
        if (liquid_style()) {
            liquid_menu(mx, my, mw, mh, 18);
        } else {
        fill_rounded_rect(mx - 5, my - 3, mw + 10, mh + 10, 12, 0x2E000000u);
        fill_rounded_rect(mx, my, mw, mh, 8, 0xFF3A4249u);
        fill_rounded_rect(mx + 1, my + 1, mw - 2, mh - 2, 7, 0xFF1D2125u);
        }
        fill_rounded_rect(mx + 12, my + 12, 30, 30, 15, accent);
        wm_text(mx + 27 - (int32_t)moswm_text_width(initial, 2) / 2, my + 19,
                initial, 0xFFFFFFFFu, 0, 2);
        wm_text(mx + 52, my + 10, user, 0xFFF2F6F9u, 0, 2);
        wm_text(mx + 52, my + 30, "Minimal-OS", 0xFF9BAFBCu, 0, 1);
        fill_rect(mx + 18, my + 56, mw - 36, 1, 0xFF353C42u);
        }
        {
            /* What is typed goes here, without clicking it first. */
            int32_t sx = mx + 14, sy = my + LAUNCHER_SEARCH_Y, sw = mw - 28;
            uint32_t round = liquid_style() ? 16u : aero ? 3u : 6u;
            fill_rounded_rect(sx, sy, sw, LAUNCHER_SEARCH_H, round,
                              aero ? 0xFFAFC1D3u
                              : launcher_query_length ? accent : 0xFF3A4249u);
            fill_rounded_rect(sx + 1, sy + 1, sw - 2, LAUNCHER_SEARCH_H - 2,
                              round - 1u, aero ? 0xFFFFFFFFu : 0xFF14171Au);
            char typed[sizeof(launcher_query)];
            fit_text_px(typed, sizeof(typed), launcher_query, sw - 30, 2u);
            wm_text(sx + 11, sy + 9, launcher_query_length ? typed
                                                           : "Type to search",
                    launcher_query_length ? row_text : 0xFF7F8E99u, 0, 2);
            if (launcher_query_length)
                fill_rect(sx + 13 + (int32_t)moswm_text_width(typed, 2u),
                          sy + 7, 1, 18, accent);
        }
        wm_text(mx + 18, my + LAUNCHER_TOP - 20, launcher_query_length
                ? "RESULTS" : "SYSTEM", label_color, 0, 1);
        if (!launcher_count)
            wm_text(mx + 18, my + LAUNCHER_TOP + 10, "No program with that name",
                    row_text, 0, 2);
        int32_t list_top, list_bottom;
        launcher_list_area(&list_top, &list_bottom);
        int32_t max_scroll = launcher_max_scroll();
        if (launcher_scroll > max_scroll) launcher_scroll = max_scroll;
        if (launcher_count > launcher_pinned && !launcher_query_length)
            wm_text(mx + 18, list_top - 22, "APPLICATIONS", label_color, 0, 1);
        rect_t saved_clip = clip;
        for (uint32_t row = 0; row < launcher_count; row++) {
            const launcher_item_t* item = &launcher_items[row];
            int32_t row_y = start_menu_row_y(row);
            if (row == launcher_pinned) {
                /* The A-Z list draws inside its own area only. */
                rect_t bounds = draw_bounds();
                rect_t area = {mx, list_top, mx + mw, list_bottom};
                if (area.left < bounds.left) area.left = bounds.left;
                if (area.top < bounds.top) area.top = bounds.top;
                if (area.right > bounds.right) area.right = bounds.right;
                if (area.bottom > bounds.bottom) area.bottom = bounds.bottom;
                if (area.right <= area.left || area.bottom <= area.top)
                    area = (rect_t){-2, -2, -1, -1};
                clip = area;
            }
            if (row >= launcher_pinned &&
                (row_y + LAUNCHER_ROW < list_top - LAUNCHER_HEADING ||
                 row_y - LAUNCHER_HEADING > list_bottom))
                continue;
            if (item->heading) {
                char letter[2] = {item->heading, 0};
                int32_t hy = row_y - LAUNCHER_HEADING;
                wm_text(mx + 18, hy + 6, letter, label_color, 0, 1);
                fill_rect(mx + 34, hy + 13, mw - 52, 1,
                          aero ? 0xFFC5D3E0u : 0xFF353C42u);
            }
            uint32_t row_hover = hover_amount(positioned_hover_key(
                HOVER_KEY_START_ROW, 0, launcher_scroll, row));
            if (row == launcher_selected ||
                (launcher_query_length && !row &&
                 launcher_selected == UINT32_MAX))
                row_hover = 255u;       /* what Enter opens */
            if (row_hover && aero) {
                fill_gradient_rounded(mx + 12, row_y, mw - 24, 36, 3u,
                                      hover_alpha(0xFFF2F8FEu, row_hover),
                                      hover_alpha(0xFFC9E0F9u, row_hover));
                stroke_rounded_rect(mx + 12, row_y, mw - 24, 36, 3u,
                                    hover_alpha(0xFF7DA2CEu, row_hover));
            } else if (row_hover)
                fill_rounded_rect(mx + 8, row_y, mw - 16, 36, 6,
                                  hover_alpha(0x55000000u |
                                              (accent & 0xFFFFFFu),
                                              row_hover));
            if (item->kind == LAUNCHER_APP) {
                const desktop_app_t* app = &desktop_apps[item->app];
                if (app->has_icon)
                    draw_custom_icon(app->icon_pixels, mx + 16, row_y + 4,
                                     28u);
                else
                    wm_icon(mx + 16, row_y + 4, MOSWM_ICON_APP, 28u);
            } else {
                moswm_file_icon_t icon = item->kind == LAUNCHER_FILES
                    ? MOSWM_ICON_FOLDER
                    : item->kind == LAUNCHER_SETTINGS ? MOSWM_ICON_SETTINGS
                                                      : MOSWM_ICON_IMAGE;
                wm_icon(mx + 16, row_y + 4, icon, 28u);
            }
            char shown[DESKTOP_APP_NAME_SIZE];
            fit_text_px(shown, sizeof(shown), launcher_label(item), mw - 80, 2u);
            wm_text(mx + 56, row_y + 10, shown, row_text, 0, 2);
        }
        clip = saved_clip;
        if (max_scroll > 0) {
            /* Scrollbar for the A-Z list; it can be dragged. */
            int32_t track = list_bottom - list_top, thumb_y, thumb;
            launcher_thumb(&thumb_y, &thumb);
            fill_rounded_rect(mx + mw - 10, list_top, 6, track, 3,
                              aero ? 0x30000000u : 0x30FFFFFFu);
            fill_rounded_rect(mx + mw - 10, thumb_y, 6, thumb, 3,
                              launcher_dragging ? (0xE0000000u |
                                  (accent_color & 0x00FFFFFFu))
                              : aero ? 0xA06A7F94u : 0xA0FFFFFFu);
        }
        {
            /* power button */
            int32_t bx, by;
            launcher_power_rect(&bx, &by);
            fill_rounded_rect(bx, by, LAUNCHER_POWER_SIZE, LAUNCHER_POWER_SIZE,
                              LAUNCHER_POWER_SIZE / 2,
                              aero ? 0x50FFFFFFu : 0x40FFFFFFu);
            draw_power_symbol(bx + LAUNCHER_POWER_SIZE / 2 - 1,
                              by + LAUNCHER_POWER_SIZE / 2 + 1, 0xF0FFFFFFu);
        }
        if (!aero) fill_rect(mx + 18, my + mh - 34, mw - 36, 1, 0xFF353C42u);
        /* Fitted, because the fallback bitmap font is wider than the menu. */
        char hint[48];
        fit_text_px(hint, sizeof(hint),
                    launcher_query_length ? "Enter opens it, Esc clears"
                    : max_scroll > 0 && launcher_scroll < max_scroll
                        ? "Scroll for more applications"
                        : "Right-click an app to add it to the desktop",
                    mw - 36, 1);
        wm_text(mx + 18, my + mh - 22, hint,
                aero ? 0xFFF2F6F9u : 0xFF8A9AA6u, aero ? 0x90000000u : 0u, 1);
    }
    popup_layer_end(POPUP_START);
    if (status_message[0])
        wm_text(desk.left + 8, desk.top + 8, status_message, 0xFFFFE696u, 0xAA000000u, 2);
}

/* ------------------------------------------- right-click menu and dialogs */

static void menu_add(menu_action_t action, const char* label,
                     moswm_file_icon_t icon, bool separator_before,
                     bool enabled) {
    if (menu_item_count >= MENU_MAX_ITEMS) return;
    menu_items[menu_item_count++] = (menu_item_t){
        action, label, icon, separator_before, enabled};
}

static int32_t menu_height(void) {
    int32_t height = 12;
    for (uint32_t i = 0; i < menu_item_count; i++)
        height += MENU_ITEM_HEIGHT + (menu_items[i].separator_before ? 9 : 0);
    return height;
}

static void menu_show(click_action_t target, const char* path) {
    menu_target = target;
    strcpy(menu_path, path);
    menu_x = cursor_x;
    menu_y = cursor_y;
    int32_t height = menu_height();
    rect_t area = screen_at(cursor_x, cursor_y)->area;
    if (menu_x + MENU_WIDTH + 4 > area.right)
        menu_x = area.right - MENU_WIDTH - 4;
    if (menu_y + height + 4 > area.bottom)
        menu_y = area.bottom - height - 4;
    if (menu_x < area.left + 4) menu_x = area.left + 4;
    if (menu_y < area.top + 4) menu_y = area.top + 4;
    menu_hover = UINT32_MAX;
    menu_open = menu_item_count != 0u;
}

/* Menu for one item: a Files entry, or a Home/System/application icon. */
static void menu_show_for_item(click_action_t target, const char* path) {
    if (strlen(path) >= sizeof(menu_path)) return;
    menu_item_count = 0;
    bool editable = !path_is_protected(path);
    bool on_desktop = user_desktop[0] && path_has_prefix(path, user_desktop);
    menu_add(MENU_ACTION_OPEN, "Open", MOSWM_ICON_FOLDER, false, true);
    if (target == CLICK_ACTION_APPLICATION ||
        target == CLICK_ACTION_DESKTOP_FILE)
        menu_add(MENU_ACTION_SHOW_IN_FILES, "Show in Files",
                 MOSWM_ICON_COMPUTER, false, true);
    if (name_has_extension(path, ".qoi"))
        menu_add(MENU_ACTION_SET_WALLPAPER, "Set as wallpaper",
                 MOSWM_ICON_IMAGE, false, true);
    if ((target == CLICK_ACTION_APPLICATION ||
         target == CLICK_ACTION_BROWSER_ENTRY) && !on_desktop &&
        user_desktop[0])
        menu_add(MENU_ACTION_ADD_TO_DESKTOP, "Add to desktop",
                 MOSWM_ICON_DESKTOP, false, true);
    bool folder = fs_is_directory(path);
    if ((folder || is_code_name(path) || is_text_name(path)) &&
        fs_exists(MOSDESK_CODE_PATH))
        menu_add(MENU_ACTION_OPEN_CODE, "Open in Code", MOSWM_ICON_CODE,
                 false, true);
    if (folder && fs_exists(MOSDESK_TERMINAL_PATH))
        menu_add(MENU_ACTION_TERMINAL_HERE, "Open in Terminal",
                 MOSWM_ICON_TERMINAL, false, true);
    if (target == CLICK_ACTION_APPLICATION ||
        target == CLICK_ACTION_BROWSER_ENTRY ||
        target == CLICK_ACTION_DESKTOP_FILE) {
        menu_add(MENU_ACTION_CUT, "Cut", MOSWM_ICON_PASTE, true, editable);
        menu_add(MENU_ACTION_COPY, "Copy", MOSWM_ICON_COPY, false, true);
        if (target != CLICK_ACTION_APPLICATION && !is_archive_name(path) &&
            fs_exists(MOSDESK_ARCHIVES_PATH))
            menu_add(MENU_ACTION_COMPRESS, "Compress to ZIP", MOSWM_ICON_ARCHIVE, false,
                     editable);
        menu_add(MENU_ACTION_COPY_TO, "Copy to...", MOSWM_ICON_COPY, false,
                 true);
        menu_add(MENU_ACTION_MOVE_TO, "Move to...", MOSWM_ICON_FOLDER, false,
                 editable);
        menu_add(MENU_ACTION_RENAME, "Rename", MOSWM_ICON_EDIT, false,
                 editable);
        menu_add(MENU_ACTION_DELETE, "Delete", MOSWM_ICON_TRASH, false,
                 editable);
    }
    menu_show(target, path);
}

/* Menu for the empty part of a folder shown in Files. */
static void menu_show_for_folder(const char* directory) {
    menu_item_count = 0;
    menu_add(MENU_ACTION_PASTE, "Paste", MOSWM_ICON_PASTE, false,
             clipboard_path[0] != '\0');
    menu_add(MENU_ACTION_NEW_FOLDER, "New folder", MOSWM_ICON_NEWFOLDER,
             false, true);
    menu_add(MENU_ACTION_REFRESH, "Refresh", MOSWM_ICON_REFRESH, true, true);
    if (fs_exists(MOSDESK_TERMINAL_PATH))
        menu_add(MENU_ACTION_TERMINAL_HERE, "Open in Terminal",
                 MOSWM_ICON_TERMINAL, false, true);
    if (fs_exists(MOSDESK_CODE_PATH))
        menu_add(MENU_ACTION_OPEN_CODE, "Open folder in Code",
                 MOSWM_ICON_CODE, false, true);
    menu_add(MENU_ACTION_TOGGLE_HIDDEN,
             browser_show_hidden ? "Hide hidden files" : "Show hidden files",
             MOSWM_ICON_INFO, true, true);
    menu_show(CLICK_ACTION_NONE, directory);
}

static void menu_show_for_clock(void) {
    menu_item_count = 0;
    menu_add(MENU_ACTION_TIME_SETTINGS, "Date & time settings",
             MOSWM_ICON_SETTINGS, false, true);
    menu_show(CLICK_ACTION_NONE, "");
}

/* The windows without a button of their own, above the "+N" button. */
static void menu_show_for_windows(const syscall_window_info_t* windows,
                                  uint64_t count) {
    static char titles[MAX_WINDOWS][32];
    taskbar_layout_t layout = taskbar_windows(count);
    menu_item_count = 0;
    for (uint32_t i = layout.shown, n = 0; i < layout.total; i++, n++) {
        fit_text_px(titles[n], sizeof(titles[n]), windows[i].title,
                    MENU_WIDTH - 54, 1u);
        menu_window_ids[n] = windows[i].id;
        menu_add((menu_action_t)(MENU_ACTION_WINDOW + n), titles[n],
                 standard_window_icon(windows[i].id), false, true);
    }
    menu_show(CLICK_ACTION_NONE, "");
    int32_t top = panel_top() - 4 - menu_height();
    menu_y = top < desk.top + 4 ? desk.top + 4 : top;
}

static const cached_window_t* menu_window_entry(menu_action_t action) {
    if (action < MENU_ACTION_WINDOW || action >= MENU_ACTION_WINDOW_LAST)
        return NULL;
    uint32_t id = menu_window_ids[action - MENU_ACTION_WINDOW];
    for (uint32_t i = 0; i < MAX_WINDOWS; i++)
        if (cache[i].id == id) return &cache[i];
    return NULL;
}

static void menu_show_for_power(void) {
    menu_item_count = 0;
    menu_add(MENU_ACTION_SHUTDOWN, "Shut down", MOSWM_ICON_COMPUTER, false, true);
    menu_add(MENU_ACTION_RESTART, "Restart", MOSWM_ICON_REFRESH, false, true);
    menu_show(CLICK_ACTION_NONE, "");
}

static void menu_show_for_desktop(void) {
    menu_item_count = 0;
    menu_add(MENU_ACTION_FILES, "Open Files", MOSWM_ICON_FOLDER, false, true);
    menu_add(MENU_ACTION_WALLPAPERS, "Change wallpaper", MOSWM_ICON_IMAGE,
             false, true);
    menu_add(MENU_ACTION_DISPLAY_SETTINGS, "Display settings",
             MOSWM_ICON_COMPUTER, false, true);
    menu_add(MENU_ACTION_SETTINGS, "Settings", MOSWM_ICON_SETTINGS, false,
             true);
    menu_add(MENU_ACTION_REFRESH, "Refresh desktop", MOSWM_ICON_REFRESH,
             true, true);
    menu_show(CLICK_ACTION_NONE, "");
}

static uint32_t menu_item_at(int32_t px, int32_t py) {
    if (!menu_open || px < menu_x || px >= menu_x + MENU_WIDTH)
        return UINT32_MAX;
    int32_t y = menu_y + 6;
    for (uint32_t i = 0; i < menu_item_count; i++) {
        if (menu_items[i].separator_before) y += 9;
        if (py >= y && py < y + MENU_ITEM_HEIGHT) return i;
        y += MENU_ITEM_HEIGHT;
    }
    return UINT32_MAX;
}

static void draw_context_menu(void) {
    if (!menu_open) return;
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    int32_t height = menu_height();
    bool aero = ui_style == MOSDESK_UI_STYLE_AERO;
    if (aero) {
        /* Windows 7 menu: light grey, an icon gutter, blue hover. */
        fill_rect(menu_x + 3, menu_y + 3, MENU_WIDTH, height, 0x40000000u);
        fill_rect(menu_x, menu_y, MENU_WIDTH, height, 0xFFF0F0F0u);
        stroke_rect(menu_x, menu_y, MENU_WIDTH, height, 0xFF979797u);
        fill_rect(menu_x + 2, menu_y + 2, 30, height - 4, 0xFFF1F1F1u);
        fill_rect(menu_x + 32, menu_y + 2, 1, height - 4, 0xFFE2E3E3u);
        fill_rect(menu_x + 33, menu_y + 2, 1, height - 4, 0xFFFFFFFFu);
    } else if (liquid_style()) {
        liquid_menu(menu_x, menu_y, MENU_WIDTH, height, 12);
    } else {
    fill_rounded_rect(menu_x - 4, menu_y - 2, MENU_WIDTH + 8, height + 8, 11,
                      0x30000000u);
    fill_rounded_rect(menu_x, menu_y, MENU_WIDTH, height, 8, 0xFF3A4249u);
    fill_rounded_rect(menu_x + 1, menu_y + 1, MENU_WIDTH - 2, height - 2, 7,
                      0xFF1F2428u);
    }
    int32_t y = menu_y + 6;
    for (uint32_t i = 0; i < menu_item_count; i++) {
        const menu_item_t* item = &menu_items[i];
        if (item->separator_before) {
            if (aero) {
                fill_rect(menu_x + 36, y + 4, MENU_WIDTH - 40, 1, 0xFFE0E0E0u);
                fill_rect(menu_x + 36, y + 5, MENU_WIDTH - 40, 1, 0xFFFFFFFFu);
            } else {
                fill_rect(menu_x + 12, y + 4, MENU_WIDTH - 24, 1, 0xFF3A4249u);
            }
            y += 9;
        }
        uint32_t item_hover = hover_amount(positioned_hover_key(
            HOVER_KEY_MENU, menu_x, menu_y, i));
        if (item_hover && aero) {
            fill_gradient_rounded(menu_x + 3, y, MENU_WIDTH - 6,
                                  MENU_ITEM_HEIGHT, 3u,
                                  hover_alpha(0xFFF2F8FEu, item_hover),
                                  hover_alpha(0xFFDCEBFCu, item_hover));
            stroke_rounded_rect(menu_x + 3, y, MENU_WIDTH - 6,
                                MENU_ITEM_HEIGHT, 3u,
                                hover_alpha(0xFFAECFF7u, item_hover));
        } else if (item_hover) {
            fill_rounded_rect(menu_x + 5, y, MENU_WIDTH - 10,
                              MENU_ITEM_HEIGHT, 5,
                              hover_alpha(0x66000000u |
                                          (accent & 0x00FFFFFFu),
                                          item_hover));
        }
        const cached_window_t* window = menu_window_entry(item->action);
        if (window && window->has_icon)
            draw_custom_icon(window->icon_pixels, menu_x + 8 + (aero ? 0 : 5),
                             y + 6, 18u);
        else
            wm_icon(menu_x + 8 + (aero ? 0 : 5), y + 6, item->icon, 18u);
        wm_text(menu_x + 42, y + 10, item->label,
                aero ? (item->enabled ? 0xFF000000u : 0xFF8D8D8Du)
                     : (item->enabled ? 0xFFF2F6F9u : 0xFF6F7C86u), 0, 1u);
        y += MENU_ITEM_HEIGHT;
    }
}

static void dialog_bounds(int32_t* x, int32_t* y, int32_t* width,
                          int32_t* height) {
    *width = desk_width() > 452 ? 420 : desk_width() - 32;
    *height = 186;
    *x = (desk.left + desk.right - *width) / 2;
    *y = (desk.top + panel_top() - *height) / 2;
    if (*y < desk.top + 8) *y = desk.top + 8;
}

/* The box a dialog is drawn in: a dark rounded frame, or in the Aero
 * style a glass frame around a light panel. */
static void draw_dialog_frame(int32_t x, int32_t y, int32_t width,
                              int32_t height) {
    fill_rect(0, 0, (int32_t)display.width, (int32_t)display.height,
              0x660A1218u);
    if (ui_style == MOSDESK_UI_STYLE_AERO) {
        fill_rounded_rect(x - 10, y - 6, width + 20, height + 18, 14,
                          0x30000000u);
        glass_rounded(x - 7, y - 7, width + 14, height + 14, 8u,
                      0xFF000000u | (accent_color & 0x00FFFFFFu), 0x80u,
                      0x50u, 20, NULL);
        stroke_rounded_rect(x - 7, y - 7, width + 14, height + 14, 8u,
                            0xC0102030u);
        stroke_rounded_rect(x - 6, y - 6, width + 12, height + 12, 7u,
                            0x70FFFFFFu);
        fill_rect(x, y, width, height, 0xFFF0F0F0u);
        stroke_rect(x - 1, y - 1, width + 2, height + 2, 0xA0243447u);
        return;
    }
    fill_rounded_rect(x - 4, y - 2, width + 8, height + 10, 14, 0x30000000u);
    fill_rounded_rect(x, y, width, height, 12, 0xFF3A4249u);
    fill_rounded_rect(x + 2, y + 2, width - 4, height - 4, 10, 0xFFF3F5F6u);
}

/* A dialog button: `primary` is the action, `danger` makes it red. */
static void draw_dialog_button(int32_t x, int32_t y, int32_t width,
                               int32_t height, const char* label,
                               bool primary, bool danger, bool hover) {
    bool aero = ui_style == MOSDESK_UI_STYLE_AERO;
    uint32_t text = 0xFF34434Cu;
    if (aero) {
        aero_button(x, y, width, height, hover, primary);
        text = 0xFF000000u;
    } else if (primary) {
        uint32_t base = danger ? 0xFFC8383Du : (accent_color | 0xFF000000u);
        fill_rounded_rect(x, y, width, height, 7,
                          hover ? mix_color(base, 0xFFFFFFFFu, 36u) : base);
        text = 0xFFFFFFFFu;
    } else {
        fill_rounded_rect(x, y, width, height, 7,
                          hover ? 0xFFD0D8DDu : 0xFFDCE2E6u);
    }
    wm_text(x + (width - (int32_t)moswm_text_width(label, 1u)) / 2,
            y + (height - 12) / 2, label, text, 0, 1);
}

/* ------------------------------------------ Copy to / Move to folder picker
 *
 * A popup over the desktop that lists folders: click one to go into it,
 * use Home, System and Up to move around, then Copy here / Move here. */
#define PICKER_ROW_HEIGHT 30
static bool picker_move;
static char picker_dir[BROWSER_PATH_SIZE];
static syscall_dirent_t* picker_folders;
static uint32_t picker_folder_count;
static uint32_t picker_scroll;
static uint32_t picker_hover = UINT32_MAX;
static uint32_t picker_tool_hover = UINT32_MAX;
static uint32_t picker_button_hover;    /* 0 none, 1 cancel, 2 confirm */
static uint32_t picker_generation;

static void picker_bounds(int32_t* x, int32_t* y, int32_t* width,
                          int32_t* height) {
    int32_t work = panel_top() - desk.top;
    *width = desk_width() > 532 ? 500 : desk_width() - 32;
    *height = work > 472 ? 440 : work - 32;
    *x = (desk.left + desk.right - *width) / 2;
    *y = desk.top + (work - *height) / 2;
    if (*y < desk.top + 8) *y = desk.top + 8;
}

static int32_t picker_list_top(void) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    return y + 118;
}

static uint32_t picker_visible_rows(void) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    int32_t rows = (y + height - 64 - picker_list_top()) / PICKER_ROW_HEIGHT;
    return rows > 0 ? (uint32_t)rows : 0u;
}

/* Lists the folders of `directory` (sorted by name). */
static void picker_load(const char* directory) {
    if (strlen(directory) >= sizeof(picker_dir)) return;
    memmove(picker_dir, directory, strlen(directory) + 1u);
    wm_free(picker_folders);
    uint32_t count = 0;
    picker_folders = fs_list(picker_dir, &count);
    picker_folder_count = 0;
    for (uint32_t i = 0; picker_folders && i < count; i++) {
        if (picker_folders[i].hidden ||
            picker_folders[i].type != SYSCALL_DIRENT_TYPE_DIR)
            continue;
        syscall_dirent_t moving = picker_folders[i];
        uint32_t slot = picker_folder_count++;
        while (slot > 0 &&
               compare_names(picker_folders[slot - 1u].name, moving.name) > 0) {
            picker_folders[slot] = picker_folders[slot - 1u];
            slot--;
        }
        picker_folders[slot] = moving;
    }
    picker_scroll = 0;
    picker_hover = UINT32_MAX;
    picker_generation++;
}

static void picker_open(bool move, const char* source) {
    char parent[BROWSER_PATH_SIZE];
    if (!path_parent(parent, sizeof(parent), source)) strcpy(parent, "0:/");
    open_dialog(DIALOG_PICK_FOLDER, source, "");
    picker_move = move;
    picker_button_hover = 0;
    picker_tool_hover = UINT32_MAX;
    picker_load(parent);
}

static void close_dialog(void) {
    if (dialog_kind == DIALOG_DISPLAY) {
        display_answer(false);
        return;
    }
    dialog_kind = DIALOG_NONE;
    wm_free(picker_folders);
    picker_folders = NULL;
    picker_folder_count = 0;
}

static void picker_go_up(void) {
    char parent[BROWSER_PATH_SIZE];
    if (strcmp(picker_dir, "0:/") &&
        path_parent(parent, sizeof(parent), picker_dir))
        picker_load(parent);
}

/* Toolbar: Home, System, Up. */
static int32_t picker_tool_x(uint32_t index) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    return x + 20 + (int32_t)index * 38;
}

static uint32_t picker_tool_at(int32_t px, int32_t py) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    if (py < y + 72 || py >= y + 106) return UINT32_MAX;
    for (uint32_t i = 0; i < 3u; i++)
        if (px >= picker_tool_x(i) && px < picker_tool_x(i) + 34) return i;
    return UINT32_MAX;
}

static uint32_t picker_row_at(int32_t px, int32_t py) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    int32_t top = picker_list_top();
    if (px < x + 20 || px >= x + width - 20 || py < top) return UINT32_MAX;
    uint32_t row = (uint32_t)(py - top) / PICKER_ROW_HEIGHT;
    if (row >= picker_visible_rows() ||
        picker_scroll + row >= picker_folder_count)
        return UINT32_MAX;
    return picker_scroll + row;
}

/* 1 Cancel, 2 Copy/Move here, 0 neither. */
static uint32_t picker_button_at(int32_t px, int32_t py) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    int32_t button_y = y + height - 50;
    int32_t confirm_x = x + width - 20 - 132;
    int32_t cancel_x = confirm_x - 10 - 100;
    if (py < button_y || py >= button_y + 34) return 0u;
    if (px >= confirm_x && px < confirm_x + 132) return 2u;
    if (px >= cancel_x && px < cancel_x + 100) return 1u;
    return 0u;
}

static void draw_picker(void) {
    int32_t x, y, width, height;
    picker_bounds(&x, &y, &width, &height);
    bool aero = ui_style == MOSDESK_UI_STYLE_AERO;
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    draw_dialog_frame(x, y, width, height);
    wm_icon(x + 20, y + 16, picker_move ? MOSWM_ICON_FOLDER : MOSWM_ICON_COPY,
            28u);
    wm_text(x + 60, y + 14, picker_move ? "Move to..." : "Copy to...",
            0xFF273640u, 0, 2);
    char line[SYSCALL_DIRENT_NAME_SIZE + 24];
    strcpy(line, "Choose a folder for ");
    fit_text_px(line + 20, sizeof(line) - 20u, path_name(dialog_path),
                width - 210, 1u);
    wm_text(x + 60, y + 42, line, 0xFF667680u, 0, 1);

    static const moswm_file_icon_t tools[3] = {
        MOSWM_ICON_HOME, MOSWM_ICON_COMPUTER, MOSWM_ICON_UP};
    for (uint32_t i = 0; i < 3u; i++) {
        int32_t tx = picker_tool_x(i);
        if (picker_tool_hover == i)
            fill_rounded_rect(tx, y + 72, 34, 34, 6,
                              aero ? 0xFFDCEBFCu : 0xFFD4E4EFu);
        wm_icon(tx + 6, y + 78, tools[i], 22u);
    }
    int32_t field_x = picker_tool_x(3u) + 6;
    int32_t field_width = x + width - 20 - field_x;
    fill_rounded_rect(field_x, y + 74, field_width, 30, aero ? 2u : 6u,
                      aero ? 0xFFABADB3u : 0xFFC9D3DAu);
    fill_rounded_rect(field_x + 1, y + 75, field_width - 2, 28,
                      aero ? 1u : 5u, 0xFFFFFFFFu);
    char shown[BROWSER_PATH_SIZE];
    fit_text_px(shown, sizeof(shown), picker_dir, field_width - 20, 1u);
    wm_text(field_x + 10, y + 84, shown, 0xFF34434Cu, 0, 1u);

    /* Folder list. */
    int32_t top = picker_list_top();
    uint32_t rows = picker_visible_rows();
    int32_t list_height = (int32_t)rows * PICKER_ROW_HEIGHT + 4;
    fill_rect(x + 18, top - 2, width - 36, list_height, 0xFFFFFFFFu);
    stroke_rect(x + 18, top - 2, width - 36, list_height,
                aero ? 0xFFABADB3u : 0xFFD2D9DEu);
    for (uint32_t row = 0; row < rows; row++) {
        uint32_t index = picker_scroll + row;
        if (index >= picker_folder_count) break;
        int32_t ry = top + (int32_t)row * PICKER_ROW_HEIGHT;
        if (picker_hover == index) {
            if (aero) {
                fill_gradient_rounded(x + 21, ry, width - 42,
                                      PICKER_ROW_HEIGHT - 2, 3u, 0xFFF2F8FEu,
                                      0xFFDCEBFCu);
                stroke_rounded_rect(x + 21, ry, width - 42,
                                    PICKER_ROW_HEIGHT - 2, 3u, 0xFFAECFF7u);
            } else {
                fill_rounded_rect(x + 21, ry, width - 42,
                                  PICKER_ROW_HEIGHT - 2, 5,
                                  0x38000000u | (accent & 0x00FFFFFFu));
            }
        }
        wm_icon(x + 30, ry + 4, MOSWM_ICON_FOLDER, 20u);
        char label[SYSCALL_DIRENT_NAME_SIZE];
        fit_text_px(label, sizeof(label), picker_folders[index].name,
                    width - 110, 1u);
        wm_text(x + 60, ry + 9, label, 0xFF273640u, 0, 1u);
    }
    if (!picker_folder_count)
        wm_text(x + 32, top + 12, "No folders here", 0xFF7A8A95u, 0, 1u);
    if (picker_folder_count > rows && rows) {
        int32_t track = list_height - 8;
        int32_t thumb = track * (int32_t)rows / (int32_t)picker_folder_count;
        if (thumb < 20) thumb = 20;
        uint32_t max_scroll = picker_folder_count - rows;
        int32_t thumb_y = top + 2 + (track - thumb) * (int32_t)picker_scroll /
                          (int32_t)max_scroll;
        fill_rounded_rect(x + width - 28, thumb_y, 5, thumb, 2, 0xFFA9B8C3u);
    }

    if (dialog_error[0])
        wm_text(x + 20, y + height - 72 + 4, dialog_error, 0xFFB43A32u, 0, 1);
    int32_t button_y = y + height - 50;
    int32_t confirm_x = x + width - 20 - 132;
    int32_t cancel_x = confirm_x - 10 - 100;
    draw_dialog_button(cancel_x, button_y, 100, 34, "Cancel", false, false,
                       picker_button_hover == 1u);
    draw_dialog_button(confirm_x, button_y, 132, 34,
                       picker_move ? "Move here" : "Copy here", true, false,
                       picker_button_hover == 2u);
}

static void picker_update_hover(void) {
    picker_hover = picker_row_at(cursor_x, cursor_y);
    picker_tool_hover = picker_tool_at(cursor_x, cursor_y);
    picker_button_hover = picker_button_at(cursor_x, cursor_y);
}

static void picker_wheel(int32_t wheel) {
    uint32_t rows = picker_visible_rows();
    uint32_t max_scroll = picker_folder_count > rows
        ? picker_folder_count - rows : 0u;
    if (wheel < 0)
        picker_scroll = picker_scroll + 3u > max_scroll ? max_scroll
                                                        : picker_scroll + 3u;
    else if (wheel > 0)
        picker_scroll = picker_scroll > 3u ? picker_scroll - 3u : 0u;
    picker_update_hover();
}

static void draw_dialog(void) {
    if (dialog_kind == DIALOG_NONE) return;
    if (dialog_kind == DIALOG_PICK_FOLDER) {
        draw_picker();
        return;
    }
    if (dialog_kind == DIALOG_DISPLAY) {
        draw_display_question();
        return;
    }
    int32_t x, y, width, height;
    dialog_bounds(&x, &y, &width, &height);
    bool deleting = dialog_kind == DIALOG_DELETE;
    draw_dialog_frame(x, y, width, height);
    wm_icon(x + 22, y + 18, deleting ? MOSWM_ICON_TRASH
            : dialog_kind == DIALOG_RENAME ? MOSWM_ICON_EDIT
            : MOSWM_ICON_NEWFOLDER, 28u);
    wm_text(x + 62, y + 24,
            deleting ? "Delete this item?"
                : dialog_kind == DIALOG_RENAME ? "Rename" : "New folder",
            0xFF273640u, 0, 2);
    if (deleting) {
        char name[SYSCALL_DIRENT_NAME_SIZE];
        fit_text_px(name, sizeof(name), path_name(dialog_path), width - 48,
                    2u);
        wm_text(x + 24, y + 68, name, 0xFF34434Cu, 0, 2);
        wm_text(x + 24, y + 96,
                fs_is_directory(dialog_path)
                    ? "The folder and everything in it will be removed."
                    : "It will be removed permanently.",
                0xFF667680u, 0, 1);
    } else {
        fill_rounded_rect(x + 24, y + 62, width - 48, 36, 6, 0xFFBCC6CDu);
        fill_rounded_rect(x + 25, y + 63, width - 50, 34, 5, 0xFFFFFFFFu);
        char shown[SYSCALL_DIRENT_NAME_SIZE];
        fit_text_px(shown, sizeof(shown), dialog_text, width - 80, 1u);
        wm_text(x + 36, y + 76, shown, 0xFF273640u, 0, 1);
        fill_rect(x + 38 + (int32_t)moswm_text_width(shown, 1u), y + 70, 1,
                  20, accent_color | 0xFF000000u);
    }
    if (dialog_error[0])
        wm_text(x + 24, y + 110, dialog_error, 0xFFB43A32u, 0, 1);
    else if (!deleting)
        wm_text(x + 24, y + 110, "Enter to confirm, Esc to cancel",
                0xFF7A8A95u, 0, 1);
    int32_t button_y = y + height - 52;
    int32_t confirm_x = x + width - 24 - 112;
    int32_t cancel_x = confirm_x - 10 - 100;
    const char* confirm = deleting ? "Delete"
        : dialog_kind == DIALOG_RENAME ? "Rename" : "Create";
    draw_dialog_button(cancel_x, button_y, 100, 34, "Cancel", false, false,
                       false);
    draw_dialog_button(confirm_x, button_y, 112, 34, confirm, true, deleting,
                       false);
}

static void reload_desktop_apps(void) {
    desktop_app_count = 0;
    load_desktop_apps();
    desktop_files_signature = 0;
    reload_desktop_files();
    desktop_apps_generation++;
}

/* Brings Files and the desktop up to date after a file operation. */
static void after_file_change(const char* directory, const char* select) {
    if (browser_window_id && !strcmp(browser_path, directory)) {
        browser_refresh_directory();
        if (select) browser_select_name(select);
    }
    if (path_has_prefix(directory, "0:/programs")) reload_desktop_apps();
    if (user_desktop[0] && path_has_prefix(directory, user_desktop))
        reload_desktop_files();
}

/* Copies or moves dialog_path into the folder the picker shows. */
static void picker_confirm(void) {
    char parent[BROWSER_PATH_SIZE];
    char target[BROWSER_PATH_SIZE];
    const char* name = path_name(dialog_path);
    if (!fs_exists(dialog_path)) {
        strcpy(dialog_error, "The item no longer exists.");
        return;
    }
    if (path_has_prefix(picker_dir, dialog_path)) {
        strcpy(dialog_error, "A folder cannot go inside itself.");
        return;
    }
    bool have_parent = path_parent(parent, sizeof(parent), dialog_path);
    if (picker_move && have_parent && !strcmp(parent, picker_dir)) {
        strcpy(dialog_error, "It is already in this folder.");
        return;
    }
    if (picker_move) {
        if (!path_join(target, sizeof(target), picker_dir, name)) {
            strcpy(dialog_error, "That path is too long.");
            return;
        }
        if (fs_exists(target)) {
            strcpy(dialog_error, "That name is already used there.");
            return;
        }
        if (!fs_rename(dialog_path, target)) {
            strcpy(dialog_error, "Unable to move the item there.");
            return;
        }
        if (path_has_prefix(clipboard_path, dialog_path))
            clipboard_path[0] = '\0';
    } else {
        if (!unique_copy_path(target, sizeof(target), picker_dir, name)) {
            strcpy(dialog_error, "Unable to choose a name for the copy.");
            return;
        }
        if (!fs_copy_tree(dialog_path, target, 0)) {
            if (fs_exists(target)) fs_delete_tree(target, 0);
            strcpy(dialog_error, "Unable to copy the item there.");
            return;
        }
    }
    char destination[BROWSER_PATH_SIZE];
    strcpy(destination, picker_dir);
    bool moved = picker_move;
    close_dialog();
    if (moved && have_parent) after_file_change(parent, NULL);
    after_file_change(destination, path_name(target));
    browser_note(moved ? "Moved" : "Copied", false);
}

static void picker_click(void) {
    uint32_t tool = picker_tool_at(cursor_x, cursor_y);
    if (tool == 0u) {
        picker_load(user_home);
    } else if (tool == 1u) {
        picker_load("0:/");
    } else if (tool == 2u) {
        picker_go_up();
    } else {
        uint32_t row = picker_row_at(cursor_x, cursor_y);
        uint32_t button = picker_button_at(cursor_x, cursor_y);
        char next[BROWSER_PATH_SIZE];
        if (row != UINT32_MAX &&
            path_join(next, sizeof(next), picker_dir,
                      picker_folders[row].name))
            picker_load(next);
        else if (button == 1u)
            close_dialog();
        else if (button == 2u)
            picker_confirm();
        else
            return;
    }
    dialog_error[0] = '\0';
    picker_update_hover();
}

/* "Add to desktop": a shortcut to `path` in the user's Desktop folder. */
static void add_to_desktop(const char* path) {
    char name[SYSCALL_DIRENT_NAME_SIZE];
    char link[BROWSER_PATH_SIZE];
    bool from_files = browser_window_id && path_has_prefix(path, browser_path);
    for (uint32_t i = 0; i < desktop_file_count; i++) {
        if (!strcmp(desktop_files[i].target, path) ||
            !strcmp(desktop_files[i].path, path)) {
            open_note(from_files, "It is already on the desktop", false);
            return;
        }
    }
    const char* base = path_name(path);
    if (!(fs_is_directory(path) ? false
          : app_label(name, sizeof(name) - 4u, base))) {
        size_t length = strlen(base);
        if (length >= sizeof(name) - 4u) length = sizeof(name) - 5u;
        memcpy(name, base, length);
        name[length] = '\0';
    }
    memcpy(name + strlen(name), SHORTCUT_EXTENSION,
           sizeof(SHORTCUT_EXTENSION));
    if (!user_desktop[0] ||
        !unique_copy_path(link, sizeof(link), user_desktop, name) ||
        !write_shortcut(link, path)) {
        open_note(from_files, "Unable to add it to the desktop", true);
        return;
    }
    after_file_change(user_desktop, path_name(link));
    /* The new icon says it on the desktop; Files gets a note. */
    if (from_files) browser_note("Added to the desktop", false);
}

static void dialog_confirm(void) {
    char parent[BROWSER_PATH_SIZE];
    char target[BROWSER_PATH_SIZE];
    if (dialog_kind == DIALOG_PICK_FOLDER) {
        picker_confirm();
        return;
    }
    if (dialog_kind == DIALOG_DISPLAY) {
        display_answer(true);
        return;
    }
    if (dialog_kind == DIALOG_DELETE) {
        if (!path_parent(parent, sizeof(parent), dialog_path) ||
            !fs_delete_tree(dialog_path, 0)) {
            strcpy(dialog_error, "Unable to delete this item.");
            return;
        }
        if (path_has_prefix(clipboard_path, dialog_path))
            clipboard_path[0] = '\0';
        dialog_kind = DIALOG_NONE;
        after_file_change(parent, NULL);
        browser_note("Deleted", false);
        return;
    }
    if (!dialog_length || !strcmp(dialog_text, ".") ||
        !strcmp(dialog_text, "..")) {
        strcpy(dialog_error, "Type a name first.");
        return;
    }
    if (dialog_kind == DIALOG_NEW_FOLDER) {
        if (!path_join(target, sizeof(target), dialog_path, dialog_text)) {
            strcpy(dialog_error, "That name is too long.");
        } else if (fs_exists(target)) {
            strcpy(dialog_error, "That name is already used here.");
        } else if (mos_syscall3(SYS_MKDIR, (uint64_t)(uintptr_t)target, 0,
                                0) != SYS_SUCCESS) {
            strcpy(dialog_error, "Unable to create the folder.");
        } else {
            dialog_kind = DIALOG_NONE;
            after_file_change(dialog_path, dialog_text);
        }
        return;
    }
    if (!path_parent(parent, sizeof(parent), dialog_path) ||
        !path_join(target, sizeof(target), parent, dialog_text)) {
        strcpy(dialog_error, "That name is too long.");
        return;
    }
    if (!strcmp(target, dialog_path)) {
        dialog_kind = DIALOG_NONE;
        return;
    }
    if (fs_exists(target)) {
        strcpy(dialog_error, "That name is already used here.");
        return;
    }
    if (!fs_rename(dialog_path, target)) {
        strcpy(dialog_error, "Unable to rename this item.");
        return;
    }
    if (path_has_prefix(clipboard_path, dialog_path)) clipboard_path[0] = '\0';
    dialog_kind = DIALOG_NONE;
    after_file_change(parent, dialog_text);
}

static void dialog_key(const syscall_input_event_t* input) {
    if (input->key == 41u) {
        close_dialog();
        return;
    }
    if (input->key == 40u) {
        dialog_confirm();
        return;
    }
    if (dialog_kind == DIALOG_PICK_FOLDER) {
        if (input->key == 42u) picker_go_up();
        return;
    }
    if (dialog_kind == DIALOG_DELETE || dialog_kind == DIALOG_DISPLAY) return;
    if (input->key == 42u) {
        if (dialog_length) dialog_text[--dialog_length] = '\0';
        dialog_error[0] = '\0';
        return;
    }
    char character = (char)mos_syscall3(SYS_USB, SYS_USB_KEY_TO_ASCII,
        input->key, mosdesk_usb_modifiers(input->mods));
    if (character >= 32 && character <= 126 && character != '/' &&
        character != ':' && character != '\\' &&
        dialog_length + 1u < sizeof(dialog_text)) {
        dialog_text[dialog_length++] = character;
        dialog_text[dialog_length] = '\0';
        dialog_error[0] = '\0';
    }
}

static void dialog_click(void) {
    if (dialog_kind == DIALOG_PICK_FOLDER) {
        picker_click();
        return;
    }
    int32_t x, y, width, height;
    dialog_bounds(&x, &y, &width, &height);
    int32_t button_y = y + height - 52;
    int32_t confirm_x = x + width - 24 - 112;
    int32_t cancel_x = confirm_x - 10 - 100;
    if (cursor_y < button_y || cursor_y >= button_y + 34) return;
    if (cursor_x >= confirm_x && cursor_x < confirm_x + 112)
        dialog_confirm();
    else if (cursor_x >= cancel_x && cursor_x < cancel_x + 100)
        close_dialog();
}

/* Opens MOSdesk Settings, optionally on a named page ("wallpaper"). */
static void open_settings(const char* page) {
    const char* settings_path = SETTINGS_PROGRAM;
    const char* arguments[1] = {page};
    if ((int64_t)mos_syscall3(SYS_EXEC, (uint64_t)(uintptr_t)settings_path,
            page ? (uint64_t)(uintptr_t)arguments : 0, page ? 1u : 0u) < 0)
        strcpy(status_message, "Unable to open MOSdesk Settings");
}

static void paste_into(const char* directory) {
    char target[BROWSER_PATH_SIZE];
    const char* name = path_name(clipboard_path);
    if (!clipboard_path[0] || !fs_exists(clipboard_path)) {
        clipboard_path[0] = '\0';
        browser_note("The copied item no longer exists", true);
    } else if (path_has_prefix(directory, clipboard_path)) {
        browser_note("A folder cannot be pasted into itself", true);
    } else if (browser_clipboard_cut) {
        char parent[BROWSER_PATH_SIZE];
        if (!path_parent(parent, sizeof(parent), clipboard_path))
            parent[0] = '\0';
        if (!strcmp(parent, directory)) {
            browser_note("It is already in this folder", false);
        } else if (path_is_protected(clipboard_path)) {
            browser_note("This item cannot be moved", true);
        } else if (!path_join(target, sizeof(target), directory, name) ||
                   fs_exists(target)) {
            browser_note("That name is already used here", true);
        } else if (!fs_rename(clipboard_path, target)) {
            browser_note("Unable to move the item here", true);
        } else {
            /* parent still names the folder it came from. */
            clipboard_path[0] = '\0';
            browser_clipboard_cut = false;
            if (parent[0]) after_file_change(parent, NULL);
            after_file_change(directory, path_name(target));
            browser_note("Moved", false);
        }
    } else if (!unique_copy_path(target, sizeof(target), directory, name)) {
        browser_note("Unable to choose a name for the copy", true);
    } else if (!fs_copy_tree(clipboard_path, target, 0)) {
        if (fs_exists(target)) fs_delete_tree(target, 0);
        browser_note("Unable to paste here", true);
    } else {
        after_file_change(directory, path_name(target));
        browser_note("Pasted", false);
    }
}

static void run_menu_action(menu_action_t action) {
    char parent[BROWSER_PATH_SIZE];
    if (action >= MENU_ACTION_WINDOW && action < MENU_ACTION_WINDOW_LAST) {
        syscall_window_info_t info;
        if (mos_window_get_info(menu_window_ids[action - MENU_ACTION_WINDOW],
                                &info) == SYS_SUCCESS)
            activate_window(&info);
        return;
    }
    switch (action) {
        case MENU_ACTION_OPEN:
            if (menu_target == CLICK_ACTION_NONE) open_file(menu_path, false, true);
            else open_path(menu_target, menu_path);
            break;
        case MENU_ACTION_SHOW_IN_FILES:
            if (path_parent(parent, sizeof(parent), menu_path)) {
                browser_open(parent);
                browser_select_name(path_name(menu_path));
            }
            break;
        case MENU_ACTION_SET_WALLPAPER:
            set_wallpaper_image(menu_path);
            break;
        case MENU_ACTION_COPY:
            strcpy(clipboard_path, menu_path);
            mos_clipboard_set(menu_path);
            browser_clipboard_cut = false;
            browser_note("Copied", false);
            break;
        case MENU_ACTION_CUT:
            strcpy(clipboard_path, menu_path);
            mos_clipboard_set(menu_path);
            browser_clipboard_cut = true;
            browser_note("Cut - paste it where it should go", false);
            break;
        case MENU_ACTION_OPEN_CODE:
            run_with_path(MOSDESK_CODE_PATH, menu_path, "Code");
            break;
        case MENU_ACTION_COMPRESS:         /* Archives packs what is no archive */
            run_with_path(MOSDESK_ARCHIVES_PATH, menu_path, "Archives");
            break;
        case MENU_ACTION_TERMINAL_HERE:
            run_with_path(MOSDESK_TERMINAL_PATH, menu_path, "Terminal");
            break;
        case MENU_ACTION_TOGGLE_HIDDEN:
            browser_show_hidden = !browser_show_hidden;
            browser_rebuild_view();
            break;
        case MENU_ACTION_PASTE:
            paste_into(menu_path);
            break;
        case MENU_ACTION_RENAME:
            open_dialog(DIALOG_RENAME, menu_path, path_name(menu_path));
            break;
        case MENU_ACTION_DELETE:
            open_dialog(DIALOG_DELETE, menu_path, "");
            break;
        case MENU_ACTION_NEW_FOLDER:
            open_dialog(DIALOG_NEW_FOLDER, menu_path, "New folder");
            break;
        case MENU_ACTION_REFRESH:
            if (menu_path[0]) browser_refresh_directory();
            else reload_desktop_apps();
            break;
        case MENU_ACTION_FILES:
            browser_open(user_home);
            break;
        case MENU_ACTION_WALLPAPERS:
            open_settings("wallpaper");
            break;
        case MENU_ACTION_SETTINGS:
            open_settings(NULL);
            break;
        case MENU_ACTION_DISPLAY_SETTINGS:
            open_settings("display");
            break;
        case MENU_ACTION_TIME_SETTINGS:
            open_settings("time");
            break;
        case MENU_ACTION_ADD_TO_DESKTOP:
            add_to_desktop(menu_path);
            break;
        case MENU_ACTION_COPY_TO:
        case MENU_ACTION_MOVE_TO:
            picker_open(action == MENU_ACTION_MOVE_TO, menu_path);
            break;
        case MENU_ACTION_SHUTDOWN:
        case MENU_ACTION_RESTART: {
            uint64_t op = action == MENU_ACTION_SHUTDOWN ? SYS_POWER_SHUTDOWN
                                                         : SYS_POWER_REBOOT;
            mos_syscall1(SYS_POWER, op);
            /* only returns when the machine could not do it */
            open_note(false, action == MENU_ACTION_SHUTDOWN
                                 ? "This PC cannot be shut down from here."
                                 : "This PC could not be restarted.",
                      true);
            break;
        }
        default:
            break;
    }
}

/* Keys while Files has the focus (held keys repeat). */
static void browser_key(uint8_t key, uint8_t mods) {
    bool ctrl = (mods & SYSCALL_INPUT_MOD_CTRL) != 0;
    bool alt = (mods & SYSCALL_INPUT_MOD_ALT) != 0;
    bool shift = (mods & SYSCALL_INPUT_MOD_SHIFT) != 0;
    uint32_t rows = browser_visible_rows(browser_height);
    uint32_t page = rows > 1u ? rows - 1u : 1u;
    char path[BROWSER_PATH_SIZE];
    bool have = browser_selected_path(path, sizeof(path));
    if (key != 0x3Fu) browser_message[0] = '\0';
    if (alt) {
        if (key == 80u) browser_history_go(false);          /* Left */
        else if (key == 79u) browser_history_go(true);      /* Right */
        else if (key == 82u) browser_go_up();               /* Up */
        return;
    }
    if (ctrl) {
        switch (key) {
            case 6u:                                        /* C */
            case 27u:                                       /* X */
                if (!have) return;
                if (key == 27u && path_is_protected(path)) {
                    browser_note("This item cannot be moved", true);
                    return;
                }
                strcpy(clipboard_path, path);
                mos_clipboard_set(path);     /* its path, for other programs */
                browser_clipboard_cut = key == 27u;
                browser_note(key == 27u ? "Cut - paste it where it should go"
                                        : "Copied", false);
                return;
            case 25u: paste_into(browser_path); return;     /* V */
            case 17u:                                       /* N */
                open_dialog(DIALOG_NEW_FOLDER, browser_path, "New folder");
                return;
            case 11u:                                       /* H */
                browser_show_hidden = !browser_show_hidden;
                browser_rebuild_view();
                return;
            case 21u: browser_refresh_directory(); return;  /* R */
            case 23u:                                       /* T */
                if (fs_exists(MOSDESK_TERMINAL_PATH))
                    run_with_path(MOSDESK_TERMINAL_PATH, browser_path,
                                  "Terminal");
                return;
            case 8u:                                        /* E: Code */
                if (fs_exists(MOSDESK_CODE_PATH))
                    run_with_path(MOSDESK_CODE_PATH,
                                  have ? path : browser_path, "Code");
                return;
            case 26u: browser_close(); return;              /* W */
            case 4u:                                        /* A: first */
                if (browser_view_count) browser_selected = 0;
                browser_reveal_selected();
                return;
            default: return;
        }
    }
    uint32_t count = browser_view_count;
    uint32_t sel = browser_selected;
    switch (key) {
        case 81u:                                           /* Down */
            browser_selected = sel == UINT32_MAX ? 0u
                : sel + 1u < count ? sel + 1u : sel;
            break;
        case 82u:                                           /* Up */
            browser_selected = sel == UINT32_MAX ? (count ? count - 1u : 0u)
                : sel ? sel - 1u : 0u;
            break;
        case 78u:                                           /* PgDn */
            browser_selected = sel == UINT32_MAX ? 0u
                : sel + page < count ? sel + page : (count ? count - 1u : 0u);
            break;
        case 75u:                                           /* PgUp */
            browser_selected = sel == UINT32_MAX || sel < page ? 0u
                                                               : sel - page;
            break;
        case 74u: browser_selected = 0u; break;             /* Home */
        case 77u: browser_selected = count ? count - 1u : 0u; break;
        case 40u: case 88u:                                 /* Enter */
            if (have) {
                bool executable = browser_entry(sel)->type ==
                                  SYSCALL_DIRENT_TYPE_EXECUTABLE;
                open_file(path, executable, true);
            }
            return;
        case 42u:                                           /* Backspace */
            if (browser_filter[0]) {
                browser_filter[strlen(browser_filter) - 1u] = '\0';
                browser_rebuild_view();
                browser_reveal_selected();
            } else {
                browser_go_up();
            }
            return;
        case 41u:                                           /* Esc */
            if (browser_filter[0]) {
                browser_filter[0] = '\0';
                browser_rebuild_view();
                browser_reveal_selected();
            } else {
                browser_selected = UINT32_MAX;
                browser_generation++;
            }
            return;
        case 0x3Bu:                                         /* F2 */
            if (have && !path_is_protected(path))
                open_dialog(DIALOG_RENAME, path, path_name(path));
            return;
        case 76u:                                           /* Delete */
            if (have && !path_is_protected(path))
                open_dialog(DIALOG_DELETE, path, "");
            return;
        case 0x3Eu: browser_refresh_directory(); return;    /* F5 */
        default: {
            /* Anything that types a character filters the list. */
            char c = (char)mos_syscall3(SYS_USB, SYS_USB_KEY_TO_ASCII, key,
                                        mosdesk_usb_modifiers(mods));
            (void)shift;
            size_t n = strlen(browser_filter);
            if (c > 32 && c < 127 && n + 1u < sizeof(browser_filter)) {
                browser_filter[n] = c;
                browser_filter[n + 1u] = '\0';
                browser_rebuild_view();
                browser_reveal_selected();
            } else if (c == ' ' && n && n + 1u < sizeof(browser_filter)) {
                browser_filter[n] = ' ';
                browser_filter[n + 1u] = '\0';
                browser_rebuild_view();
            }
            return;
        }
    }
    if (!count) browser_selected = UINT32_MAX;
    browser_reveal_selected();
}

static void auth_dialog_bounds(int32_t* x, int32_t* y,
                               int32_t* width, int32_t* height) {
    *width = desk_width() > 552 ? 520 : desk_width() - 32;
    *height = desk_height() > 332 ? 300 : desk_height() - 32;
    *x = (desk.left + desk.right - *width) / 2;
    *y = (desk.top + desk.bottom - *height) / 2;
}

static void draw_auth_screen(void) {
    copy_wallpaper(canvas);
    fill_rect(0, 0, (int32_t)display.width, (int32_t)display.height,
              0x660A1218u);
    int32_t x, y, width, height;
    auth_dialog_bounds(&x, &y, &width, &height);
    fill_rounded_rect(x, y, width, height, 12, 0xFF3A4249u);
    fill_rounded_rect(x + 2, y + 2, width - 4, height - 4, 10,
                      0xFFF3F5F6u);
    fill_rect(x + 24, y + 64, width - 48, 1, 0xFFD2D9DEu);
    fill_rounded_rect(x + 24, y + 19, 30, 30, 15, accent_color);
    wm_text(x + 32, y + 25, "M", 0xFFFFFFFFu, 0, 2);
    wm_text(x + 68, y + 22, "MOSdesk", 0xFF273640u, 0, 2);

    if (auth_state == AUTH_USERNAME) {
        wm_text(x + 28, y + 86,
                desktop_settings.onboarding_complete ? "Choose a username"
                                                     : "Welcome to MOSdesk",
                0xFF34434Cu, 0, 2);
        wm_text(x + 28, y + 116,
                "Pick a username: letters, numbers, - and _.",
                0xFF667680u, 0, 1);
        fill_rounded_rect(x + 28, y + 140, width - 56, 38, 6,
                          0xFFFFFFFFu);
        fill_rect(x + 28, y + 140, width - 56, 1, 0xFFBCC6CDu);
        fill_rect(x + 28, y + 177, width - 56, 1, 0xFFBCC6CDu);
        wm_text(x + 42, y + 153, auth_username, 0xFF34434Cu, 0, 1);
        int32_t caret_x = x + 42 +
            (int32_t)moswm_text_width(auth_username, 1u) + 1;
        fill_rect(caret_x, y + 150, 2, 18, accent_color);
        char where[96] = "Your files go in " MOSDESK_USERS_PATH "/";
        size_t used = strlen(where);
        size_t name_length = strlen(auth_username);
        if (used + name_length < sizeof(where)) {
            memcpy(where + used, auth_username, name_length + 1u);
            wm_text(x + 28, y + 192, where, 0xFF667680u, 0, 1);
        }
        wm_text(x + 28, y + height - 51, "Enter to continue",
                0xFF667680u, 0, 1);
    } else if (auth_state == AUTH_FIRST_CHOICE) {
        wm_text(x + 28, y + 86, "Welcome to MOSdesk", 0xFF34434Cu, 0, 2);
        wm_text(x + 28, y + 116, "Would you like password sign-in?",
                0xFF667680u, 0, 1);
        int32_t button_y = y + height - 58;
        int32_t button_width = (width - 84) / 2;
        int32_t first_button_x = x + 28;
        int32_t second_button_x = x + width - 28 - button_width;
        fill_rounded_rect(first_button_x, button_y, button_width, 36, 7,
                          accent_color);
        fill_rounded_rect(second_button_x, button_y, button_width, 36, 7,
                          0xFFDCE2E6u);
        wm_text(first_button_x + (button_width -
                (int32_t)moswm_text_width("Set password", 1u)) / 2,
                button_y + 11, "Set password",
                0xFFFFFFFFu, 0, 1);
        wm_text(second_button_x + (button_width -
                (int32_t)moswm_text_width("Auto login", 1u)) / 2,
                button_y + 11, "Auto login",
                0xFF34434Cu, 0, 1);
    } else {
        bool logging_in = auth_state == AUTH_LOGIN;
        wm_text(x + 28, y + 86,
                logging_in ? "Sign in to MOSdesk" : "Set a password",
                0xFF34434Cu, 0, 2);
        char prompt[96] = "Enter your password to continue.";
        if (logging_in && desktop_settings.username[0]) {
            strcpy(prompt, "Enter the password for ");
            size_t used = strlen(prompt);
            size_t name_length = strlen(desktop_settings.username);
            if (used + name_length + 2u <= sizeof(prompt)) {
                memcpy(prompt + used, desktop_settings.username, name_length);
                prompt[used + name_length] = '.';
                prompt[used + name_length + 1u] = '\0';
            }
        }
        wm_text(x + 28, y + 116,
                logging_in ? prompt
                           : "Use 4 to 63 characters, then press Enter.",
                0xFF667680u, 0, 1);
        fill_rounded_rect(x + 28, y + 140, width - 56, 38, 6,
                          0xFFFFFFFFu);
        fill_rect(x + 28, y + 140, width - 56, 1, 0xFFBCC6CDu);
        fill_rect(x + 28, y + 177, width - 56, 1, 0xFFBCC6CDu);
        char masked[AUTH_PASSWORD_MAX + 1u];
        uint32_t count = auth_password_length;
        if (count > AUTH_PASSWORD_MAX) count = AUTH_PASSWORD_MAX;
        for (uint32_t i = 0; i < count; i++) masked[i] = '*';
        masked[count] = '\0';
        wm_text(x + 42, y + 153, masked, 0xFF34434Cu, 0, 1);
        wm_text(x + 28, y + height - 51,
                "Enter to continue   Esc to go back",
                0xFF667680u, 0, 1);
    }
    if (auth_message[0])
        wm_text(x + 28, y + height - 78, auth_message,
                0xFFB43A32u, 0, 1);
}

static bool save_auth_preferences(bool password_enabled) {
    if (mosdesk_username_valid(auth_username))
        strcpy(desktop_settings.username, auth_username);
    desktop_settings.onboarding_complete = 1u;
    desktop_settings.login_enabled = password_enabled ? 1u : 0u;
    if (!password_enabled) {
        memset(desktop_settings.password_salt, 0,
               sizeof(desktop_settings.password_salt));
        memset(desktop_settings.password_hash, 0,
               sizeof(desktop_settings.password_hash));
    }
    if (!mosdesk_settings_save(&desktop_settings)) {
        strcpy(auth_message, "Could not save setup. Please try again.");
        return false;
    }
    auth_state = AUTH_NONE;
    auth_message[0] = '\0';
    auth_password_length = 0;
    memset(auth_password, 0, sizeof(auth_password));
    update_user_paths();
    return true;
}

/* Where to go once the password is out of the way: a desktop installed
 * before usernames existed asks for one first. */
static void finish_sign_in(void) {
    auth_message[0] = '\0';
    auth_password_length = 0;
    memset(auth_password, 0, sizeof(auth_password));
    auth_state = desktop_settings.username[0] ? AUTH_NONE : AUTH_USERNAME;
}

static void submit_auth_username(void) {
    if (!auth_username_length) {
        strcpy(auth_message, "Type a username first.");
        return;
    }
    if (!mosdesk_username_valid(auth_username)) {
        strcpy(auth_message, "Use only letters, numbers, - and _.");
        return;
    }
    if (!mosdesk_user_prepare(auth_username)) {
        strcpy(auth_message, "Could not create the user folders.");
        return;
    }
    auth_message[0] = '\0';
    if (!desktop_settings.onboarding_complete) {
        /* First run: the password question comes next, and saves both. */
        auth_state = AUTH_FIRST_CHOICE;
        return;
    }
    mosdesk_settings_t updated = desktop_settings;
    strcpy(updated.username, auth_username);
    if (!mosdesk_settings_save(&updated)) {
        strcpy(auth_message, "Could not save the username.");
        return;
    }
    desktop_settings = updated;
    auth_state = AUTH_NONE;
    update_user_paths();
}

static void submit_auth_password(void) {
    if (auth_state == AUTH_FIRST_PASSWORD) {
        if (auth_password_length < 4u) {
            strcpy(auth_message, "Use at least 4 characters.");
            return;
        }
        if (mos_syscall3(SYS_RANDOM,
                (uint64_t)(uintptr_t)desktop_settings.password_salt,
                sizeof(desktop_settings.password_salt), 0) !=
            sizeof(desktop_settings.password_salt)) {
            strcpy(auth_message, "Could not create a password salt.");
            return;
        }
        if (!mosdesk_password_hash(desktop_settings.password_salt,
                auth_password, desktop_settings.password_hash)) {
            strcpy(auth_message, "Could not set this password.");
            return;
        }
        save_auth_preferences(true);
    } else if (auth_state == AUTH_LOGIN) {
        uint8_t actual[MOSDESK_PASSWORD_HASH_SIZE];
        if (mosdesk_password_hash(desktop_settings.password_salt,
                auth_password, actual)) {
            uint8_t difference = 0;
            for (uint32_t i = 0; i < sizeof(actual); i++)
                difference |= actual[i] ^ desktop_settings.password_hash[i];
            memset(actual, 0, sizeof(actual));
            if (difference == 0) {
                finish_sign_in();
                return;
            }
        }
        strcpy(auth_message, "Password did not match.");
        memset(auth_password, 0, sizeof(auth_password));
        auth_password_length = 0;
    }
}

static void handle_auth_username_key(const syscall_input_event_t* input) {
    if (input->key == 40u) {
        submit_auth_username();
        return;
    }
    if (input->key == 42u) {
        if (auth_username_length) {
            auth_username[--auth_username_length] = '\0';
            auth_message[0] = '\0';
        }
        return;
    }
    char character = (char)mos_syscall3(SYS_USB,
        SYS_USB_KEY_TO_ASCII, input->key,
        mosdesk_usb_modifiers(input->mods));
    bool allowed = (character >= 'a' && character <= 'z') ||
                   (character >= 'A' && character <= 'Z') ||
                   (character >= '0' && character <= '9') ||
                   character == '-' || character == '_';
    if (!allowed) {
        if (character >= 32 && character <= 126)
            strcpy(auth_message, "Use only letters, numbers, - and _.");
        return;
    }
    if (auth_username_length >= MOSDESK_USERNAME_SIZE - 1u) return;
    auth_username[auth_username_length++] = character;
    auth_username[auth_username_length] = '\0';
    auth_message[0] = '\0';
}

static void handle_auth_key(const syscall_input_event_t* input) {
    if (input->type != SYSCALL_INPUT_KEY_DOWN) return;
    if (auth_state == AUTH_USERNAME) {
        handle_auth_username_key(input);
        return;
    }
    if (input->key == 40u) {
        if (auth_state != AUTH_FIRST_CHOICE) submit_auth_password();
        return;
    }
    if (input->key == 41u) {
        if (auth_state == AUTH_FIRST_CHOICE) {
            auth_state = AUTH_USERNAME;     /* back to the username */
            auth_message[0] = '\0';
        } else if (auth_state == AUTH_FIRST_PASSWORD) {
            auth_state = AUTH_FIRST_CHOICE;
            auth_message[0] = '\0';
            auth_password_length = 0;
            memset(auth_password, 0, sizeof(auth_password));
        }
        return;
    }
    if (input->key == 42u) {
        if (auth_password_length) {
            auth_password[--auth_password_length] = '\0';
            auth_message[0] = '\0';
        }
        return;
    }
    char character = (char)mos_syscall3(SYS_USB,
        SYS_USB_KEY_TO_ASCII, input->key,
        mosdesk_usb_modifiers(input->mods));
    if (character >= 32 && character <= 126 &&
        auth_password_length < AUTH_PASSWORD_MAX) {
        auth_password[auth_password_length++] = character;
        auth_password[auth_password_length] = '\0';
        auth_message[0] = '\0';
    }
}

static void handle_auth_click(void) {
    int32_t x, y, width, height;
    auth_dialog_bounds(&x, &y, &width, &height);
    if (auth_state == AUTH_FIRST_CHOICE) {
        int32_t button_y = y + height - 58;
        int32_t button_width = (width - 84) / 2;
        if (cursor_y < button_y || cursor_y >= button_y + 36) return;
        if (cursor_x >= x + 28 && cursor_x < x + 28 + button_width) {
            auth_state = AUTH_FIRST_PASSWORD;
            auth_password_length = 0;
            memset(auth_password, 0, sizeof(auth_password));
            auth_message[0] = '\0';
        } else if (cursor_x >= x + width - 28 - button_width &&
                   cursor_x < x + width - 28) {
            save_auth_preferences(false);
        }
    } else if (auth_state == AUTH_LOGIN) {
        submit_auth_password();
    }
}

/* ---------------------------------------------------------- debug overlay */

static uint64_t read_tsc(void) {
    uint32_t low, high;
    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    return ((uint64_t)high << 32) | low;
}

/* Charges the time since the previous lap to `stage`. */
static void debug_lap(profile_stage_t stage) {
    if (!debug_fps && !debug_profiler) return;
    uint64_t now = read_tsc();
    uint64_t spent = now - debug_lap_ticks;
    debug_lap_ticks = now;
    debug_stage_ticks[stage] += spent;
    if (spent > debug_stage_peak[stage]) debug_stage_peak[stage] = spent;
}

static void debug_restart_window(uint64_t now_ms) {
    debug_window_start_ms = now_ms;
    debug_window_start_ticks = debug_lap_ticks;
    memset(debug_stage_ticks, 0, sizeof(debug_stage_ticks));
    memset(debug_stage_peak, 0, sizeof(debug_stage_peak));
    debug_frames = 0;
    debug_pointer_draws = 0;
    debug_mouse_events = 0;
    debug_repaints = 0;
    debug_partial_repaints = 0;
}

/* Called once per trip round the main loop; publishes a report every second.
 * The stopwatch counts CPU timestamp ticks and is scaled against the kernel's
 * millisecond clock over the same second. */
static void debug_frame_end(void) {
    if (!debug_fps && !debug_profiler) {
        if (debug_window_open) {
            debug_window_open = false;
            debug_report.valid = false;
        }
        return;
    }
    uint64_t now_ms = mos_syscall1(SYS_UPTIME, 0);
    if (!debug_window_open) {
        /* The laps of the frame that switched the overlay on are partial. */
        debug_window_open = true;
        debug_restart_window(now_ms);
        return;
    }
    debug_frames++;
    uint64_t elapsed_ms = now_ms - debug_window_start_ms;
    if (elapsed_ms < 1000u) return;

    uint64_t ticks_per_us = (debug_lap_ticks - debug_window_start_ticks) /
                            (elapsed_ms * 1000u);
    if (!ticks_per_us) ticks_per_us = 1u;
    debug_report.valid = true;
    debug_report.fps_tenths =
        (uint32_t)((uint64_t)debug_frames * 10000u / elapsed_ms);
    debug_report.frame_us = (uint32_t)(elapsed_ms * 1000u / debug_frames);
    debug_report.pointer_per_second =
        (uint32_t)(((uint64_t)debug_pointer_draws * 1000u + elapsed_ms / 2u) /
                   elapsed_ms);
    debug_report.mouse_per_second =
        (uint32_t)(((uint64_t)debug_mouse_events * 1000u + elapsed_ms / 2u) /
                   elapsed_ms);
    debug_report.repaints_per_second =
        (uint32_t)(((uint64_t)debug_repaints * 1000u + elapsed_ms / 2u) /
                   elapsed_ms);
    debug_report.partial_per_second =
        (uint32_t)(((uint64_t)debug_partial_repaints * 1000u +
                    elapsed_ms / 2u) / elapsed_ms);
    for (uint32_t i = 0; i < PROFILE_STAGES; i++) {
        debug_report.average_us[i] =
            (uint32_t)(debug_stage_ticks[i] / debug_frames / ticks_per_us);
        debug_report.peak_us[i] =
            (uint32_t)(debug_stage_peak[i] / ticks_per_us);
    }
    debug_generation++;
    debug_restart_window(now_ms);
}

static char* append_text(char* output, const char* text) {
    while (*text) *output++ = *text++;
    *output = '\0';
    return output;
}

static char* append_number(char* output, uint32_t value) {
    char digits[12];
    uint32_t length = 0;
    do {
        digits[length++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (length) *output++ = digits[--length];
    *output = '\0';
    return output;
}

/* Microseconds as milliseconds with two decimals: 16670 -> "16.67". */
static char* append_ms(char* output, uint32_t microseconds) {
    uint32_t hundredths = (microseconds + 5u) / 10u;
    output = append_number(output, hundredths / 100u);
    *output++ = '.';
    *output++ = (char)('0' + hundredths / 10u % 10u);
    *output++ = (char)('0' + hundredths % 10u);
    *output = '\0';
    return output;
}

/* Overlay text is drawn in the fixed-width bitmap font: digits line up in
 * columns, and figures that change every second do not churn the outline
 * font's glyph cache (which made the overlay itself the slowest thing it
 * measured). */
static void debug_text(int32_t x, int32_t y, const char* text,
                       uint32_t color) {
    rect_t bounds = draw_bounds();
    moswm_draw_text_bitmap(
        canvas + (size_t)bounds.top * display.width + bounds.left,
        (uint32_t)(bounds.right - bounds.left),
        (uint32_t)(bounds.bottom - bounds.top), display.width,
        x - bounds.left, y - bounds.top, text, color, 0, 1);
}

static void debug_text_right(int32_t right, int32_t y, const char* text,
                             uint32_t color) {
    debug_text(right - (int32_t)strlen(text) * 9 + 1, y, text, color);
}

#define DEBUG_ROW_HEIGHT 15

/* Where the overlay is drawn; an empty rectangle while it is switched off. */
static rect_t debug_overlay_rect(void) {
    if (!debug_fps && !debug_profiler) return (rect_t){0};
    uint32_t rows = 1u;
    if (debug_report.valid)
        rows = (debug_fps ? 5u : 0u) +
               (debug_profiler ? PROFILE_STAGES + 1u : 0u);
    int32_t height = (int32_t)rows * DEBUG_ROW_HEIGHT + 15 +
        (debug_report.valid && debug_fps && debug_profiler ? 9 : 0);
    int32_t right = desk.right - 8, top = desk.top + 8;
    return (rect_t){right - 304, top, right, top + height};
}

static void draw_debug_overlay(void) {
    if (!debug_fps && !debug_profiler) return;
    static const char* const stage_names[PROFILE_STAGES] = {
        "Settings poll", "Files window", "Window surfaces", "Input",
        "Cursor + hover", "Desktop layer", "Window draw", "Panel + menus",
        "Present", "Sleep"
    };
    const debug_report_t* report = &debug_report;
    const int32_t row = DEBUG_ROW_HEIGHT;
    rect_t panel = debug_overlay_rect();
    int32_t x = panel.left;
    int32_t y = panel.top;
    int32_t width = panel.right - panel.left;
    int32_t height = panel.bottom - panel.top;
    int32_t right = x + width - 12;
    int32_t peak_right = right;
    int32_t average_right = right - 68;
    fill_rounded_rect(x, y, width, height, 6, 0xD910161Bu);
    y += 10;
    if (!report->valid) {
        debug_text(x + 12, y, "Measuring...", 0xFFB7C4CEu);
        return;
    }
    char line[48];
    if (debug_fps) {
        char* end = append_number(line, report->fps_tenths / 10u);
        *end++ = '.';
        *end++ = (char)('0' + report->fps_tenths % 10u);
        append_text(end, " fps");
        /* Green at a full 60 Hz loop, amber when it sags, red when it crawls. */
        debug_text(x + 12, y, line,
                   report->fps_tenths >= 450u ? 0xFF7FE0A0u
                       : report->fps_tenths >= 200u ? 0xFFFFD36Bu
                                                    : 0xFFFF8A80u);
        append_text(append_ms(line, report->frame_us), " ms/frame");
        debug_text_right(right, y, line, 0xFFE8EEF2u);
        y += row;
        static const char* const rate_names[4] = {
            "Pointer redraws", "Mouse events", "Partial repaints",
            "Full repaints"};
        const uint32_t rates[4] = {report->pointer_per_second,
                                   report->mouse_per_second,
                                   report->partial_per_second,
                                   report->repaints_per_second};
        for (uint32_t i = 0; i < 4u; i++) {
            debug_text(x + 12, y, rate_names[i], 0xFFB7C4CEu);
            append_text(append_number(line, rates[i]), " /s");
            debug_text_right(right, y, line, 0xFFE8EEF2u);
            y += row;
        }
    }
    if (debug_profiler) {
        if (debug_fps) {
            fill_rect(x + 12, y + 1, width - 24, 1, 0x40FFFFFFu);
            y += 9;
        }
        debug_text(x + 12, y, "Stage, ms/frame", 0xFF8EC5FFu);
        debug_text_right(average_right, y, "avg", 0xFF8EC5FFu);
        debug_text_right(peak_right, y, "peak", 0xFF8EC5FFu);
        y += row;
        for (uint32_t i = 0; i < PROFILE_STAGES; i++) {
            /* Sleep is the idle part of a frame; everything else is work,
             * flagged once it alone would break a 60 Hz frame. */
            bool slow = i != PROFILE_SLEEP && report->average_us[i] >= 8000u;
            debug_text(x + 12, y, stage_names[i],
                       slow ? 0xFFFF8A80u : 0xFFB7C4CEu);
            append_ms(line, report->average_us[i]);
            debug_text_right(average_right, y, line,
                             slow ? 0xFFFF8A80u : 0xFFE8EEF2u);
            append_ms(line, report->peak_us[i]);
            debug_text_right(peak_right, y, line, 0xFF94A5B1u);
            y += row;
        }
    }
}

/* Everything the scene shows, folded into one number: when it is unchanged
 * from the last frame there is nothing to repaint but the pointer. Left out
 * is whatever render() tracks separately so that it can repaint just the
 * area concerned: where each window is and what it shows, and the regions
 * in scene_regions() (panel, menus, debug overlay). */
static uint64_t compute_scene_signature(const syscall_window_info_t* windows,
                                        uint64_t count) {
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, auth_state);
    hash = hash_u64(hash, accent_color);
    hash = hash_u64(hash, ui_style);
    hash = hash_u64(hash, window_background);
    hash = hash_u64(hash, glass_generation);
    hash = hash_text(hash, status_message);
    if (auth_state != AUTH_NONE) {
        hash = hash_u64(hash, wallpaper_generation);
        hash = hash_u64(hash, auth_password_length);
        hash = hash_text(hash, auth_username);
        return hash_text(hash, auth_message);
    }
    hash = hash_u64(hash, desktop_signature());
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t layout = windows[i];
        layout.x = 0;
        layout.y = 0;
        layout.width = 0;
        layout.height = 0;
        layout.frame_version = 0;
        hash = hash_bytes(hash, &layout, sizeof(layout));
        cached_window_t* entry = cache_for(windows[i].id);
        if (entry && entry->has_icon) hash = hash_u64(hash, entry->icon_sum);
    }
    hash = hash_u64(hash, focused_id);
    hash = hash_u64(hash, ((uint64_t)caption_hover_window << 8) |
                          caption_hover_button);
    hash = hash_u64(hash, dialog_kind);
    if (dialog_kind != DIALOG_NONE) {
        hash = hash_text(hash, dialog_path);
        hash = hash_text(hash, dialog_text);
        hash = hash_text(hash, dialog_error);
    }
    if (dialog_kind == DIALOG_PICK_FOLDER) {
        hash = hash_u64(hash, ((uint64_t)picker_generation << 32) |
                              picker_scroll);
        hash = hash_u64(hash, ((uint64_t)picker_hover << 32) |
                              (picker_tool_hover << 4) | picker_button_hover);
    }
    return hash;
}

#include "wm_switcher.h"

static bool window_shown(const syscall_window_info_t* info) {
    return (info->flags & SYSCALL_WINDOW_VISIBLE) &&
           !(info->flags & SYSCALL_WINDOW_MINIMIZED);
}

static void draw_window_maybe_animated(const syscall_window_info_t* info,
                                       cached_window_t* entry);
static void draw_ghosts(void);

static const syscall_window_info_t* fullscreen_front(
        const syscall_window_info_t* windows, uint64_t count) {
    if (auth_state != AUTH_NONE || menu_open || dialog_kind != DIALOG_NONE ||
        start_menu_open || sound_menu_open || net_menu_open || !focused_id)
        return NULL;
    const syscall_window_info_t* front = NULL;
    bool elsewhere = false;
    for (uint64_t i = 0; i < count; i++) {
        const syscall_window_info_t* info = &windows[i];
        if (!window_shown(info)) continue;
        rect_t area = {info->x, info->y, frame_right(info),
                       frame_bottom(info)};
        bool here = rect_overlaps(&area, &desk);
        if (info->id == focused_id) {
            if (here) return borderless(info) ? info : NULL;
            elsewhere = true;
        } else if (here) {
            front = info;
        }
    }
    return elsewhere && front && borderless(front) ? front : NULL;
}

/* True when a click belongs to a full-screen window alone. */
static bool fullscreen_click(const syscall_window_info_t* windows,
                             uint64_t count) {
    return fullscreen_front(windows, count) &&
           rect_has(&desk, cursor_x, cursor_y);
}

/* Paints the scene into the canvas, within the current clip. */
static void draw_scene(const syscall_window_info_t* windows, uint64_t count) {
    if (auth_state != AUTH_NONE) {
        draw_auth_screen();
    } else {
        compose_desktop();
        debug_lap(PROFILE_DESKTOP);
        for (uint32_t focus_pass = 0; focus_pass < 2; focus_pass++) {
            for (uint64_t i = 0; i < count; i++) {
                const syscall_window_info_t* info = &windows[i];
                bool focused = info->id == focused_id;
                if ((focus_pass == 0 && focused) ||
                    (focus_pass == 1 && !focused))
                    continue;
                if (!window_shown(info)) continue;
                cached_window_t* entry = cache_for(info->id);
                if (entry) draw_window_maybe_animated(info, entry);
            }
        }
        draw_ghosts();
        debug_lap(PROFILE_WINDOW_DRAW);
        if (!fullscreen_front(windows, count)) {
            draw_taskbar(windows, count);
            draw_taskbar_tip(windows, count);
        }
        popup_layer_begin(POPUP_CONTEXT);
        draw_context_menu();
        popup_layer_end(POPUP_CONTEXT);
        draw_switcher(windows, count);
        draw_dialog();
    }
    draw_debug_overlay();
    debug_lap(PROFILE_PANEL);
}

/* Damage: the parts of the screen whose contents changed since the last
 * frame. A handful of rectangles; anything more is a full repaint. */
static rect_t damage[DAMAGE_MAX_RECTS];
static uint32_t damage_count;
static bool damage_everything;

/* Parts of the scene that change on their own (hovering, the clock, a menu
 * opening): each has a signature for what it shows and the area it covers,
 * and a change repaints that area as it was and as it is now. */
typedef enum {
    REGION_PANEL,
    REGION_START_MENU,
    REGION_SOUND_MENU,
    REGION_NET_MENU,
    REGION_CONTEXT_MENU,
    REGION_OVERLAY,
    REGION_TIP,
    REGION_SWITCHER,
    REGION_COUNT
} scene_region_t;

typedef struct {
    uint64_t signature;
    rect_t area;
} region_state_t;

static region_state_t regions_drawn[REGION_COUNT];

static void damage_add(rect_t area) {
    if (area.left < 0) area.left = 0;
    if (area.top < 0) area.top = 0;
    if (area.right > (int32_t)display.width)
        area.right = (int32_t)display.width;
    if (area.bottom > (int32_t)display.height)
        area.bottom = (int32_t)display.height;
    if (area.left >= area.right || area.top >= area.bottom) return;
    for (uint32_t i = 0; i < damage_count; i++) {
        rect_t* other = &damage[i];
        if (area.left >= other->right || area.right <= other->left ||
            area.top >= other->bottom || area.bottom <= other->top)
            continue;
        if (area.left < other->left) other->left = area.left;
        if (area.top < other->top) other->top = area.top;
        if (area.right > other->right) other->right = area.right;
        if (area.bottom > other->bottom) other->bottom = area.bottom;
        return;
    }
    if (damage_count == DAMAGE_MAX_RECTS) {
        damage_everything = true;
        return;
    }
    damage[damage_count++] = area;
}

/* Merges damage rectangles until none overlap, so an animation's area is
 * always drawn in a single pass (its effects read the whole of it). */
static void damage_merge_overlaps(void) {
    bool merged = true;
    while (merged) {
        merged = false;
        for (uint32_t i = 0; i < damage_count && !merged; i++) {
            for (uint32_t j = i + 1u; j < damage_count; j++) {
                rect_t* a = &damage[i];
                const rect_t* b = &damage[j];
                if (b->left >= a->right || b->right <= a->left ||
                    b->top >= a->bottom || b->bottom <= a->top)
                    continue;
                if (b->left < a->left) a->left = b->left;
                if (b->top < a->top) a->top = b->top;
                if (b->right > a->right) a->right = b->right;
                if (b->bottom > a->bottom) a->bottom = b->bottom;
                damage[j] = damage[--damage_count];
                merged = true;
                break;
            }
        }
    }
}

/* A window with its title bar, border and shadow. The Aero and Liquid
 * shadows reach two pixels further down than the others. */
static rect_t window_outer_rect(int32_t x, int32_t y, uint32_t width,
                                uint32_t height) {
    return (rect_t){
        x - WINDOW_SHADOW_MARGIN, y - WINDOW_SHADOW_MARGIN,
        x + (int32_t)width + 2 + WINDOW_SHADOW_MARGIN,
        y + (int32_t)height + (int32_t)TITLE_HEIGHT + 4 + WINDOW_SHADOW_MARGIN
    };
}

/* ------------------------------------------------------ window animations
 *
 * An animated window is drawn the normal way, between a copy of what was
 * under it and a copy of the result; the effect then mixes the two pixel by
 * pixel (moving, fading or replacing them). Because every effect works
 * from those two copies, it looks right with every window style, glass
 * included. While anything animates, its whole area is repainted each frame
 * and the damage rectangles are merged so that area is drawn in one pass.
 *
 * A window that closes or minimizes is gone from the window list at once,
 * so its last frame is kept as a "ghost" and animated from that. */
#define MAX_GHOSTS 6u
#define ANIM_DAMAGE_MAX 16u
#define MATRIX_COLUMN 10
#define MATRIX_ROW 14
#define MATRIX_TRAIL 120
#define KATANA_CUT 200          /* progress when the slash is complete */

typedef struct {
    bool active;
    cached_window_t window;     /* owns window.pixels */
    uint32_t kind;
    uint32_t effect;
    uint64_t start;
    uint32_t duration;
} ghost_t;

typedef struct {
    int32_t left, top, right, bottom, radius;
} anim_body_t;

typedef struct {
    rect_t area;                /* the part being drawn now */
    int32_t width;
    const uint32_t* under;
    const uint32_t* over;
    anim_body_t body;
    int32_t t;                  /* progress, 0..ANIM_ONE */
} anim_ctx_t;

typedef struct {
    bool open;
    uint64_t start;
} popup_anim_t;

static ghost_t ghosts[MAX_GHOSTS];
static uint32_t* anim_under;
static uint32_t* anim_over;
static int32_t* anim_columns;
static size_t anim_buffer_pixels;
static popup_anim_t popup_anims[POPUP_COUNT];
/* What animated last frame, repainted once more when it stops. */
static rect_t anim_damage[ANIM_DAMAGE_MAX];
static uint32_t anim_damage_count;
static rect_t anim_damage_previous[ANIM_DAMAGE_MAX];
static uint32_t anim_damage_previous_count;
static bool anim_damage_overflow;

static inline uint32_t anim_hash(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7FEB352Du;
    v ^= v >> 15;
    v *= 0x846CA68Bu;
    v ^= v >> 16;
    return v;
}

static uint32_t window_open_duration(uint32_t effect) {
    if (effect == MOSDESK_ANIM_OPEN_BLOCKS) return anim_duration(520u);
    if (effect == MOSDESK_ANIM_OPEN_MATRIX) return anim_duration(780u);
    return anim_duration(240u);
}

static uint32_t window_close_duration(uint32_t effect) {
    if (effect == MOSDESK_ANIM_CLOSE_KATANA) return anim_duration(720u);
    if (effect == MOSDESK_ANIM_CLOSE_MATRIX) return anim_duration(760u);
    return anim_duration(220u);
}

/* A window has just appeared. */
static void start_open_animation(cached_window_t* entry) {
    uint32_t effect = desktop_settings.anim_open;
    if (!entry || effect == MOSDESK_ANIM_NONE || auth_state != AUTH_NONE)
        return;
    entry->anim_kind = ANIM_KIND_OPEN;
    entry->anim_effect = effect;
    entry->anim_start = anim_now;
    entry->anim_duration = window_open_duration(effect);
}

static ghost_t* ghost_slot(void) {
    ghost_t* oldest = &ghosts[0];
    for (uint32_t i = 0; i < MAX_GHOSTS; i++) {
        if (!ghosts[i].active) return &ghosts[i];
        if (ghosts[i].start < oldest->start) oldest = &ghosts[i];
    }
    wm_free(oldest->window.pixels);
    memset(oldest, 0, sizeof(*oldest));
    return oldest;
}

static bool window_shown(const syscall_window_info_t* info);

/* A window has gone from the list. Takes over its pixels and returns true
 * when it is animated away; otherwise the caller frees them. */
static bool start_close_animation(cached_window_t* entry) {
    uint32_t effect = desktop_settings.anim_close;
    if (effect == MOSDESK_ANIM_NONE || auth_state != AUTH_NONE ||
        !ENTRY_PIXELS(entry) || !entry->last_info.id ||
        !window_shown(&entry->last_info) ||
        entry->width != entry->last_info.width ||
        entry->height != entry->last_info.height)
        return false;
    uint32_t* snapshot = NULL;
    if (entry->view) {
        /* The shared frames go away with the window: keep a copy. */
        size_t bytes = (size_t)entry->width * entry->height * sizeof(uint32_t);
        snapshot = wm_malloc(bytes);
        if (!snapshot) return false;
        memcpy(snapshot, entry->view, bytes);
    }
    ghost_t* ghost = ghost_slot();
    ghost->active = true;
    ghost->window = *entry;
    if (snapshot) {
        ghost->window.pixels = snapshot;
        ghost->window.view = NULL;
        ghost->window.map_base = NULL;
        ghost->window.map_len = 0;
    }
    ghost->kind = ANIM_KIND_CLOSE;
    ghost->effect = effect;
    ghost->start = anim_now;
    ghost->duration = window_close_duration(effect);
    return true;
}

/* The window shrinks into the panel; it keeps its own pixels. */
static void start_minimize_animation(const syscall_window_info_t* info,
                                     cached_window_t* entry) {
    if (!interface_animations() || auth_state != AUTH_NONE || !entry ||
        !ENTRY_PIXELS(entry) || !window_shown(info) ||
        entry->width != info->width || entry->height != info->height)
        return;
    size_t bytes = (size_t)entry->width * entry->height * sizeof(uint32_t);
    uint32_t* copy = wm_malloc(bytes);
    if (!copy) return;
    memcpy(copy, ENTRY_PIXELS(entry), bytes);
    ghost_t* ghost = ghost_slot();
    ghost->active = true;
    ghost->window = *entry;
    ghost->window.pixels = copy;
    ghost->window.view = NULL;           /* the ghost owns a copy, not the mapping */
    ghost->window.map_base = NULL;
    ghost->window.map_len = 0;
    ghost->window.last_info = *info;
    ghost->window.last_focused = info->id == focused_id;
    ghost->kind = ANIM_KIND_MINIMIZE;
    ghost->effect = 0;
    ghost->start = anim_now;
    ghost->duration = anim_duration(260u);
    entry->anim_kind = 0;
}

static void start_restore_animation(cached_window_t* entry) {
    if (!interface_animations() || auth_state != AUTH_NONE || !entry) return;
    entry->anim_kind = ANIM_KIND_RESTORE;
    entry->anim_effect = 0;
    entry->anim_start = anim_now;
    entry->anim_duration = anim_duration(260u);
}

/* The window's frame (title bar and border) with its corner radius: what
 * moves and fades. Shadows are left out and redrawn where needed. */
static anim_body_t window_body(const syscall_window_info_t* info) {
    int32_t x = (int32_t)info->x;
    int32_t y = (int32_t)info->y;
    int32_t right = x + (int32_t)info->width + 2;
    int32_t bottom = y + (int32_t)info->height + (int32_t)TITLE_HEIGHT + 2;
    if (ui_style == MOSDESK_UI_STYLE_AERO)
        return (anim_body_t){x - 4, y - 4, right + 4, bottom + 4, 8};
    if (liquid_style())
        return (anim_body_t){x - 2, y - 2, right + 2, bottom + 2, 14};
    return (anim_body_t){x, y, right, bottom, (int32_t)CORNER_RADIUS};
}

static inline bool body_contains(const anim_body_t* body, int32_t px,
                                 int32_t py) {
    if (px < body->left || py < body->top || px >= body->right ||
        py >= body->bottom)
        return false;
    int32_t r = body->radius;
    int32_t cx = px < body->left + r ? body->left + r
        : px >= body->right - r ? body->right - r - 1 : px;
    int32_t cy = py < body->top + r ? body->top + r
        : py >= body->bottom - r ? body->bottom - r - 1 : py;
    if (cx == px || cy == py) return true;
    int32_t dx = px - cx;
    int32_t dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

/* Everything an animation of this window can touch. */
static void minimize_target(int32_t left, int32_t right, int32_t* x,
                            int32_t* y);

static rect_t window_anim_area(const syscall_window_info_t* info,
                               uint32_t kind, uint32_t effect) {
    rect_t area = window_outer_rect((int32_t)info->x, (int32_t)info->y,
                                    info->width, info->height);
    area.bottom += 4;
    if (kind == ANIM_KIND_CLOSE && effect == MOSDESK_ANIM_CLOSE_KATANA) {
        area.left -= 60;
        area.right += 60;
        area.top -= 30;
        area.bottom += 260;
    } else if (kind == ANIM_KIND_MINIMIZE || kind == ANIM_KIND_RESTORE) {
        /* It shrinks to a tenth on its way (see draw_window_animated). */
        int32_t x, y;
        minimize_target(area.left, area.right, &x, &y);
        int32_t w = (area.right - area.left) / 20 + 8;
        int32_t h = (area.bottom - area.top) / 20 + 8;
        if (x - w < area.left) area.left = x - w;
        if (x + w > area.right) area.right = x + w;
        if (y - h < area.top) area.top = y - h;
        if (y + h > area.bottom) area.bottom = y + h;
    }
    return area;
}

static bool anim_buffers(size_t pixels) {
    if (pixels <= anim_buffer_pixels && anim_columns) return true;
    wm_free(anim_under);
    wm_free(anim_over);
    anim_under = wm_malloc(pixels * sizeof(uint32_t));
    anim_over = wm_malloc(pixels * sizeof(uint32_t));
    if (!anim_columns)
        anim_columns = wm_malloc((size_t)display.width * sizeof(int32_t));
    if (!anim_under || !anim_over || !anim_columns) {
        wm_free(anim_under);
        wm_free(anim_over);
        anim_under = anim_over = NULL;
        anim_buffer_pixels = 0;
        return false;
    }
    anim_buffer_pixels = pixels;
    return true;
}

static void anim_copy_out(uint32_t* target, rect_t area) {
    int32_t width = area.right - area.left;
    for (int32_t y = area.top; y < area.bottom; y++)
        copy_pixels(target + (size_t)(y - area.top) * (size_t)width,
                    canvas + (size_t)y * display.width + area.left,
                    (size_t)width);
}

/* `area` limited to the screen and to what may be drawn now. */
static bool anim_visible_area(rect_t* area) {
    rect_t bounds = draw_bounds();
    if (area->left < bounds.left) area->left = bounds.left;
    if (area->top < bounds.top) area->top = bounds.top;
    if (area->right > bounds.right) area->right = bounds.right;
    if (area->bottom > bounds.bottom) area->bottom = bounds.bottom;
    return area->left < area->right && area->top < area->bottom;
}

static inline uint32_t* ctx_target(const anim_ctx_t* c, int32_t px,
                                   int32_t py) {
    return canvas + (size_t)py * display.width + px;
}

static inline uint32_t ctx_under(const anim_ctx_t* c, int32_t px,
                                 int32_t py) {
    return c->under[(size_t)(py - c->area.top) * (size_t)c->width +
                    (size_t)(px - c->area.left)];
}

/* The drawn window at (qx, qy), if that point was drawn this pass. */
static inline bool ctx_over(const anim_ctx_t* c, int32_t qx, int32_t qy,
                            uint32_t* color) {
    if (qx < c->area.left || qy < c->area.top || qx >= c->area.right ||
        qy >= c->area.bottom)
        return false;
    *color = c->over[(size_t)(qy - c->area.top) * (size_t)c->width +
                     (size_t)(qx - c->area.left)];
    return true;
}

static inline uint32_t clamp255(int32_t value) {
    return value < 0 ? 0u : value > 255 ? 255u : (uint32_t)value;
}

/* The window scaled by `scale` (ANIM_ONE = full size) about its centre,
 * moved by (move_x, move_y) and faded to `alpha`, with a soft shadow. */
static void effect_transform(const anim_ctx_t* c, int32_t scale,
                             int32_t move_x, int32_t move_y,
                             uint32_t alpha) {
    if (scale < 16) scale = 16;
    int32_t cx = (c->body.left + c->body.right) / 2;
    int32_t cy = (c->body.top + c->body.bottom) / 2;
    for (int32_t px = c->area.left; px < c->area.right; px++)
        anim_columns[px - c->area.left] =
            cx + (int32_t)((int64_t)(px - cx - move_x) * ANIM_ONE / scale);
    const int32_t shadow = 12;
    for (int32_t py = c->area.top; py < c->area.bottom; py++) {
        int32_t qy = cy + (int32_t)((int64_t)(py - cy - move_y) * ANIM_ONE /
                                    scale);
        int32_t outside_y = qy < c->body.top ? c->body.top - qy
            : qy >= c->body.bottom ? qy - c->body.bottom + 1 : 0;
        for (int32_t px = c->area.left; px < c->area.right; px++) {
            int32_t qx = anim_columns[px - c->area.left];
            uint32_t under = ctx_under(c, px, py);
            uint32_t color;
            uint32_t* target = ctx_target(c, px, py);
            if (body_contains(&c->body, qx, qy) && ctx_over(c, qx, qy, &color)) {
                *target = mix_color(under, color, alpha);
                continue;
            }
            /* Shadow: darker the closer to the (scaled) frame. */
            int32_t outside_x = qx < c->body.left ? c->body.left - qx
                : qx >= c->body.right ? qx - c->body.right + 1 : 0;
            int32_t d = (outside_x > outside_y ? outside_x : outside_y) *
                        scale / ANIM_ONE;
            if (d >= shadow) {
                *target = under;
                continue;
            }
            uint32_t dark = (uint32_t)((shadow - d) * (shadow - d)) * 70u /
                            (uint32_t)(shadow * shadow);
            *target = mix_color(under, 0xFF000000u, dark * alpha / 255u);
        }
    }
}

/* Opening: the window builds up out of square blocks, in a sweep from the
 * top left, each block growing from its centre with an accent glow. */
static void effect_blocks(const anim_ctx_t* c) {
    const int32_t block = 28;
    int32_t width = c->body.right - c->body.left;
    int32_t height = c->body.bottom - c->body.top;
    int32_t columns = (width + block - 1) / block;
    int32_t rows = (height + block - 1) / block;
    uint32_t glow = mix_color(0xFF000000u | accent_color, 0xFFFFFFFFu, 110u);
    uint32_t edge_alpha = clamp255(ease_out(c->t) * 255 / ANIM_ONE);
    for (int32_t py = c->area.top; py < c->area.bottom; py++) {
        int32_t row = (py - c->body.top) / block;
        for (int32_t px = c->area.left; px < c->area.right; px++) {
            uint32_t under = ctx_under(c, px, py);
            uint32_t color;
            uint32_t* target = ctx_target(c, px, py);
            if (!ctx_over(c, px, py, &color)) continue;
            if (!body_contains(&c->body, px, py)) {
                *target = mix_color(under, color, edge_alpha);
                continue;
            }
            int32_t column = (px - c->body.left) / block;
            int32_t delay = (column + row) * 560 / (columns + rows) +
                (int32_t)(anim_hash((uint32_t)(column * 131 + row * 977)) %
                          160u);
            int32_t local = ease_out(anim_span(c->t, delay, delay + 300));
            int32_t half = local * (block / 2 + 1) / ANIM_ONE;
            int32_t lx = px - c->body.left - column * block - block / 2;
            int32_t ly = py - c->body.top - row * block - block / 2;
            if (lx < -half || lx >= half || ly < -half || ly >= half) {
                *target = under;
                continue;
            }
            color = mix_color(color, glow,
                              (uint32_t)((ANIM_ONE - local) * 200 / ANIM_ONE));
            *target = mix_color(under, color,
                                clamp255(90 + local * 165 / ANIM_ONE));
        }
    }
}

/* One "character" of the digital rain: a 5 x 5 pattern in a cell, which
 * flickers to a new one now and then. */
static inline bool matrix_glyph(int32_t column, int32_t row, int32_t lx,
                                int32_t ly) {
    if (lx < 2 || lx > 6 || ly < 2 || ly > 11) return false;
    uint32_t seed = (uint32_t)column * 0x9E3779B1u ^
                    (uint32_t)row * 0x85EBCA77u;
    uint32_t tick = (uint32_t)(anim_now / 110u) + anim_hash(seed) % 7u;
    uint32_t bits = anim_hash(seed ^ (tick / 3u) * 0xC2B2AE3Du);
    return (bits >> ((uint32_t)(lx - 2) + 5u * (uint32_t)((ly - 2) / 2))) & 1u;
}

/* The window in shades of green, as if made of the rain. */
static inline uint32_t matrix_tint(uint32_t color, uint32_t amount) {
    uint32_t r = (color >> 16) & 255u, g = (color >> 8) & 255u, b = color & 255u;
    uint32_t luma = (r * 54u + g * 183u + b * 19u) >> 8;
    uint32_t green = 0xFF000000u | ((luma / 6u) << 16) |
                     ((40u + luma * 215u / 255u) << 8) | (luma / 3u);
    return mix_color(color, green, amount);
}

/* Opening: columns of green characters run down the window, and the
 * window forms behind them. */
static void effect_matrix_in(const anim_ctx_t* c) {
    int32_t height = c->body.bottom - c->body.top;
    uint32_t edge_alpha = clamp255(ease_out(c->t) * 255 / ANIM_ONE);
    int32_t settle = ANIM_ONE - anim_span(c->t, 880, ANIM_ONE);
    for (int32_t px = c->area.left; px < c->area.right; px++) {
        int32_t column = (px - c->body.left) / MATRIX_COLUMN;
        uint32_t h = anim_hash((uint32_t)column * 2654435761u + 17u);
        int32_t delay = (int32_t)(h % 260u);
        int32_t run = 600 + (int32_t)((h >> 9) % 140u);
        anim_columns[px - c->area.left] =
            anim_span(c->t, delay, delay + run) * (height + MATRIX_TRAIL) /
            ANIM_ONE;
    }
    for (int32_t py = c->area.top; py < c->area.bottom; py++) {
        int32_t y = py - c->body.top;
        for (int32_t px = c->area.left; px < c->area.right; px++) {
            uint32_t under = ctx_under(c, px, py);
            uint32_t color;
            uint32_t* target = ctx_target(c, px, py);
            if (!ctx_over(c, px, py, &color)) continue;
            if (!body_contains(&c->body, px, py)) {
                *target = mix_color(under, color, edge_alpha);
                continue;
            }
            int32_t dist = anim_columns[px - c->area.left] - y;
            if (dist < 0) {
                *target = under;
                continue;
            }
            if (dist >= MATRIX_TRAIL) {
                uint32_t tint = (uint32_t)((ANIM_ONE -
                    anim_span(dist, MATRIX_TRAIL, MATRIX_TRAIL + 160)) *
                    150 / ANIM_ONE) * (uint32_t)settle / ANIM_ONE;
                *target = matrix_tint(color, tint);
                continue;
            }
            uint32_t k = (uint32_t)(dist * 255 / MATRIX_TRAIL);
            uint32_t base = mix_color(mix_color(under, 0xFF020A04u, 140u),
                                      matrix_tint(color, 230u), k);
            int32_t column = (px - c->body.left) / MATRIX_COLUMN;
            if (matrix_glyph(column, y / MATRIX_ROW,
                             (px - c->body.left) % MATRIX_COLUMN,
                             y % MATRIX_ROW)) {
                uint32_t glyph = dist < MATRIX_ROW ? 0xFFE0FFE8u
                                                   : 0xFF3CFF7Cu;
                base = mix_color(base, glyph, 255u - k * 3u / 4u);
            }
            *target = base;
        }
    }
}

/* Closing: the window turns green, then dissolves into rain that drains
 * down and away. */
static void effect_matrix_out(const anim_ctx_t* c) {
    int32_t height = c->body.bottom - c->body.top;
    uint32_t tint = (uint32_t)(anim_span(c->t, 0, 300) * 140 / ANIM_ONE);
    uint32_t edge_alpha = clamp255(255 - ease_in(c->t) * 255 / ANIM_ONE);
    for (int32_t px = c->area.left; px < c->area.right; px++) {
        int32_t column = (px - c->body.left) / MATRIX_COLUMN;
        uint32_t h = anim_hash((uint32_t)column * 2246822519u + 5u);
        int32_t delay = 120 + (int32_t)(h % 240u);
        int32_t run = 560 + (int32_t)((h >> 9) % 100u);
        anim_columns[px - c->area.left] =
            ease_in(anim_span(c->t, delay, delay + run)) *
            (height + MATRIX_TRAIL) / ANIM_ONE;
    }
    for (int32_t py = c->area.top; py < c->area.bottom; py++) {
        int32_t y = py - c->body.top;
        for (int32_t px = c->area.left; px < c->area.right; px++) {
            uint32_t under = ctx_under(c, px, py);
            uint32_t color;
            uint32_t* target = ctx_target(c, px, py);
            if (!ctx_over(c, px, py, &color)) continue;
            if (!body_contains(&c->body, px, py)) {
                *target = mix_color(under, color, edge_alpha);
                continue;
            }
            int32_t column = (px - c->body.left) / MATRIX_COLUMN;
            bool glyph = matrix_glyph(column, y / MATRIX_ROW,
                                      (px - c->body.left) % MATRIX_COLUMN,
                                      y % MATRIX_ROW);
            int32_t dist = anim_columns[px - c->area.left] - y;
            if (dist >= MATRIX_TRAIL) {
                *target = under;
                continue;
            }
            uint32_t window = matrix_tint(color, tint);
            if (dist < 0) {
                /* Not reached yet: green, with the characters showing. */
                if (glyph) window = mix_color(window, 0xFF3CFF7Cu, tint / 3u);
                *target = window;
                continue;
            }
            uint32_t k = (uint32_t)(dist * 255 / MATRIX_TRAIL);
            uint32_t base = mix_color(window, mix_color(under, 0xFF020A04u,
                                                        90u), 128u + k / 2u);
            base = mix_color(base, under, k);
            if (glyph) {
                uint32_t bright = dist < MATRIX_ROW ? 0xFFE0FFE8u
                                                    : 0xFF3CFF7Cu;
                base = mix_color(base, bright, 255u - k);
            }
            *target = base;
        }
    }
}

/* Closing: a sword stroke flashes across the window, which splits along it;
 * the halves slide apart, drop and fade. */
static void effect_katana(const anim_ctx_t* c) {
    /* The cut runs up to the right: u along it, n across it (x 1024). */
    const int32_t ux = 963, uy = -348, nx = 348, ny = 963;
    int32_t cx = (c->body.left + c->body.right) / 2;
    int32_t cy = (c->body.top + c->body.bottom) / 2;
    int32_t split = anim_span(c->t, KATANA_CUT, ANIM_ONE);
    int32_t slide = ease_out(split) * 34 / ANIM_ONE;
    int32_t gap = ease_out(split) * 7 / ANIM_ONE;
    int32_t fall = ease_in(split);
    /* Lower half: down along the cut; upper half: up along it. */
    int32_t lower_x = (-ux * slide + nx * gap) / 1024;
    int32_t lower_y = (-uy * slide + ny * gap) / 1024 + fall * 230 / ANIM_ONE;
    int32_t upper_x = (ux * slide - nx * gap) / 1024;
    int32_t upper_y = (uy * slide - ny * gap) / 1024 + fall * 150 / ANIM_ONE;
    uint32_t alpha = clamp255(255 - anim_span(c->t, 560, ANIM_ONE) * 255 /
                              ANIM_ONE);
    uint32_t shadow = clamp255(255 - split * 255 / ANIM_ONE * 3);
    uint32_t glint = clamp255(220 - anim_span(c->t, KATANA_CUT, 600) * 220 /
                              ANIM_ONE);
    /* The slash: grows across the window, then fades. */
    int32_t width = c->body.right - c->body.left;
    int32_t height = c->body.bottom - c->body.top;
    int32_t reach = (width * 963 + height * 348) / 2048 + 40;
    int32_t grow = ease_out(anim_span(c->t, 0, KATANA_CUT));
    int32_t tip = -reach + 2 * reach * grow / ANIM_ONE;
    uint32_t slash = clamp255(255 - anim_span(c->t, KATANA_CUT + 40,
                                              KATANA_CUT + 320) * 255 /
                                    ANIM_ONE);
    for (int32_t py = c->area.top; py < c->area.bottom; py++) {
        for (int32_t px = c->area.left; px < c->area.right; px++) {
            uint32_t under = ctx_under(c, px, py);
            uint32_t* target = ctx_target(c, px, py);
            uint32_t color = under;
            bool piece = false;
            int32_t qx = px - lower_x, qy = py - lower_y;
            int32_t side = (qx - cx) * nx + (qy - cy) * ny;
            if (side >= 0 && body_contains(&c->body, qx, qy) &&
                ctx_over(c, qx, qy, &color)) {
                piece = true;
            } else {
                qx = px - upper_x;
                qy = py - upper_y;
                side = (qx - cx) * nx + (qy - cy) * ny;
                if (side < 0 && body_contains(&c->body, qx, qy) &&
                    ctx_over(c, qx, qy, &color))
                    piece = true;
            }
            uint32_t out;
            if (piece) {
                /* The freshly cut edges catch the light. */
                int32_t edge = (side < 0 ? -side : side) / 1024;
                if (split && edge < 3)
                    color = mix_color(color, 0xFFFFFFFFu,
                                      glint * (uint32_t)(3 - edge) / 3u);
                out = mix_color(under, color, alpha);
            } else if (!body_contains(&c->body, px, py)) {
                uint32_t original;
                out = ctx_over(c, px, py, &original)
                    ? mix_color(under, original, shadow) : under;
            } else {
                out = under;
            }
            if (slash && grow) {
                int32_t along = ((px - cx) * ux + (py - cy) * uy) / 1024;
                int32_t across = (px - cx) * nx + (py - cy) * ny;
                if (across < 0) across = -across;
                if (along >= -reach && along <= tip) {
                    /* Thickest in the middle, tapering to the tips. */
                    int32_t body_width = 1024 + 2048 *
                        (reach - (along < 0 ? -along : along)) / reach;
                    int32_t glow_width = body_width + 6 * 1024;
                    if (across < body_width) {
                        out = mix_color(out, 0xFFFFFFFFu, slash);
                    } else if (across < glow_width) {
                        uint32_t fade = (uint32_t)((glow_width - across) *
                                                   200 / (6 * 1024));
                        out = mix_color(out, 0xFFBFE6FFu,
                                        fade * slash / 255u);
                    }
                }
            }
            *target = out;
        }
    }
}

/* The point a minimized window shrinks to, on the panel. */
static void minimize_target(int32_t left, int32_t right, int32_t* x,
                            int32_t* y) {
    *x = (left + right) / 2;
    if (*x < desk.left + 60) *x = desk.left + 60;
    if (*x > desk.right - 60) *x = desk.right - 60;
    *y = desk.bottom - (int32_t)TASKBAR_HEIGHT / 2;
}

/* Draws one window with its animation; `t` is its progress. */
static void draw_window_animated(const syscall_window_info_t* info,
                                 cached_window_t* entry, uint32_t kind,
                                 uint32_t effect, int32_t t, bool focused) {
    rect_t area = window_anim_area(info, kind, effect);
    if (!anim_visible_area(&area)) return;
    int32_t width = area.right - area.left;
    if (!anim_buffers((size_t)width * (size_t)(area.bottom - area.top))) {
        if (kind == ANIM_KIND_OPEN || kind == ANIM_KIND_RESTORE)
            composite_window(info, entry);
        return;
    }
    anim_copy_out(anim_under, area);
    uint32_t saved_focus = focused_id;
    focused_id = focused ? info->id : (focused_id == info->id ? 0u
                                                              : focused_id);
    composite_window(info, entry);
    focused_id = saved_focus;
    anim_copy_out(anim_over, area);
    anim_ctx_t c = {area, width, anim_under, anim_over, window_body(info), t};
    if (kind == ANIM_KIND_OPEN) {
        if (effect == MOSDESK_ANIM_OPEN_BLOCKS) effect_blocks(&c);
        else if (effect == MOSDESK_ANIM_OPEN_MATRIX) effect_matrix_in(&c);
        else {
            int32_t e = ease_out(t);
            effect_transform(&c, 942 + e * 82 / ANIM_ONE, 0,
                             (ANIM_ONE - e) * 10 / ANIM_ONE,
                             clamp255(e * 255 / ANIM_ONE));
        }
    } else if (kind == ANIM_KIND_CLOSE) {
        if (effect == MOSDESK_ANIM_CLOSE_KATANA) effect_katana(&c);
        else if (effect == MOSDESK_ANIM_CLOSE_MATRIX) effect_matrix_out(&c);
        else {
            int32_t e = ease_in(t);
            effect_transform(&c, ANIM_ONE - e * 82 / ANIM_ONE, 0,
                             e * 8 / ANIM_ONE,
                             clamp255(255 - ease_out(t) * 255 / ANIM_ONE));
        }
    } else {
        /* Minimize (t forwards) or restore (t backwards): to the panel. */
        int32_t e = kind == ANIM_KIND_MINIMIZE ? ease_in_out(t)
                                               : ANIM_ONE - ease_out(t);
        int32_t tx, ty;
        minimize_target(c.body.left, c.body.right, &tx, &ty);
        int32_t cx = (c.body.left + c.body.right) / 2;
        int32_t cy = (c.body.top + c.body.bottom) / 2;
        effect_transform(&c, ANIM_ONE - e * 900 / ANIM_ONE,
                         (tx - cx) * e / ANIM_ONE, (ty - cy) * e / ANIM_ONE,
                         clamp255(255 - anim_span(e, 500, ANIM_ONE) * 255 /
                                  ANIM_ONE));
    }
}

static bool window_animating(const cached_window_t* entry) {
    return entry && entry->anim_kind &&
           anim_now < entry->anim_start + entry->anim_duration;
}

/* Draws a window the normal way, or animated when it is opening. */
static void draw_window_maybe_animated(const syscall_window_info_t* info,
                                       cached_window_t* entry) {
    if (!window_animating(entry)) {
        composite_window(info, entry);
        return;
    }
    draw_window_animated(info, entry, entry->anim_kind, entry->anim_effect,
                         anim_progress(entry->anim_start,
                                       entry->anim_duration),
                         info->id == focused_id);
}

static void draw_ghosts(void) {
    for (uint32_t i = 0; i < MAX_GHOSTS; i++) {
        ghost_t* ghost = &ghosts[i];
        if (!ghost->active) continue;
        draw_window_animated(&ghost->window.last_info, &ghost->window,
                             ghost->kind, ghost->effect,
                             anim_progress(ghost->start, ghost->duration),
                             ghost->window.last_focused);
    }
}

/* ---------------------------------------------------------------- popups
 * The start, sound, network and context menus fade in while sliding into
 * place. Drawing a popup is wrapped in popup_layer_begin/_end. */
static uint32_t popup_duration(void) { return anim_duration(170u); }

static bool popup_is_open(uint32_t popup) {
    if (popup == POPUP_START) return start_menu_open;
    if (popup == POPUP_SOUND) return sound_menu_open;
    if (popup == POPUP_NET) return net_menu_open;
    return menu_open;
}

/* The popup itself (body) and everything its animation may touch. */
static bool popup_rects(uint32_t popup, rect_t* body, rect_t* area) {
    int32_t x, y, width, height;
    if (popup == POPUP_START) start_menu_bounds(&x, &y, &width, &height);
    else if (popup == POPUP_SOUND) sound_menu_bounds(&x, &y, &width, &height);
    else if (popup == POPUP_NET) net_menu_bounds(&x, &y, &width, &height);
    else {
        x = menu_x;
        y = menu_y;
        width = MENU_WIDTH;
        height = menu_height();
    }
    *body = (rect_t){x, y, x + width, y + height};
    *area = (rect_t){x - 6, y - 14, x + width + 6, y + height + 16};
    return width > 0 && height > 0;
}

static bool popup_animating(uint32_t popup) {
    return interface_animations() && popup_anims[popup].open &&
           popup_is_open(popup) &&
           anim_now < popup_anims[popup].start + popup_duration();
}

static bool popup_layer_active;
static rect_t popup_layer_area;

static void popup_layer_begin(uint32_t popup) {
    popup_layer_active = false;
    rect_t body, area;
    if (!popup_animating(popup) || !popup_rects(popup, &body, &area) ||
        !anim_visible_area(&area))
        return;
    size_t pixels = (size_t)(area.right - area.left) *
                    (size_t)(area.bottom - area.top);
    if (!anim_buffers(pixels)) return;
    anim_copy_out(anim_under, area);
    popup_layer_area = area;
    popup_layer_active = true;
}

static void popup_layer_end(uint32_t popup) {
    if (!popup_layer_active) return;
    popup_layer_active = false;
    rect_t body, unused;
    popup_rects(popup, &body, &unused);
    rect_t area = popup_layer_area;
    anim_copy_out(anim_over, area);
    anim_ctx_t c = {area, area.right - area.left, anim_under, anim_over,
                    {0}, 0};
    int32_t e = ease_out(anim_progress(popup_anims[popup].start,
                                       popup_duration()));
    uint32_t alpha = clamp255(e * 255 / ANIM_ONE);
    /* Menus on the panel rise into place; the context menu drops. */
    int32_t shift = (ANIM_ONE - e) * 12 / ANIM_ONE;
    if (popup == POPUP_CONTEXT) shift = -shift * 2 / 3;
    for (int32_t py = area.top; py < area.bottom; py++) {
        for (int32_t px = area.left; px < area.right; px++) {
            uint32_t under = ctx_under(&c, px, py);
            uint32_t color;
            int32_t qy = py - shift;
            bool inside = px >= body.left && px < body.right &&
                          qy >= body.top && qy < body.bottom;
            uint32_t out = under;
            if (inside && ctx_over(&c, px, qy, &color))
                out = mix_color(under, color, alpha);
            else if (!(px >= body.left && px < body.right &&
                       py >= body.top && py < body.bottom) &&
                     ctx_over(&c, px, py, &color))
                out = mix_color(under, color, alpha);
            *ctx_target(&c, px, py) = out;
        }
    }
}

/* -------------------------------------------------------- per frame work */
static void anim_damage_add(rect_t area) {
    if (anim_damage_count == ANIM_DAMAGE_MAX) {
        anim_damage_overflow = true;
        return;
    }
    anim_damage[anim_damage_count++] = area;
}

/* Called once a frame before the damage is worked out: advances hover
 * highlights, notices popups opening, retires finished animations, and
 * lists what has to be repainted for them. */
static void anim_frame(const syscall_window_info_t* windows, uint64_t count) {
    anim_now = mos_syscall1(SYS_UPTIME, 0);
    memcpy(anim_damage_previous, anim_damage, sizeof(anim_damage));
    anim_damage_previous_count = anim_damage_count;
    anim_damage_count = 0;
    anim_damage_overflow = false;

    uint64_t elapsed = anim_now - hover_tick_ms;
    if (!hover_tick_ms || elapsed > 200u) elapsed = 16u;
    hover_tick_ms = anim_now;
    for (uint32_t i = 0; i < HOVER_SLOTS; i++) {
        hover_slot_t* slot = &hover_slots[i];
        if (!slot->key) continue;
        slot->target = slot->seen;
        slot->seen = false;
        uint32_t before = slot->level;
        if (!interface_animations()) {
            slot->level = slot->target ? ANIM_ONE : 0u;
        } else if (slot->target) {
            uint32_t step = (uint32_t)(elapsed * ANIM_ONE / HOVER_FADE_IN_MS);
            slot->level = slot->level + step > ANIM_ONE ? ANIM_ONE
                                                        : slot->level + step;
        } else {
            uint32_t step = (uint32_t)(elapsed * ANIM_ONE /
                                       HOVER_FADE_OUT_MS);
            slot->level = slot->level > step ? slot->level - step : 0u;
        }
        if (slot->level != before) anim_damage_add(slot->area);
        if (!slot->target && !slot->level) slot->key = 0;
    }

    for (uint32_t i = 0; i < POPUP_COUNT; i++) {
        bool open = popup_is_open(i);
        if (open && !popup_anims[i].open) popup_anims[i].start = anim_now;
        popup_anims[i].open = open;
        rect_t body, area;
        if (popup_animating(i) && popup_rects(i, &body, &area))
            anim_damage_add(area);
    }

    if (auth_state != AUTH_NONE) return;
    for (uint64_t i = 0; i < count; i++) {
        cached_window_t* entry = cache_for(windows[i].id);
        if (!entry || !entry->anim_kind) continue;
        if (!window_animating(entry)) {
            entry->anim_kind = 0;
            continue;
        }
        if (window_shown(&windows[i]))
            anim_damage_add(window_anim_area(&windows[i], entry->anim_kind,
                                             entry->anim_effect));
    }
    for (uint32_t i = 0; i < MAX_GHOSTS; i++) {
        ghost_t* ghost = &ghosts[i];
        if (!ghost->active) continue;
        if (anim_now >= ghost->start + ghost->duration) {
            wm_free(ghost->window.pixels);
            memset(ghost, 0, sizeof(*ghost));
            continue;
        }
        anim_damage_add(window_anim_area(&ghost->window.last_info,
                                         ghost->kind, ghost->effect));
    }
}

/* Remembers each window as listed, for a later close animation. */
static void anim_remember_windows(const syscall_window_info_t* windows,
                                  uint64_t count) {
    for (uint64_t i = 0; i < count; i++) {
        cached_window_t* entry = cache_for(windows[i].id);
        if (!entry) continue;
        entry->last_info = windows[i];
        entry->last_focused = windows[i].id == focused_id;
    }
}

static void scene_regions(const syscall_window_info_t* windows,
                          uint64_t count, region_state_t* regions) {
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, ((uint64_t)start_menu_open << 32) | hover_taskbar);
    hash = hash_u64(hash, (uint64_t)(uint32_t)launcher_scroll);
    hash = hash_u64(hash, clock_valid);
    hash = hash_u64(hash, ((uint64_t)desktop_settings.clock_24h << 40) |
                          ((uint64_t)desktop_settings.date_format << 32) |
                          (uint32_t)desktop_settings.utc_offset_minutes);
    hash = hash_u64(hash, sound_signature());
    hash = hash_u64(hash, net_signature());
    regions[REGION_PANEL].signature =
        hash_bytes(hash, &clock_time, sizeof(clock_time));
    regions[REGION_SOUND_MENU].signature = sound_signature();
    regions[REGION_SOUND_MENU].area = (rect_t){0};
    if (sound_menu_open) {
        int32_t x, y, width, height;
        sound_menu_bounds(&x, &y, &width, &height);
        regions[REGION_SOUND_MENU].area =
            (rect_t){x - 5, y - 3, x + width + 5, y + height + 7};
    }
    regions[REGION_NET_MENU].signature = net_signature();
    regions[REGION_NET_MENU].area = (rect_t){0};
    if (net_menu_open) {
        int32_t x, y, width, height;
        net_menu_bounds(&x, &y, &width, &height);
        regions[REGION_NET_MENU].area =
            (rect_t){x - 5, y - 3, x + width + 5, y + height + 7};
    }
    regions[REGION_PANEL].area = (rect_t){
        desk.left, panel_top(), desk.right, desk.bottom};

    regions[REGION_START_MENU].signature =
        (((uint64_t)start_menu_open << 32) | hover_start_row) ^
        ((uint64_t)(uint32_t)launcher_scroll << 40) ^
        ((uint64_t)launcher_dragging << 31) ^
        hash_text(hash_u64(0xCBF29CE484222325ull, launcher_selected),
                  launcher_query);
    regions[REGION_START_MENU].area = (rect_t){0};
    if (start_menu_open) {
        int32_t x, y, width, height;
        start_menu_bounds(&x, &y, &width, &height);
        regions[REGION_START_MENU].area =
            (rect_t){x - 5, y - 3, x + width + 5, y + height + 7};
    }

    hash = 0xCBF29CE484222325ull;
    hash = hash_u64(hash, ((uint64_t)menu_open << 32) | menu_hover);
    regions[REGION_CONTEXT_MENU].area = (rect_t){0};
    if (menu_open) {
        hash = hash_u64(hash, ((uint64_t)(uint32_t)menu_x << 32) |
                              (uint32_t)menu_y);
        for (uint32_t i = 0; i < menu_item_count; i++) {
            hash = hash_u64(hash, ((uint64_t)menu_items[i].action << 1) |
                                  menu_items[i].enabled);
            hash = hash_text(hash, menu_items[i].label);
        }
        /* Wide enough for the Liquid Glass menu's shadow. */
        regions[REGION_CONTEXT_MENU].area = (rect_t){
            menu_x - 6, menu_y - 2, menu_x + MENU_WIDTH + 6,
            menu_y + menu_height() + 12};
    }
    regions[REGION_CONTEXT_MENU].signature = hash;

    regions[REGION_OVERLAY].signature =
        ((uint64_t)debug_fps << 33) | ((uint64_t)debug_profiler << 32) |
        debug_generation;
    regions[REGION_OVERLAY].area = debug_overlay_rect();

    regions[REGION_TIP].area = fullscreen_front(windows, count)
        ? (rect_t){0} : taskbar_tip(windows, count);
    regions[REGION_TIP].signature = hash_text(
        hash_bytes(0xCBF29CE484222325ull, &regions[REGION_TIP].area,
                   sizeof(rect_t)),
        regions[REGION_TIP].area.right ? taskbar_tip_text : "");
    regions[REGION_SWITCHER].signature = switcher_signature();
    regions[REGION_SWITCHER].area = switcher_area();
}

/* Works out what has to be repainted. With the layout unchanged that is
 * only the windows that moved or drew something new, the regions that
 * changed, and the desktop icons whose highlight did. */
static void collect_damage(const syscall_window_info_t* windows,
                           uint64_t count, bool layout_changed,
                           const region_state_t* regions,
                           const rect_t* desktop_changed,
                           uint32_t desktop_changed_count) {
    damage_count = 0;
    damage_everything = layout_changed || !scene_valid;
    if (damage_everything) return;
    for (uint32_t i = 0; i < desktop_changed_count; i++)
        damage_add(desktop_changed[i]);
    for (uint32_t i = 0; i < REGION_COUNT; i++) {
        if (regions[i].signature == regions_drawn[i].signature) continue;
        damage_add(regions_drawn[i].area);
        damage_add(regions[i].area);
    }
    for (uint64_t i = 0; i < count; i++) {
        const syscall_window_info_t* info = &windows[i];
        cached_window_t* entry = cache_for(info->id);
        if (!entry || !window_shown(info)) continue;
        if (entry->drawn_x != (int32_t)info->x ||
            entry->drawn_y != (int32_t)info->y ||
            entry->drawn_width != info->width ||
            entry->drawn_height != info->height) {
            damage_add(window_outer_rect(entry->drawn_x, entry->drawn_y,
                                         entry->drawn_width,
                                         entry->drawn_height));
            damage_add(window_outer_rect((int32_t)info->x, (int32_t)info->y,
                                         info->width, info->height));
        } else if (entry->drawn_version != entry->frame_version) {
            int32_t left = content_left(info);
            int32_t top = content_top(info);
            if (entry->drawn_shown && entry->damage_w &&
                entry->damage_x + entry->damage_w <= info->width &&
                entry->damage_y + entry->damage_h <= info->height) {
                /* Only what the program said it changed. */
                damage_add((rect_t){left + (int32_t)entry->damage_x,
                                    top + (int32_t)entry->damage_y,
                                    left + (int32_t)(entry->damage_x + entry->damage_w),
                                    top + (int32_t)(entry->damage_y + entry->damage_h)});
            } else {
                damage_add((rect_t){left, top, left + (int32_t)info->width,
                                    top + (int32_t)info->height});
            }
        }
    }
    /* Animations repaint their whole area, now and once after they end. */
    for (uint32_t i = 0; i < anim_damage_count; i++)
        damage_add(anim_damage[i]);
    for (uint32_t i = 0; i < anim_damage_previous_count; i++)
        damage_add(anim_damage_previous[i]);
    if (anim_damage_overflow) damage_everything = true;
    damage_merge_overlaps();
    /* The sign-in screen, and a desktop drawn without its layer, are only
     * ever painted whole. */
    if (damage_count && (!desktop_layer || auth_state != AUTH_NONE))
        damage_everything = true;
}

static bool window_hides_cursor(const syscall_window_info_t* windows,
                                uint64_t count) {
    if (auth_state != AUTH_NONE || menu_open || dialog_kind != DIALOG_NONE ||
        start_menu_open || sound_menu_open || net_menu_open || dragging_id ||
        !focused_id)
        return false;
    for (uint64_t i = 0; i < count; i++) {
        const syscall_window_info_t* info = &windows[i];
        if (info->id != focused_id) continue;
        if (!(info->flags & SYSCALL_WINDOW_HIDE_CURSOR) || !window_shown(info))
            return false;
        int32_t x = cursor_x - content_left(info);
        int32_t y = cursor_y - content_top(info);
        if (x < 0 || y < 0 || x >= (int32_t)info->width ||
            y >= (int32_t)info->height)
            return false;
        /* The taskbar is above every window but a full-screen one. */
        return borderless(info) || !on_panel(cursor_x, cursor_y);
    }
    return false;
}

static void render(const syscall_window_info_t* windows, uint64_t count) {
    anim_frame(windows, count);
    anim_remember_windows(windows, count);
    ensure_wallpaper();
    ensure_glass();
    rect_t desktop_changed[2];
    uint32_t desktop_changed_count = update_desktop_layer(desktop_changed);
    region_state_t regions[REGION_COUNT];
    scene_regions(windows, count, regions);
    uint64_t signature = compute_scene_signature(windows, count);
    collect_damage(windows, count, signature != scene_signature, regions,
                   desktop_changed, desktop_changed_count);
    bool repaint = damage_everything || damage_count;
    if (damage_everything) {
        draw_scene(windows, count);
    } else {
        for (uint32_t i = 0; i < damage_count; i++) {
            clip = damage[i];
            draw_scene(windows, count);
        }
        clip = (rect_t){0};
    }
    if (repaint) {
        for (uint64_t i = 0; i < count; i++) {
            cached_window_t* entry = cache_for(windows[i].id);
            if (!entry) continue;
            entry->drawn_x = (int32_t)windows[i].x;
            entry->drawn_y = (int32_t)windows[i].y;
            entry->drawn_width = windows[i].width;
            entry->drawn_height = windows[i].height;
            entry->drawn_version = entry->frame_version;
            entry->drawn_shown = window_shown(&windows[i]);
            entry->damage_w = entry->damage_h = 0;
        }
        memcpy(regions_drawn, regions, sizeof(regions_drawn));
        scene_signature = signature;
        scene_valid = true;
    }
    debug_lap(PROFILE_PANEL);
    cursor_hidden = window_hides_cursor(windows, count);
    present_frame(damage_everything, damage, damage_everything ? 0u
                                                               : damage_count);
    debug_lap(PROFILE_PRESENT);
}

static syscall_window_info_t* window_at(syscall_window_info_t* windows,
                                        uint64_t count, int32_t px,
                                        int32_t py) {
    for (uint32_t focus_pass = 0; focus_pass < 2; focus_pass++) {
        for (uint64_t i = count; i > 0; i--) {
            syscall_window_info_t* info = &windows[i - 1u];
            if (!(info->flags & SYSCALL_WINDOW_VISIBLE) ||
                (info->flags & SYSCALL_WINDOW_MINIMIZED) ||
                ((info->id == focused_id) != (focus_pass == 0)))
                continue;
            int32_t right = frame_right(info);
            int32_t bottom = frame_bottom(info);
            if (px >= (int32_t)info->x && px < right &&
                py >= (int32_t)info->y && py < bottom)
                return info;
        }
    }
    return NULL;
}

/* Resizing: a band along every edge of a normal (not maximized) window,
 * partly outside its frame so it is easy to hit. */
#define RESIZE_EDGE_LEFT   1u
#define RESIZE_EDGE_RIGHT  2u
#define RESIZE_EDGE_TOP    4u
#define RESIZE_EDGE_BOTTOM 8u
#define RESIZE_OUTSIDE 6
#define RESIZE_INSIDE  4
#define RESIZE_CORNER  14
#define CURSOR_RESIZE_EW   8u
#define CURSOR_RESIZE_NESW 9u
#define CURSOR_RESIZE_NS   10u
#define CURSOR_RESIZE_NWSE 11u
#define RESIZE_MIN_WIDTH  160
#define RESIZE_MIN_HEIGHT 60

static uint32_t resize_edges_of(const syscall_window_info_t* info,
                                int32_t px, int32_t py) {
    int32_t left = (int32_t)info->x;
    int32_t top = (int32_t)info->y;
    int32_t right = left + (int32_t)info->width + 2;
    int32_t bottom = top + (int32_t)info->height + (int32_t)TITLE_HEIGHT + 2;
    if (px < left - RESIZE_OUTSIDE || px >= right + RESIZE_OUTSIDE ||
        py < top - RESIZE_OUTSIDE || py >= bottom + RESIZE_OUTSIDE)
        return 0;
    uint32_t edges = 0;
    if (px < left + RESIZE_INSIDE) edges |= RESIZE_EDGE_LEFT;
    else if (px >= right - RESIZE_INSIDE) edges |= RESIZE_EDGE_RIGHT;
    /* The top band stays thin inside: the title bar is for moving. */
    if (py < top + 2) edges |= RESIZE_EDGE_TOP;
    else if (py >= bottom - RESIZE_INSIDE) edges |= RESIZE_EDGE_BOTTOM;
    /* Near a corner, grab both edges. */
    if (edges & (RESIZE_EDGE_LEFT | RESIZE_EDGE_RIGHT)) {
        if (py < top + RESIZE_CORNER) edges |= RESIZE_EDGE_TOP;
        else if (py >= bottom - RESIZE_CORNER) edges |= RESIZE_EDGE_BOTTOM;
    } else if (edges & (RESIZE_EDGE_TOP | RESIZE_EDGE_BOTTOM)) {
        if (px < left + RESIZE_CORNER) edges |= RESIZE_EDGE_LEFT;
        else if (px >= right - RESIZE_CORNER) edges |= RESIZE_EDGE_RIGHT;
    }
    return edges;
}

/* The window whose resize band is under the point, honouring stacking:
 * a window drawn above wins, whether by its band or its body. */
static syscall_window_info_t* resize_target(syscall_window_info_t* windows,
                                            uint64_t count, int32_t px,
                                            int32_t py, uint32_t* edges) {
    for (uint32_t focus_pass = 0; focus_pass < 2; focus_pass++) {
        for (uint64_t i = count; i > 0; i--) {
            syscall_window_info_t* info = &windows[i - 1u];
            if (!(info->flags & SYSCALL_WINDOW_VISIBLE) ||
                (info->flags & SYSCALL_WINDOW_MINIMIZED) ||
                ((info->id == focused_id) != (focus_pass == 0)))
                continue;
            int32_t right = frame_right(info);
            int32_t bottom = frame_bottom(info);
            bool inside = px >= (int32_t)info->x && px < right &&
                          py >= (int32_t)info->y && py < bottom;
            uint32_t e = resize_edges_of(info, px, py);
            if (e && (info->flags & SYSCALL_WINDOW_RESIZABLE) &&
                window_mode(info) == MODE_NORMAL) {
                if (inside && py < (int32_t)info->y + (int32_t)TITLE_HEIGHT &&
                    caption_button_at(px - (int32_t)info->x,
                                      py - (int32_t)info->y,
                                      (int32_t)info->width + 1))
                    return NULL;
                *edges = e;
                return info;
            }
            if (inside) return NULL;
        }
    }
    return NULL;
}

static uint32_t resize_cursor(uint32_t edges) {
    bool h = edges & (RESIZE_EDGE_LEFT | RESIZE_EDGE_RIGHT);
    bool v = edges & (RESIZE_EDGE_TOP | RESIZE_EDGE_BOTTOM);
    if (h && v) {
        /* top-left or bottom-right: NW-SE; the other two: NE-SW */
        bool left = (edges & RESIZE_EDGE_LEFT) != 0;
        bool top = (edges & RESIZE_EDGE_TOP) != 0;
        bool nwse = left == top;
        return nwse ? CURSOR_RESIZE_NWSE : CURSOR_RESIZE_NESW;
    }
    return h ? CURSOR_RESIZE_EW : CURSOR_RESIZE_NS;
}

static void update_cursor_appearance(syscall_window_info_t* windows,
                                     uint64_t count) {
    syscall_window_info_t* under =
        window_at(windows, count, cursor_x, cursor_y);
    syscall_window_info_t* app_window =
        under && under->id == focused_id ? under : NULL;
    moswm_cursor_state_t cursor_state = {0};
    uint32_t status = SYSCALL_CURSOR_ARROW;

    uint32_t edges = 0;
    if (dragging_id || desktop_icon_drag_index != UINT32_MAX) {
        status = drag_mode == DRAG_RESIZE
            ? resize_cursor(drag_edges) : SYSCALL_CURSOR_MOVE;
        app_window = NULL;
    } else if (resize_target(windows, count, cursor_x, cursor_y, &edges)) {
        status = resize_cursor(edges);
        app_window = NULL;
    } else if (under) {
        int32_t x = cursor_x - (int32_t)under->x;
        int32_t y = cursor_y - (int32_t)under->y;
        int32_t right = (int32_t)under->width + 1;
        if (y < title_height_of(under)) {
            if (caption_button_at(x, y, right)) status = SYSCALL_CURSOR_HAND;
            else status = SYSCALL_CURSOR_MOVE;
            app_window = NULL;
        } else if (!app_window) {
            status = SYSCALL_CURSOR_ARROW;
        } else {
            status = cursor_state.status;
        }
    }
    ensure_cursor_loaded(app_window ? &cursor_state : NULL, status);
}

static void focus_window(syscall_window_info_t* info) {
    if (!info || focused_id == info->id) return;
    if (mos_window_set_flags(info->id,
            info->flags | SYSCALL_WINDOW_FOCUSED) != SYS_SUCCESS) {
        strcpy(status_message, "Unable to focus window");
        return;
    }
    focused_id = info->id;
}

/* Brings a window to the front, out of the panel if it is minimized. */
static void activate_window(syscall_window_info_t* info) {
    if (info->flags & SYSCALL_WINDOW_MINIMIZED) {
        cached_window_t* entry = cache_for(info->id);
        if (entry && set_window_mode(info, entry, MODE_NORMAL))
            post_simple_event(info->id, SYSCALL_WINDOW_EVENT_RESTORED);
        else
            strcpy(status_message, "Unable to restore window");
    }
    syscall_window_info_t current;
    if (mos_window_get_info(info->id, &current) == SYS_SUCCESS)
        focus_window(&current);
}

static void request_close(syscall_window_info_t* info) {
    if (!info) return;
    if (info->id == browser_window_id) {        /* Files is mosWM's own */
        browser_close();
        return;
    }
    post_simple_event(info->id, SYSCALL_WINDOW_EVENT_CLOSE_REQUEST);
}

static void maximize_or_restore(syscall_window_info_t* info,
                                cached_window_t* entry) {
    if (!info || !entry) return;
    uint32_t mode = window_mode(info) == MODE_MAXIMIZED
        ? MODE_NORMAL : MODE_MAXIMIZED;
    if (!set_window_mode(info, entry, mode))
        strcpy(status_message, "Unable to change window size");
    else if (mode == MODE_MAXIMIZED)
        post_simple_event(info->id, SYSCALL_WINDOW_EVENT_MAXIMIZED);
    else
        post_simple_event(info->id, SYSCALL_WINDOW_EVENT_RESTORED);
}

static void minimize_window(syscall_window_info_t* info) {
    if (!info) return;
    cached_window_t* entry = cache_for(info->id);
    if (!entry || !set_window_mode(info, entry, MODE_MINIMIZED)) {
        strcpy(status_message, "Unable to minimize window");
        return;
    }
    post_simple_event(info->id, SYSCALL_WINDOW_EVENT_MINIMIZED);
    if (focused_id == info->id) focused_id = 0;
}

/* edges == 0 moves the window; otherwise RESIZE_EDGE_* to drag. */
static void start_move(syscall_window_info_t* info, uint32_t edges) {
    bool resize = edges != 0;
    if (!info || (!(info->flags & SYSCALL_WINDOW_RESIZABLE) && resize)) return;
    cached_window_t* entry = cache_for(info->id);
    syscall_window_info_t current = *info;
    if (entry && window_mode(info) != MODE_NORMAL) {
        if (!set_window_mode(info, entry, MODE_NORMAL) ||
            mos_window_get_info(info->id, &current) != SYS_SUCCESS)
            return;
        post_simple_event(info->id, SYSCALL_WINDOW_EVENT_RESTORED);
    }
    dragging_id = info->id;
    drag_mode = resize ? DRAG_RESIZE : DRAG_MOVE;
    drag_edges = edges;
    drag_start_x = (uint32_t)cursor_x;
    drag_start_y = (uint32_t)cursor_y;
    drag_start_width = current.width;
    drag_start_height = current.height;
    drag_start_window_x = current.x;
    drag_start_window_y = current.y;
    if (entry) save_bounds(entry, &current);
}

static void move_dragged_window(syscall_window_info_t* windows,
                                uint64_t count) {
    if (desktop_icon_drag_index != UINT32_MAX) {
        int32_t dx = cursor_x - desktop_icon_drag_start_x;
        int32_t dy = cursor_y - desktop_icon_drag_start_y;
        if (dx < -6 || dx > 6 || dy < -6 || dy > 6)
            desktop_icon_drag_moved = true;
        if (desktop_icon_drag_moved) {
            /* Kept as a place on the main screen. */
            int32_t x = desktop_icon_drag_origin_x - desk.left + dx;
            int32_t y = desktop_icon_drag_origin_y - desk.top + dy;
            int32_t max_x = desk_width() - 84;
            int32_t max_y = panel_top() - desk.top - 90;
            if (max_x < 0) max_x = 0;
            if (max_y < 0) max_y = 0;
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x > max_x) x = max_x;
            if (y > max_y) y = max_y;
            if (desktop_settings.grid_enabled) {
                if (x >= 24) x = 24 + ((x - 24 + 44) / 88) * 88;
                else x = 24;
                if (y >= 14) y = 14 + ((y - 14 + 49) / 98) * 98;
                else y = 14;
                if (x > max_x) x = max_x;
                if (y > max_y) y = max_y;
            }
            desktop_settings.desktop_icon_x[desktop_icon_drag_index] =
                (uint32_t)x;
            desktop_settings.desktop_icon_y[desktop_icon_drag_index] =
                (uint32_t)y;
        }
    }
    if (!dragging_id || drag_mode == DRAG_NONE) return;
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t* info = &windows[i];
        if (info->id != dragging_id) continue;
        int32_t dx = cursor_x - (int32_t)drag_start_x;
        int32_t dy = cursor_y - (int32_t)drag_start_y;
        uint32_t x = info->x;
        uint32_t y = info->y;
        uint32_t width = drag_start_width;
        uint32_t height = drag_start_height;
        if (drag_mode == DRAG_MOVE) {
            int32_t nx = (int32_t)drag_start_window_x + dx;
            int32_t ny = (int32_t)drag_start_window_y + dy;
            if (nx < 0) nx = 0;
            if (ny < 0) ny = 0;
            x = (uint32_t)nx;
            y = (uint32_t)ny;
        } else {
            /* Left/top edges move the window too, keeping the opposite
             * edge where it was. */
            int32_t nx = (int32_t)drag_start_window_x;
            int32_t ny = (int32_t)drag_start_window_y;
            int32_t nw = (int32_t)drag_start_width;
            int32_t nh = (int32_t)drag_start_height;
            if (drag_edges & RESIZE_EDGE_RIGHT) nw += dx;
            if (drag_edges & RESIZE_EDGE_BOTTOM) nh += dy;
            if (drag_edges & RESIZE_EDGE_LEFT) {
                if (dx < -nx) dx = -nx;
                if (nw - dx < RESIZE_MIN_WIDTH) dx = nw - RESIZE_MIN_WIDTH;
                nx += dx;
                nw -= dx;
            }
            if (drag_edges & RESIZE_EDGE_TOP) {
                if (dy < -ny) dy = -ny;
                if (nh - dy < RESIZE_MIN_HEIGHT) dy = nh - RESIZE_MIN_HEIGHT;
                ny += dy;
                nh -= dy;
            }
            if (nw < RESIZE_MIN_WIDTH) nw = RESIZE_MIN_WIDTH;
            if (nh < RESIZE_MIN_HEIGHT) nh = RESIZE_MIN_HEIGHT;
            if (nx < 0) nx = 0;
            if (ny < 0) ny = 0;
            x = (uint32_t)nx;
            y = (uint32_t)ny;
            width = (uint32_t)nw;
            height = (uint32_t)nh;
            /* Skip the call (and the window's buffer reallocation) when
             * nothing changed since the last pointer move. */
            if (x == info->x && y == info->y && width == info->width &&
                height == info->height)
                break;
        }
        if (mos_window_set_bounds(info->id, x, y, width, height) != SYS_SUCCESS)
            strcpy(status_message, "Window resize or move failed");
        break;
    }
}

static void launcher_activate(uint32_t item, bool menu_for_app) {
    if (item >= launcher_count) return;
    const launcher_item_t* entry = &launcher_items[item];
    switch (entry->kind) {
    case LAUNCHER_FILES: browser_open(user_home); break;
    case LAUNCHER_SETTINGS: open_settings(NULL); break;
    case LAUNCHER_WALLPAPER: open_settings("wallpaper"); break;
    case LAUNCHER_APP:
        if (menu_for_app)
            menu_show_for_item(CLICK_ACTION_APPLICATION,
                               desktop_apps[entry->app].path);
        else
            open_path(CLICK_ACTION_APPLICATION, desktop_apps[entry->app].path);
        break;
    }
}

static void on_mouse_down(syscall_window_info_t* windows, uint64_t count) {
    pending_click_action = CLICK_ACTION_NONE;
    /* A full-screen window has the whole screen: the click went to it as
     * a window event already. */
    if (fullscreen_click(windows, count)) {
        last_click_valid = false;
        return;
    }
    desktop_icon_drag_index = UINT32_MAX;
    desktop_icon_drag_moved = false;
    int32_t menu_left, menu_top, menu_width, menu_tall;
    start_menu_bounds(&menu_left, &menu_top, &menu_width, &menu_tall);
    /* The speaker and its menu. */
    if (sound_menu_open && sound_menu_hit(cursor_x, cursor_y)) {
        last_click_valid = false;
        sound_menu_press(cursor_x, cursor_y);
        return;
    }
    if (sound_icon_hit(cursor_x, cursor_y)) {
        last_click_valid = false;
        sound_menu_open = !sound_menu_open;
        start_menu_open = false;
        net_menu_open = false;
        if (sound_menu_open) sound_call(SYS_AUDIO_MIXER_GET, 0);
        return;
    }
    /* The network button and its menu (the menu only shows state). */
    if (net_menu_open && net_menu_hit(cursor_x, cursor_y)) {
        last_click_valid = false;
        return;
    }
    if (net_icon_hit(cursor_x, cursor_y)) {
        last_click_valid = false;
        net_menu_open = !net_menu_open;
        start_menu_open = false;
        sound_menu_open = false;
        if (net_menu_open) net_refresh();
        return;
    }
    sound_menu_open = false;
    net_menu_open = false;
    if (start_menu_open && cursor_x >= menu_left &&
        cursor_x < menu_left + menu_width && cursor_y >= menu_top &&
        cursor_y < menu_top + menu_tall) {
        last_click_valid = false;
        if (launcher_power_hit(cursor_x, cursor_y)) {
            start_menu_open = false;
            menu_show_for_power();
            return;
        }
        if (launcher_scrollbar_press(cursor_x, cursor_y)) return;
        uint32_t row = start_menu_row_at(cursor_x, cursor_y);
        if (row == UINT32_MAX) return;
        start_menu_open = false;
        launcher_activate(row, false);
        return;
    }
    if (on_panel(cursor_x, cursor_y)) {
        last_click_valid = false;
        if (cursor_x < desk.left + 44) {
            launcher_open(!start_menu_open);
            return;
        }
        start_menu_open = false;
        taskbar_layout_t layout = taskbar_windows(count);
        uint32_t index = taskbar_button_at(&layout, cursor_x);
        if (index == TASKBAR_MORE) menu_show_for_windows(windows, count);
        else if (index != TASKBAR_NONE) activate_window(&windows[index]);
        return;
    }

    uint32_t resize_edges = 0;
    syscall_window_info_t* resizing =
        resize_target(windows, count, cursor_x, cursor_y, &resize_edges);
    if (resizing) {
        focus_window(resizing);
        start_menu_open = false;
        last_click_valid = false;
        start_move(resizing, resize_edges);
        return;
    }

    syscall_window_info_t* info =
        window_at(windows, count, cursor_x, cursor_y);
    if (!info) {
        start_menu_open = false;
        uint32_t app_index = UINT32_MAX;
        click_action_t action =
            desktop_shortcut_at(cursor_x, cursor_y, &app_index);
        const char* shortcut = desktop_shortcut_path(action, app_index);
        if (!shortcut) {
            last_click_valid = false;
            return;
        }
        queue_open_click(action, shortcut);
        desktop_icon_drag_index = desktop_icon_at(cursor_x, cursor_y);
        if (desktop_icon_drag_index >= MOSDESK_DESKTOP_ICON_COUNT) {
            desktop_icon_drag_index = UINT32_MAX;
            return;
        }
        desktop_icon_drag_start_x = cursor_x;
        desktop_icon_drag_start_y = cursor_y;
        desktop_icon_position(desktop_icon_drag_index,
                              &desktop_icon_drag_origin_x,
                              &desktop_icon_drag_origin_y);
        desktop_icon_saved_x =
            desktop_settings.desktop_icon_x[desktop_icon_drag_index];
        desktop_icon_saved_y =
            desktop_settings.desktop_icon_y[desktop_icon_drag_index];
        return;
    }
    focus_window(info);
    int32_t x = cursor_x - (int32_t)info->x;
    int32_t y = cursor_y - (int32_t)info->y;
    int32_t right = (int32_t)info->width + 1;
    start_menu_open = false;
    if (info->id == browser_window_id) {
        if (y >= (int32_t)TITLE_HEIGHT) {
            browser_mouse_down(x - 1,
                y - (int32_t)TITLE_HEIGHT - 1, info);
            return;
        }
        if (caption_button_at(x, y, right) == 3u) {
            last_click_valid = false;
            browser_close();
            return;
        }
    }
    last_click_valid = false;
    if (y < title_height_of(info)) {
        uint32_t button = caption_button_at(x, y, right);
        if (button == 3u) {
            request_close(info);
        } else if (button == 2u) {
            maximize_or_restore(info, cache_for(info->id));
        } else if (button == 1u) {
            minimize_window(info);
        } else {
            start_move(info, 0);
        }
    }
}

static void on_right_down(syscall_window_info_t* windows, uint64_t count) {
    pending_click_action = CLICK_ACTION_NONE;
    last_click_valid = false;
    if (fullscreen_click(windows, count)) return;
    if (start_menu_open) {
        /* Right-clicking an application in the launcher offers its menu,
         * Add to desktop included. */
        uint32_t row = start_menu_row_at(cursor_x, cursor_y);
        start_menu_open = false;
        if (row != UINT32_MAX && launcher_items[row].kind == LAUNCHER_APP) {
            launcher_activate(row, true);
            return;
        }
    }
    if (on_panel(cursor_x, cursor_y)) {
        /* Right-clicking the clock offers the date and time settings. */
        if (cursor_x >= desk.right - 124) menu_show_for_clock();
        return;
    }
    syscall_window_info_t* info =
        window_at(windows, count, cursor_x, cursor_y);
    if (info) {
        /* Other applications get the click as an ordinary window event. */
        if (info->id != browser_window_id) return;
        int32_t x = cursor_x - (int32_t)info->x - 1;
        int32_t y = cursor_y - (int32_t)info->y - (int32_t)TITLE_HEIGHT - 1;
        if (y < browser_list_top() ||
            y >= (int32_t)browser_height - (int32_t)BROWSER_FOOTER_HEIGHT)
            return;
        uint32_t place = browser_place_at(x, y);
        if (place != UINT32_MAX) {
            menu_show_for_item(CLICK_ACTION_NONE,
                               browser_places[place].path);
            return;
        }
        if (x < browser_sidebar_width()) return;
        uint32_t index = browser_row_at(x, y);
        char entry_path[BROWSER_PATH_SIZE];
        if (index == UINT32_MAX) {
            menu_show_for_folder(browser_path);
        } else if (path_join(entry_path, sizeof(entry_path), browser_path,
                             browser_entry(index)->name)) {
            browser_selected = index;
            browser_generation++;
            menu_show_for_item(CLICK_ACTION_BROWSER_ENTRY, entry_path);
        }
        return;
    }
    uint32_t app_index = UINT32_MAX;
    click_action_t action =
        desktop_shortcut_at(cursor_x, cursor_y, &app_index);
    const char* shortcut = desktop_shortcut_path(action, app_index);
    if (shortcut)
        menu_show_for_item(action, shortcut);
    else
        menu_show_for_desktop();
}

/* Works out what the pointer is resting on, for hover highlights. */
static void update_hover_state(syscall_window_info_t* windows,
                               uint64_t count);

/* Works out what is under the pointer, then names it to the hover fades. */
static void update_hover(syscall_window_info_t* windows, uint64_t count) {
    update_hover_state(windows, count);
    int32_t top = panel_top(), bottom = desk.bottom;
    if (hover_taskbar != UINT32_MAX) {
        rect_t area = {desk.left, top, desk.left + 48, bottom};
        if (hover_taskbar == SOUND_TASKBAR_HOVER ||
            hover_taskbar == NET_TASKBAR_HOVER) {
            int32_t x, y;
            if (hover_taskbar == SOUND_TASKBAR_HOVER) sound_icon_rect(&x, &y);
            else net_icon_rect(&x, &y);
            area = (rect_t){x - 6, top, x + 52, bottom};
        } else if (hover_taskbar) {
            taskbar_layout_t layout = taskbar_windows(count);
            int32_t x = taskbar_button_x(&layout,
                hover_taskbar == MORE_TASKBAR_HOVER ? TASKBAR_MORE
                                                    : hover_taskbar - 1u);
            area = (rect_t){x - 2, top, x + layout.step, bottom};
        }
        hover_track(HOVER_KEY_TASKBAR | hover_taskbar, area);
    }
    if (hover_start_row != UINT32_MAX && start_menu_open) {
        int32_t x, y, width, height;
        start_menu_bounds(&x, &y, &width, &height);
        int32_t row_y = start_menu_row_y(hover_start_row);
        rect_t area = {x, row_y - 2, x + width, row_y + 40};
        if (area.top < y) area.top = y;
        if (area.bottom > y + height) area.bottom = y + height;
        hover_track(positioned_hover_key(HOVER_KEY_START_ROW, 0,
                                         launcher_scroll, hover_start_row),
                    area);
    }
    if (menu_open && menu_hover != UINT32_MAX) {
        int32_t py = menu_y + 6;
        for (uint32_t i = 0; i < menu_item_count; i++) {
            if (menu_items[i].separator_before) py += 9;
            if (i == menu_hover) break;
            py += MENU_ITEM_HEIGHT;
        }
        hover_track(positioned_hover_key(HOVER_KEY_MENU, menu_x, menu_y,
                                         menu_hover),
                    (rect_t){menu_x, py, menu_x + MENU_WIDTH,
                             py + MENU_ITEM_HEIGHT});
    }
    if (caption_hover_window && caption_hover_button) {
        for (uint64_t i = 0; i < count; i++) {
            if (windows[i].id != caption_hover_window) continue;
            int32_t right = (int32_t)windows[i].x + (int32_t)windows[i].width;
            hover_track(caption_hover_key(&windows[i], caption_hover_button),
                        (rect_t){right - 112, (int32_t)windows[i].y - 4,
                                 right + 8,
                                 (int32_t)windows[i].y + (int32_t)TITLE_HEIGHT});
        }
    }
}

static void update_hover_state(syscall_window_info_t* windows,
                               uint64_t count) {
    sound_tick();
    net_tick();
    if (launcher_dragging) {
        if (start_menu_open) launcher_drag_to(cursor_y);
        else launcher_dragging = false;
    }
    hover_desktop_icon = UINT32_MAX;
    hover_taskbar = UINT32_MAX;
    hover_start_row = UINT32_MAX;
    menu_hover = UINT32_MAX;
    browser_hover = UINT32_MAX;
    browser_tool_hover = UINT32_MAX;
    browser_place_hover = UINT32_MAX;
    browser_crumb_hover = UINT32_MAX;
    browser_column_hover = UINT32_MAX;
    if (browser_scroll_dragging && browser_window_id) {
        syscall_window_info_t info;
        if (mos_window_get_info(browser_window_id, &info) == SYS_SUCCESS)
            browser_scroll_to_y(cursor_y - (int32_t)info.y -
                                (int32_t)TITLE_HEIGHT - 1);
        return;
    }
    caption_hover_button = 0;
    caption_hover_window = 0;
    if (auth_state == AUTH_NONE && dialog_kind == DIALOG_PICK_FOLDER)
        picker_update_hover();
    if (auth_state != AUTH_NONE || dialog_kind != DIALOG_NONE) return;
    if (fullscreen_click(windows, count)) return;   /* no taskbar, no frame */
    if (menu_open) {
        uint32_t item = menu_item_at(cursor_x, cursor_y);
        if (item != UINT32_MAX && menu_items[item].enabled) menu_hover = item;
        return;
    }
    if (dragging_id || desktop_icon_drag_index != UINT32_MAX) return;
    if (start_menu_open) {
        int32_t x, y, width, height;
        start_menu_bounds(&x, &y, &width, &height);
        if (cursor_x >= x && cursor_x < x + width && cursor_y >= y &&
            cursor_y < y + height) {
            hover_start_row = start_menu_row_at(cursor_x, cursor_y);
            return;
        }
    }
    if (on_panel(cursor_x, cursor_y)) {
        if (cursor_x < desk.left + 44) {
            hover_taskbar = 0u;
        } else if (sound_icon_hit(cursor_x, cursor_y)) {
            hover_taskbar = SOUND_TASKBAR_HOVER;
        } else if (net_icon_hit(cursor_x, cursor_y)) {
            hover_taskbar = NET_TASKBAR_HOVER;
        } else {
            taskbar_layout_t layout = taskbar_windows(count);
            uint32_t index = taskbar_button_at(&layout, cursor_x);
            if (index == TASKBAR_MORE) hover_taskbar = MORE_TASKBAR_HOVER;
            else if (index != TASKBAR_NONE) hover_taskbar = index + 1u;
        }
        return;
    }
    syscall_window_info_t* info =
        window_at(windows, count, cursor_x, cursor_y);
    if (!info) {
        hover_desktop_icon = desktop_icon_at(cursor_x, cursor_y);
        return;
    }
    caption_hover_button = borderless(info) ? 0u : caption_button_at(
        cursor_x - (int32_t)info->x, cursor_y - (int32_t)info->y,
        (int32_t)info->width + 1);
    if (caption_hover_button) caption_hover_window = info->id;
    if (info->id != browser_window_id) return;
    int32_t x = cursor_x - (int32_t)info->x - 1;
    int32_t y = cursor_y - (int32_t)info->y - (int32_t)TITLE_HEIGHT - 1;
    if (y < 0) return;
    browser_tool_hover = browser_tool_at(x, y);
    browser_crumb_hover = browser_crumb_at(x, y);
    browser_place_hover = browser_place_at(x, y);
    browser_column_hover = browser_column_at(x, y);
    if (y < (int32_t)browser_height - (int32_t)BROWSER_FOOTER_HEIGHT)
        browser_hover = browser_row_at(x, y);
}

static void on_mouse_up(syscall_window_info_t* windows, uint64_t count,
                        uint32_t time_ms) {
    launcher_dragging = false;
    if (browser_scroll_dragging) {
        browser_scroll_dragging = false;
        browser_generation++;
    }
    if (sound_dragging) {
        sound_dragging = false;
        sound_save();
    }
    if (desktop_icon_drag_index != UINT32_MAX) {
        if (desktop_icon_drag_moved &&
            !mosdesk_settings_save(&desktop_settings)) {
            desktop_settings.desktop_icon_x[desktop_icon_drag_index] =
                desktop_icon_saved_x;
            desktop_settings.desktop_icon_y[desktop_icon_drag_index] =
                desktop_icon_saved_y;
            strcpy(status_message, "Unable to save desktop icon position");
        }
        desktop_icon_drag_index = UINT32_MAX;
        desktop_icon_drag_moved = false;
    }
    if (pending_click_action != CLICK_ACTION_NONE) {
        int32_t dx = cursor_x - pending_click_x;
        int32_t dy = cursor_y - pending_click_y;
        if (dx >= -6 && dx <= 6 && dy >= -6 && dy <= 6)
            activate_pending_click(time_ms);
        else
            pending_click_action = CLICK_ACTION_NONE;
    }
    if (!dragging_id) return;
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t* info = &windows[i];
        if (info->id != dragging_id) continue;
        if (drag_mode == DRAG_MOVE) {
            /* Dropped at a screen's edge: that half of it, or that
             * quarter at an upper corner. */
            rect_t work = work_area(screen_at(cursor_x, cursor_y));
            cached_window_t* entry = cache_for(info->id);
            bool snap_left = cursor_x < work.left + SNAP_DISTANCE;
            bool snap_right = cursor_x >= work.right - SNAP_DISTANCE;
            bool snap_top = cursor_y < work.top + SNAP_DISTANCE;
            uint32_t half = (uint32_t)(work.right - work.left) / 2u;
            uint32_t tall = (uint32_t)(work.bottom - work.top);
            if (snap_left || snap_right) {
                if (entry) save_bounds(entry, info);
                mos_window_set_flags(info->id,
                    info->flags & ~(SYSCALL_WINDOW_MAXIMIZED |
                                    SYSCALL_WINDOW_FULLSCREEN |
                                    SYSCALL_WINDOW_MINIMIZED));
                mos_window_set_bounds(info->id,
                    (uint32_t)work.left + (snap_left ? 0u : half),
                    (uint32_t)work.top, half - 2u,
                    (snap_top ? tall / 2u : tall) - TITLE_HEIGHT - 2u);
            } else if (snap_top) {
                set_window_mode(info, entry, MODE_MAXIMIZED);
            } else if (window_mode(info) != MODE_NORMAL) {
                set_window_mode(info, entry, MODE_NORMAL);
            }
        }
        break;
    }
    dragging_id = 0;
    drag_mode = DRAG_NONE;
}

/* The window that has the mouse to itself now, or NULL. */
static syscall_window_info_t* pointer_lock_window(syscall_window_info_t* windows,
                                                  uint64_t count) {
    if (auth_state != AUTH_NONE || menu_open || dialog_kind != DIALOG_NONE ||
        start_menu_open || !focused_id)
        return NULL;
    for (uint64_t i = 0; i < count; i++) {
        if (windows[i].id != focused_id) continue;
        uint32_t flags = windows[i].flags;
        if ((flags & SYSCALL_WINDOW_POINTER_LOCK) && (flags & SYSCALL_WINDOW_VISIBLE) &&
            !(flags & SYSCALL_WINDOW_MINIMIZED))
            return &windows[i];
        return NULL;
    }
    return NULL;
}

/* Mouse input while a window has the pointer locked: everything goes to
 * it, nothing to the desktop. Returns true if the event was handled so. */
static bool route_locked_mouse(const syscall_input_event_t* input,
                               syscall_window_info_t* windows, uint64_t count) {
    syscall_window_info_t* target = pointer_lock_window(windows, count);
    if (pointer_locked != (target != NULL)) {
        pointer_locked = target != NULL;
        lock_dx = lock_dy = 0;
        scene_valid = false;        /* the cursor appears or goes */
    }
    if (!target) return false;
    if (input->type == SYSCALL_INPUT_MOUSE_MOVE) {
        int32_t scaled_x = input->dx * (int32_t)mouse_speed + mouse_remainder_x;
        int32_t scaled_y = input->dy * (int32_t)mouse_speed + mouse_remainder_y;
        lock_dx += scaled_x / 100;
        lock_dy += scaled_y / 100;
        mouse_remainder_x = scaled_x % 100;
        mouse_remainder_y = scaled_y % 100;
        if (!lock_dx && !lock_dy) return true;
        syscall_window_event_t event = {
            .type = SYSCALL_WINDOW_EVENT_MOUSE_RELATIVE,
            .x = lock_dx,
            .y = lock_dy,
            .buttons = input->buttons,
            .mods = input->mods,
            .time_ms = input->time_ms
        };
        /* A full queue keeps the movement for the next event. */
        if (mos_window_post_event(target->id, &event) == SYS_SUCCESS) lock_dx = lock_dy = 0;
        return true;
    }
    if (input->type == SYSCALL_INPUT_MOUSE_BUTTON || input->type == SYSCALL_INPUT_MOUSE_WHEEL) {
        previous_buttons = input->buttons;
        syscall_window_event_t event = {
            .type = input->type == SYSCALL_INPUT_MOUSE_WHEEL ? SYSCALL_WINDOW_EVENT_MOUSE_WHEEL
                                                              : SYSCALL_WINDOW_EVENT_MOUSE,
            .x = cursor_x - content_left(target),
            .y = cursor_y - content_top(target),
            .buttons = input->buttons,
            .wheel = input->wheel,
            .mods = input->mods,
            .time_ms = input->time_ms
        };
        mos_window_post_event(target->id, &event);
        return true;
    }
    return false;
}

/* Gives a key to the focused window: Files is drawn by mosWM itself, every
 * other window gets a window event. */
static void deliver_key(uint8_t key, bool down, uint8_t mods,
                        uint32_t time_ms, bool repeat) {
    if (!focused_id) return;
    if (focused_id == browser_window_id) {
        if (down) browser_key(key, mods);
        return;
    }
    syscall_window_event_t event = {
        .type = SYSCALL_WINDOW_EVENT_KEY,
        .key = key,
        .buttons = down,
        .mods = mods,
        .time_ms = time_ms
    };
    event.reserved[0] = repeat ? 1u : 0u;
    if (mos_window_post_event(focused_id, &event) == SYS_ERR_BUSY) {
        /* A full queue drops repeats quietly; real presses are reported. */
        if (!repeat) strcpy(status_message, "The program is not responding");
    }
}

/* The desktop's own keys, whatever window has the focus. True when the key
 * was one of them. */
static bool shortcut_key(const syscall_input_event_t* input,
                         syscall_window_info_t* windows, uint64_t count) {
    static bool windows_key;        /* held, and no other key yet */
    bool down = input->type == SYSCALL_INPUT_KEY_DOWN;
    bool alt = (input->mods & SYSCALL_INPUT_MOD_ALT) != 0;
    uint8_t key = input->key;
    if (key == 0xE3u || key == 0xE7u) {
        if (!down && windows_key) launcher_open(!start_menu_open);
        windows_key = down;
        return true;
    }
    if (down) windows_key = false;

    if (switcher_open) {
        if (!down && (key == 0xE2u || key == 0xE6u)) {
            /* The window that had the focus sees Alt go up first. */
            deliver_key(key, false, input->mods, input->time_ms, false);
            switcher_choose(windows, count);
        } else if (down && key == 43u) {
            switcher_step(windows, count,
                          (input->mods & SYSCALL_INPUT_MOD_SHIFT) != 0);
        } else if (down && (key == 79u || key == 80u)) {    /* arrows */
            switcher_step(windows, count, key == 80u);
        } else if (down && key == 41u) {
            switcher_open = false;
        } else if (key >= 0xE0u) {
            repeat_mods = input->mods;
        }
        return true;
    }
    if (down && alt && key == 43u) {
        repeat_key = 0;
        switcher_step(windows, count,
                      (input->mods & SYSCALL_INPUT_MOD_SHIFT) != 0);
        return true;
    }
    if (down && alt && key == 61u) {        /* F4 */
        repeat_key = 0;
        for (uint64_t i = 0; i < count; i++)
            if (windows[i].id == focused_id) request_close(&windows[i]);
        return true;
    }

    if (!start_menu_open || !down || key >= 0xE0u) return false;
    if (key == 41u) {                       /* Esc */
        bool searching = launcher_query_length != 0;
        launcher_open(searching);
    } else if (key == 81u || key == 82u) {
        launcher_select(key == 81u ? 1 : -1);
    } else if (key == 40u || key == 88u) {
        launcher_build();
        uint32_t item = launcher_selected;
        if (item == UINT32_MAX && launcher_query_length) item = 0;
        if (item < launcher_count) {
            start_menu_open = false;
            launcher_activate(item, false);
        }
    } else {
        char character = (char)mos_syscall3(SYS_USB, SYS_USB_KEY_TO_ASCII,
            key, mosdesk_usb_modifiers(input->mods));
        if (key == 42u) {
            if (launcher_query_length) launcher_query_length--;
        } else if (character >= 32 && character <= 126 &&
                   (launcher_query_length || character != ' ') &&
                   launcher_query_length + 1u < sizeof(launcher_query)) {
            launcher_query[launcher_query_length++] = character;
        } else {
            return true;
        }
        launcher_query[launcher_query_length] = '\0';
        launcher_selected = UINT32_MAX;
        launcher_scroll = 0;
    }
    return true;
}

static void route_input(const syscall_input_event_t* input,
                        syscall_window_info_t* windows, uint64_t count) {
    if (input->type == SYSCALL_INPUT_MOUSE_MOVE) debug_mouse_events++;
    if (auth_state != AUTH_NONE) {
        if (input->type == SYSCALL_INPUT_MOUSE_MOVE) {
            int32_t scaled_x =
                input->dx * (int32_t)mouse_speed + mouse_remainder_x;
            int32_t scaled_y =
                input->dy * (int32_t)mouse_speed + mouse_remainder_y;
            cursor_x += scaled_x / 100;
            cursor_y += scaled_y / 100;
            mouse_remainder_x = scaled_x % 100;
            mouse_remainder_y = scaled_y % 100;
            screens_keep(&cursor_x, &cursor_y);
        } else if (input->type == SYSCALL_INPUT_MOUSE_BUTTON) {
            bool was_down =
                (previous_buttons & SYSCALL_INPUT_BTN_LEFT) != 0;
            bool is_down =
                (input->buttons & SYSCALL_INPUT_BTN_LEFT) != 0;
            previous_buttons = input->buttons;
            if (!was_down && is_down) handle_auth_click();
        } else if (input->type == SYSCALL_INPUT_KEY_DOWN) {
            handle_auth_key(input);
        }
        return;
    }
    if (route_locked_mouse(input, windows, count)) return;
    if (input->type == SYSCALL_INPUT_MOUSE_MOVE) {
        int32_t scaled_x = input->dx * (int32_t)mouse_speed + mouse_remainder_x;
        int32_t scaled_y = input->dy * (int32_t)mouse_speed + mouse_remainder_y;
        cursor_x += scaled_x / 100;
        cursor_y += scaled_y / 100;
        mouse_remainder_x = scaled_x % 100;
        mouse_remainder_y = scaled_y % 100;
        screens_keep(&cursor_x, &cursor_y);
        if (menu_open || dialog_kind != DIALOG_NONE) return;
        move_dragged_window(windows, count);
        syscall_window_info_t* under =
            window_at(windows, count, cursor_x, cursor_y);
        if (under) {
            syscall_window_event_t event = {
                .type = SYSCALL_WINDOW_EVENT_MOUSE,
                .x = cursor_x - content_left(under),
                .y = cursor_y - content_top(under),
                .buttons = input->buttons,
                .mods = input->mods,
                .time_ms = input->time_ms
            };
            /* A program that is busy (loading, say) misses some movement. */
            if (event.y >= 0) mos_window_post_event(under->id, &event);
        }
    } else if (input->type == SYSCALL_INPUT_MOUSE_BUTTON) {
        bool was_down =
            (previous_buttons & SYSCALL_INPUT_BTN_LEFT) != 0;
        bool is_down = (input->buttons & SYSCALL_INPUT_BTN_LEFT) != 0;
        bool right_was_down =
            (previous_buttons & SYSCALL_MOUSE_BTN_RIGHT) != 0;
        bool right_is_down = (input->buttons & SYSCALL_MOUSE_BTN_RIGHT) != 0;
        bool right_pressed = !right_was_down && right_is_down;
        previous_buttons = input->buttons;
        if (dialog_kind != DIALOG_NONE) {
            if (!was_down && is_down) dialog_click();
            return;
        }
        if (switcher_open) {
            if (!was_down && is_down) {
                uint32_t tile = switcher_tile_at(cursor_x, cursor_y);
                if (tile != UINT32_MAX) switcher_at = tile;
                if (tile != UINT32_MAX) switcher_choose(windows, count);
                else switcher_open = false;
            }
            return;
        }
        if (menu_open) {
            /* A click picks an item or dismisses the menu; it never falls
             * through to whatever is underneath. */
            if (!was_down && is_down) {
                uint32_t item = menu_item_at(cursor_x, cursor_y);
                menu_open = false;
                if (item != UINT32_MAX && menu_items[item].enabled)
                    run_menu_action(menu_items[item].action);
                return;
            }
            if (!right_pressed) return;
            menu_open = false;
        }
        /* The open launcher covers the windows below it. */
        int32_t lx, ly, lw, lh;
        start_menu_bounds(&lx, &ly, &lw, &lh);
        bool on_launcher = (start_menu_open && cursor_x >= lx &&
            cursor_x < lx + lw && cursor_y >= ly && cursor_y < ly + lh) ||
            sound_menu_hit(cursor_x, cursor_y) ||
            net_menu_hit(cursor_x, cursor_y);
        syscall_window_info_t* under = on_launcher ? NULL :
            window_at(windows, count, cursor_x, cursor_y);
        if (under) {
            focus_window(under);
            syscall_window_event_t event = {
                .type = SYSCALL_WINDOW_EVENT_MOUSE,
                .x = cursor_x - content_left(under),
                .y = cursor_y - content_top(under),
                .buttons = input->buttons,
                .mods = input->mods,
                .time_ms = input->time_ms
            };
            if (event.y >= 0) mos_window_post_event(under->id, &event);
        }
        if (!was_down && is_down) on_mouse_down(windows, count);
        else if (was_down && !is_down)
            on_mouse_up(windows, count, input->time_ms);
        if (right_pressed) on_right_down(windows, count);
    } else if (input->type == SYSCALL_INPUT_MOUSE_WHEEL &&
               dialog_kind == DIALOG_NONE && !menu_open &&
               (sound_menu_hit(cursor_x, cursor_y) ||
                sound_icon_hit(cursor_x, cursor_y))) {
        sound_wheel(input->wheel);
    } else if (input->type == SYSCALL_INPUT_MOUSE_WHEEL &&
               dialog_kind == DIALOG_NONE && !menu_open &&
               (net_menu_hit(cursor_x, cursor_y) ||
                net_icon_hit(cursor_x, cursor_y))) {
        /* The network menu has nothing to scroll. */
    } else if (input->type == SYSCALL_INPUT_MOUSE_WHEEL) {
        if (dialog_kind == DIALOG_PICK_FOLDER) {
            picker_wheel(input->wheel);
            return;
        }
        if (menu_open || dialog_kind != DIALOG_NONE) return;
        if (start_menu_open) {
            int32_t x, y, width, height;
            start_menu_bounds(&x, &y, &width, &height);
            if (cursor_x >= x && cursor_x < x + width && cursor_y >= y &&
                cursor_y < y + height) {
                launcher_scroll_by(-input->wheel * 2 * LAUNCHER_ROW);
                hover_start_row = start_menu_row_at(cursor_x, cursor_y);
                return;
            }
        }
        syscall_window_info_t* under =
            window_at(windows, count, cursor_x, cursor_y);
        if (under && under->id == browser_window_id) {
            uint32_t max_scroll = browser_max_scroll();
            uint32_t step = max_scroll < 3u ? max_scroll : 3u;
            if (input->wheel < 0)
                browser_scroll = browser_scroll + step > max_scroll
                    ? max_scroll : browser_scroll + step;
            else if (input->wheel > 0)
                browser_scroll = browser_scroll > step
                    ? browser_scroll - step : 0u;
            last_click_valid = false;
            return;
        }
        if (under) {
            syscall_window_event_t event = {
                .type = SYSCALL_WINDOW_EVENT_MOUSE_WHEEL,
                .x = cursor_x - content_left(under),
                .y = cursor_y - content_top(under),
                .wheel = input->wheel,
                .buttons = input->buttons,
                .mods = input->mods,
                .time_ms = input->time_ms
            };
            if (event.y >= 0) mos_window_post_event(under->id, &event);
        }
    } else if (input->type == SYSCALL_INPUT_KEY_DOWN ||
               input->type == SYSCALL_INPUT_KEY_UP) {
        if (dialog_kind != DIALOG_NONE) {
            /* Dialog text fields repeat a held key too (Backspace). */
            if (input->key >= 0xE0u) {
                repeat_mods = input->mods;
            } else if (input->type == SYSCALL_INPUT_KEY_DOWN) {
                repeat_key = input->key;
                repeat_mods = input->mods;
                repeat_window = REPEAT_DIALOG;
                repeat_next_ms = mos_syscall1(SYS_UPTIME, 0) +
                                 KEY_REPEAT_DELAY_MS;
            } else if (input->key == repeat_key) {
                repeat_key = 0;
            }
            if (input->type == SYSCALL_INPUT_KEY_DOWN) dialog_key(input);
            return;
        }
        /* Ctrl+Shift+Esc opens Tasks, whatever has the focus (a program
         * that stopped answering included). */
        if (input->type == SYSCALL_INPUT_KEY_DOWN && input->key == 41u &&
            (input->mods & SYSCALL_INPUT_MOD_CTRL) &&
            (input->mods & SYSCALL_INPUT_MOD_SHIFT)) {
            menu_open = false;
            if ((int64_t)mos_syscall3(SYS_EXEC, (uint64_t)(uintptr_t)MOSDESK_TASKS_PATH, 0, 0) < 0)
                open_note(false, "Unable to open Tasks", true);
            return;
        }
        if (shortcut_key(input, windows, count)) return;
        if (menu_open) {
            if (input->type == SYSCALL_INPUT_KEY_DOWN && input->key == 41u)
                menu_open = false;
            return;
        }
        if (!focused_id) return;
        bool down = input->type == SYSCALL_INPUT_KEY_DOWN;
        /* Modifiers (HID 0xE0..0xE7) never repeat, but they change what a
         * held key types (Shift released while 'a' repeats). */
        if (input->key >= 0xE0u) {
            repeat_mods = input->mods;
        } else if (down) {
            repeat_key = input->key;
            repeat_mods = input->mods;
            repeat_window = focused_id;
            repeat_next_ms = mos_syscall1(SYS_UPTIME, 0) + KEY_REPEAT_DELAY_MS;
        } else if (input->key == repeat_key) {
            repeat_key = 0;
        }
        deliver_key(input->key, down, input->mods, input->time_ms, false);
    }
}

/* A window that opens bigger than the screen (an app made for a larger
 * display) is shrunk and moved so its whole frame is on screen. */
static void fit_new_window(syscall_window_info_t* info) {
    if (borderless(info) || (info->flags & (SYSCALL_WINDOW_FULLSCREEN |
                                            SYSCALL_WINDOW_MAXIMIZED)))
        return;
    rect_t work = work_area(window_screen(info));
    if (work.right - work.left <= 64 ||
        work.bottom - work.top <= (int32_t)TITLE_HEIGHT + 64)
        return;
    uint32_t max_w = (uint32_t)(work.right - work.left) - 2u;
    uint32_t max_h = (uint32_t)(work.bottom - work.top) - TITLE_HEIGHT - 2u;
    uint32_t w = info->width < max_w ? info->width : max_w;
    uint32_t h = info->height < max_h ? info->height : max_h;
    int32_t x = info->x, y = info->y;
    if (x + (int32_t)w + 2 > work.right) x = work.right - (int32_t)w - 2;
    if (y + (int32_t)(h + TITLE_HEIGHT) + 2 > work.bottom)
        y = work.bottom - (int32_t)(h + TITLE_HEIGHT) - 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    if (w == info->width && h == info->height && x == info->x && y == info->y)
        return;
    if (mos_window_set_bounds(info->id, (uint32_t)x, (uint32_t)y, w, h) ==
        SYS_SUCCESS) {
        info->x = x;
        info->y = y;
        info->width = w;
        info->height = h;
    }
}

/* Called once a frame: a message in the corner goes away after a while. */
#define STATUS_MESSAGE_MS 8000u
static void status_message_tick(void) {
    static char shown[sizeof(status_message)];
    static uint64_t since;
    uint64_t now = mos_syscall1(SYS_UPTIME, 0);
    if (strcmp(shown, status_message)) {
        strcpy(shown, status_message);
        since = now;
    } else if (status_message[0] && now - since >= STATUS_MESSAGE_MS) {
        status_message[0] = '\0';
    }
}

#include "wm_display.h"

/* Called once a frame: when the window with the keyboard focus goes away (a
 * pop-up that was closed), the one used before it gets the focus back. */
static void focus_history_tick(syscall_window_info_t* windows, uint64_t count) {
    uint32_t* history = focus_history;
    if (!focused_id && history[0]) {
        for (uint64_t i = 0; i < count; i++)
            if (windows[i].id == history[0]) return;    /* still there */
        for (uint32_t h = 1; h < FOCUS_HISTORY && !focused_id; h++)
            for (uint64_t i = 0; i < count; i++)
                if (history[h] && windows[i].id == history[h] &&
                    window_shown(&windows[i]))
                    focus_window(&windows[i]);
        if (!focused_id) history[0] = 0;
    }
    if (!focused_id || focused_id == history[0]) return;
    uint32_t at = 0;
    while (at < FOCUS_HISTORY - 1u && history[at] != focused_id) at++;
    for (; at > 0; at--) history[at] = history[at - 1u];
    history[0] = focused_id;
}

/* Called once a frame: sends the repeats a held key is due. */
static void key_repeat_tick(void) {
    if (!repeat_key) return;
    bool to_dialog = repeat_window == REPEAT_DIALOG;
    if (to_dialog != (dialog_kind != DIALOG_NONE) ||
        (!to_dialog && repeat_window != focused_id) ||
        menu_open || auth_state != AUTH_NONE) {
        repeat_key = 0;
        return;
    }
    uint64_t now = mos_syscall1(SYS_UPTIME, 0);
    if (now < repeat_next_ms) return;
    /* A slow frame sends one repeat, not a burst. */
    repeat_next_ms = now - repeat_next_ms > KEY_REPEAT_RATE_MS * 4u
        ? now + KEY_REPEAT_RATE_MS : repeat_next_ms + KEY_REPEAT_RATE_MS;
    if (to_dialog) {
        syscall_input_event_t input = {
            .type = SYSCALL_INPUT_KEY_DOWN, .key = repeat_key,
            .mods = repeat_mods, .time_ms = (uint32_t)now
        };
        dialog_key(&input);
        return;
    }
    deliver_key(repeat_key, true, repeat_mods, (uint32_t)now, true);
}

static void cleanup(void) {
    if (screen_owned) {
        mos_graphics_release();
        screen_owned = false;
    }
    wm_free(canvas);
    canvas = NULL;
    wm_free(wallpaper);
    wallpaper = NULL;
    wm_free(desktop_layer);
    desktop_layer = NULL;
    wm_free(wallpaper_source);
    wallpaper_source = NULL;
    wm_free(glass_source);
    glass_source = NULL;
    wm_free(scale_rows);
    scale_rows = NULL;
    wm_free(font_regular_data);
    font_regular_data = NULL;
    wm_free(font_medium_data);
    font_medium_data = NULL;
    wm_free(cursor_animation_pixels);
    cursor_animation_pixels = NULL;
    for (uint32_t i = 0; i < MAX_WINDOWS; i++) {
        wm_free(cache[i].pixels);
        release_mapping(&cache[i]);
        memset(&cache[i], 0, sizeof(cache[i]));
    }
}

static void cleanup_and_exit(void) {
    cleanup();
    mos_exit();
}

int main(void) {
    if (mos_graphics_acquire() != SYS_SUCCESS) {
        log_message("mosWM: another process owns the display\n");
        return 1;
    }
    screen_owned = true;
    if (mos_window_register_manager() != SYS_SUCCESS) {
        mos_graphics_release();
        screen_owned = false;
        log_message("mosWM: this executable is not the registered window server\n");
        return 1;
    }
    mos_register_cleanup(cleanup_and_exit);
    load_desktop_settings();
    if (!display_open()) {
        log_message("mosWM: unsupported display size, or out of memory\n");
        cleanup();
        return 1;
    }
    sound_restore();         /* saved volume, mute and output */
    if (mos_syscall3(SYS_IS_DIR,
            (uint64_t)(uintptr_t)MOSDESK_USERS_PATH, 0, 0) != 1u &&
        mos_syscall3(SYS_MKDIR,
            (uint64_t)(uintptr_t)MOSDESK_USERS_PATH, 0, 0) != SYS_SUCCESS) {
        log_message("mosWM: unable to create 0:/users\n");
        cleanup();
        return 1;
    }
    load_desktop_apps();
    if (!desktop_settings.onboarding_complete)
        auth_state = AUTH_USERNAME;
    else if (desktop_settings.login_enabled)
        auth_state = AUTH_LOGIN;
    else if (!desktop_settings.username[0])
        auth_state = AUTH_USERNAME;
    painted_wallpaper_style = UINT32_MAX;
    load_fonts();
    crash_init();
    syscall_window_info_t windows[MAX_WINDOWS];
    syscall_input_event_t input[32];
    uint64_t frame_due_thirds = mos_syscall1(SYS_UPTIME, 0) * 3u;

    for (;;) {
        bool refresh_icons = ++icon_poll_frames >= 30u;
        if (refresh_icons) {
            icon_poll_frames = 0;
            /* Pick up files other programs put on the Desktop. */
            if (desktop_icon_drag_index == UINT32_MAX) reload_desktop_files();
        }
        if (++settings_poll_frames >= 30u &&
            desktop_icon_drag_index == UINT32_MAX) {
            settings_poll_frames = 0;
            load_desktop_settings();
        }
        display_tick(settings_poll_frames == 0u);
        debug_lap(PROFILE_SETTINGS);
        browser_drain_events();
        browser_render();
        status_message_tick();
        debug_lap(PROFILE_FILES);
        uint64_t count = mos_window_list(windows, MAX_WINDOWS);
        if (count > MAX_WINDOWS) {
            strcpy(status_message, "Unable to enumerate windows");
            count = 0;
        }
        remove_missing_cache(windows, count);
        sync_window_modes(windows, count);
        focused_id = 0;
        /* First, so that a new window keeps the focus it is given below when
         * the old one comes after it in the list. */
        for (uint64_t i = 0; i < count; i++)
            if (windows[i].flags & SYSCALL_WINDOW_FOCUSED)
                focused_id = windows[i].id;
        for (uint64_t i = 0; i < count; i++) {
            cached_window_t* entry = cache_for(windows[i].id);
            /* A window that has just appeared takes the keyboard focus. */
            if (entry && !entry->announced) {
                entry->announced = true;
                /* Programs count from the corner of the main screen. */
                if (windows[i].id != browser_window_id &&
                    window_mode(&windows[i]) == MODE_NORMAL) {
                    windows[i].x += desk.left;
                    windows[i].y += desk.top;
                    if (desk.left || desk.top)
                        mos_window_set_bounds(windows[i].id,
                            (uint32_t)windows[i].x, (uint32_t)windows[i].y,
                            windows[i].width, windows[i].height);
                }
                fit_new_window(&windows[i]);
                if (windows[i].flags & SYSCALL_WINDOW_VISIBLE)
                    focus_window(&windows[i]);
            }
            refresh_window_icon(entry, refresh_icons);
            use_program_icon(entry, windows[i].owner_pid);
            /* Closed or resized since the list was read: the next frame has
             * it right. Only a window that keeps failing is worth a word. */
            if (entry && refresh_frame(entry, &windows[i]))
                entry->read_failures = 0;
            else if (entry && ++entry->read_failures == 30u)
                strcpy(status_message, "Unable to read a window surface");
        }
        focus_history_tick(windows, count);
        switcher_tick(windows, count);
        debug_lap(PROFILE_WINDOWS);

        uint64_t event_count = mos_input_read(input, 32, 0, NULL);
        if (event_count <= 32) {
            for (uint64_t i = 0; i < event_count; i++)
                route_input(&input[i], windows, count);
        } else if (event_count != SYS_ERR_AGAIN) {
            strcpy(status_message, "Input read failed");
        }
        key_repeat_tick();
        crash_tick();
        debug_lap(PROFILE_INPUT);
        update_cursor_appearance(windows, count);
        update_hover(windows, count);
        update_clock();
        debug_lap(PROFILE_POINTER);
        render(windows, count);
        /* Sleep to the next frame boundary rather than a fixed 16 ms, so
         * the time a frame took to draw comes out of its own wait. */
        uint64_t now_ms = mos_syscall1(SYS_UPTIME, 0);
        frame_due_thirds += FRAME_INTERVAL_THIRDS;
        uint64_t frame_due_ms = frame_due_thirds / 3u;
        if (frame_due_ms <= now_ms) {
            /* Late: start counting again from now. */
            frame_due_thirds = now_ms * 3u;
            mos_sleep(1);
        } else {
            mos_sleep(frame_due_ms - now_ms);
        }
        debug_lap(PROFILE_SLEEP);
        debug_frame_end();
    }
}