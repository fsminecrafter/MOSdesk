/* The screen: its size, drawing at 200 %, and changing the resolution.
 *
 * `display` is the size mosWM and every window work with. At 200 % that is
 * half of the screen's own size, and each pixel is shown as 2 x 2.
 *
 * Settings > Display asks for a resolution with display_request in the
 * settings. Only mosWM owns the screen, so it does the work: in QEMU at once, with 15 seconds to say "Keep"; elsewhere for the
 * next start, which then asks the same question (SYS_DISPLAY, syscall.h).
 *
 * Part of main.c, which includes it. */

#define SCALE_ROWS 32u
#define DISPLAY_KEEP_MS 15000u

static uint32_t screen_width, screen_height;    /* in the screen's pixels */
static uint32_t display_scale = 1u;             /* 1 or 2 */
static uint32_t* scale_rows;                    /* SCALE_ROWS screen rows */

/* ------------------------------------------------------------ presenting */

/* A part of a surface goes to (dx, dy), in `display` coordinates. */
static bool screen_blit(const uint32_t* pixels, uint32_t stride,
                        uint32_t rows, int32_t sx, int32_t sy, int32_t width,
                        int32_t height, int32_t dx, int32_t dy) {
    if (display_scale == 1u)
        return mos_graphics_blit_surface(pixels, stride, rows,
            stride * sizeof(uint32_t), sx, sy, width, height, dx, dy,
            SYS_GRAPHICS_BLIT_OPAQUE) == SYS_SUCCESS;
    if (width <= 0 || height <= 0) return true;
    uint32_t wide = (uint32_t)width * 2u;
    for (int32_t done = 0; done < height;) {
        int32_t some = height - done;
        if (some > (int32_t)SCALE_ROWS / 2) some = (int32_t)SCALE_ROWS / 2;
        for (int32_t row = 0; row < some; row++) {
            const uint32_t* from = pixels +
                (size_t)(sy + done + row) * stride + (uint32_t)sx;
            uint32_t* to = scale_rows + (size_t)row * 2u * wide;
            for (int32_t x = 0; x < width; x++) {
                to[2 * x] = from[x];
                to[2 * x + 1] = from[x];
            }
            copy_pixels(to + wide, to, wide);
        }
        if (mos_graphics_blit_surface(scale_rows, wide, (uint32_t)some * 2u,
                wide * sizeof(uint32_t), 0, 0, (int32_t)wide, some * 2,
                dx * 2, (dy + done) * 2, SYS_GRAPHICS_BLIT_OPAQUE) !=
            SYS_SUCCESS)
            return false;
        done += some;
    }
    return true;
}

static bool screen_present(int32_t x, int32_t y, int32_t width,
                           int32_t height) {
    int32_t s = (int32_t)display_scale;
    return mos_graphics_present(x * s, y * s, width * s, height * s) ==
           SYS_SUCCESS;
}

/* ------------------------------------------------------------ the buffers */

/* Reads the screen's size and allocates everything that depends on it.
 * False, with everything as it was, when that does not work. */
static bool display_open(void) {
    syscall_graphics_info_t info;
    if (mos_graphics_info(&info) != SYS_SUCCESS ||
        info.pixel_format != SYS_GRAPHICS_PIXEL_FORMAT_ARGB8888)
        return false;
    uint32_t scale = mosdesk_display_scale(desktop_settings.display_scale,
                                           info.width, info.height);
    uint32_t real_width = info.width, real_height = info.height;
    info.width /= scale;
    info.height /= scale;
    if (info.width < 320u || info.height < TASKBAR_HEIGHT + 120u ||
        (size_t)info.width > SIZE_MAX / info.height / sizeof(uint32_t))
        return false;
    size_t bytes = (size_t)info.width * info.height * sizeof(uint32_t);
    uint32_t* new_canvas = wm_malloc(bytes);
    uint32_t* new_rows = scale > 1u
        ? wm_malloc((size_t)real_width * SCALE_ROWS * sizeof(uint32_t))
        : NULL;
    if (!new_canvas || (scale > 1u && !new_rows)) {
        wm_free(new_canvas);
        wm_free(new_rows);
        return false;
    }
    wm_free(canvas);
    wm_free(scale_rows);
    wm_free(wallpaper);
    wm_free(desktop_layer);
    wm_free(glass_source);
    wm_free(anim_columns);
    canvas = new_canvas;
    scale_rows = new_rows;
    glass_source = NULL;
    anim_columns = NULL;
    /* Without these two mosWM still works, it only draws more. */
    wallpaper = wm_malloc(bytes);
    desktop_layer = wallpaper ? wm_malloc(bytes) : NULL;

    if (display.width) {
        cursor_x = (int32_t)((int64_t)cursor_x * info.width / display.width);
        cursor_y = (int32_t)((int64_t)cursor_y * info.height /
                             display.height);
    } else {
        cursor_x = (int32_t)(info.width / 2u);
        cursor_y = (int32_t)(info.height / 2u);
    }
    display = info;
    screen_width = real_width;
    screen_height = real_height;
    display_scale = scale;
    painted_wallpaper_style = UINT32_MAX;
    glass_generation = UINT32_MAX;
    desktop_layer_signature = 0;
    scene_valid = false;
    cursor_drawn = false;
    return true;
}

/* ------------------------------------------------------------ the windows */

typedef struct {
    uint32_t id, x, y, width, height;
} window_place_t;
/* Where the windows were before a resolution is tried out. */
static window_place_t display_places[MAX_WINDOWS];

static void display_remember_windows(void) {
    static syscall_window_info_t windows[MAX_WINDOWS];
    uint64_t count = mos_window_list(windows, MAX_WINDOWS);
    memset(display_places, 0, sizeof(display_places));
    for (uint64_t i = 0; i < count && i < MAX_WINDOWS; i++)
        if (window_mode(&windows[i]) == MODE_NORMAL)
            display_places[i] = (window_place_t){windows[i].id, windows[i].x,
                windows[i].y, windows[i].width, windows[i].height};
}

/* After the size changed: windows that fill the screen fill the new one, the
 * others are moved (and shrunk, if they must be) so that they can be
 * reached. `back` puts them where display_remember_windows() saw them. */
static void display_fit_windows(bool back) {
    static syscall_window_info_t windows[MAX_WINDOWS];
    uint64_t count = mos_window_list(windows, MAX_WINDOWS);
    if (count > MAX_WINDOWS) return;
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t* info = &windows[i];
        cached_window_t* entry = cache_for(info->id);
        uint32_t mode = window_mode(info);
        if (entry && (mode == MODE_MAXIMIZED || mode == MODE_FULLSCREEN)) {
            set_window_mode(info, entry, mode);
            continue;
        }
        for (uint32_t k = 0; back && k < MAX_WINDOWS; k++) {
            const window_place_t* place = &display_places[k];
            if (!place->id || place->id != info->id) continue;
            if (mos_window_set_bounds(info->id, place->x, place->y,
                    place->width, place->height) == SYS_SUCCESS) {
                info->x = place->x;
                info->y = place->y;
                info->width = place->width;
                info->height = place->height;
            }
        }
        fit_new_window(info);
    }
}

/* The screen has another size, or Settings another scale. */
static bool display_reopen(bool back) {
    if (!display_open()) return false;
    menu_open = false;
    start_menu_open = false;
    sound_menu_open = false;
    net_menu_open = false;
    dragging_id = 0;
    desktop_icon_drag_index = UINT32_MAX;
    display_fit_windows(back);
    return true;
}

/* ------------------------------------------------------------ the question */

typedef enum {
    DISPLAY_ASK_KEEP,       /* tried out now: goes back by itself */
    DISPLAY_ASK_KEEP_BOOT,  /* tried out by this start */
    DISPLAY_ASK_RESTART     /* saved for the next start */
} display_question_t;

static display_question_t display_question;
static uint64_t display_until;                  /* DISPLAY_ASK_KEEP */
static uint32_t display_old_width, display_old_height;
static uint32_t display_new_width, display_new_height;   /* 0 = automatic */

static void display_mode_text(char* text, size_t size, const char* before,
                              uint32_t width, uint32_t height) {
    text[0] = '\0';
    net_append(text, size, before);
    if (width) {
        net_append_uint(text, size, width);
        net_append(text, size, " x ");
        net_append_uint(text, size, height);
        net_append(text, size, ".");
    } else {
        net_append(text, size, "the screen's own resolution.");
    }
}

static void display_ask(display_question_t question) {
    char text[BROWSER_PATH_SIZE];
    display_question = question;
    if (question == DISPLAY_ASK_RESTART)
        display_mode_text(text, sizeof(text), "The next start uses ",
                          display_new_width, display_new_height);
    else
        display_mode_text(text, sizeof(text), "The screen now shows ",
                          screen_width, screen_height);
    if (dialog_kind != DIALOG_NONE) close_dialog();
    open_dialog(DIALOG_DISPLAY, text,
        question == DISPLAY_ASK_KEEP ? ""
        : question == DISPLAY_ASK_KEEP_BOOT
            ? "Otherwise the next start uses the screen's own."
            : "That start asks whether to keep it.");
}

static void display_answer(bool yes) {
    dialog_kind = DIALOG_NONE;
    if (display_question == DISPLAY_ASK_RESTART) {
        if (yes) run_menu_action(MENU_ACTION_RESTART);
        return;
    }
    if (yes) {
        syscall_display_info_t info;
        if (mos_display_info(0, &info) != SYS_SUCCESS ||
            !(info.flags & SYS_DISPLAY_CAN_SAVE))
            return;                 /* started from the ISO: until shutdown */
        if (mos_display_set(0, display_new_width, display_new_height,
                            SYS_DISPLAY_SET_SAVE) != SYS_SUCCESS)
            open_note(false, "The resolution could not be saved.", true);
        return;
    }
    if (display_question == DISPLAY_ASK_KEEP) {
        if (mos_display_set(0, display_old_width, display_old_height,
                            SYS_DISPLAY_SET_NOW) != SYS_SUCCESS ||
            !display_reopen(true))
            open_note(false, "The resolution could not be put back.", true);
    } else {
        mos_display_set(0, 0, 0, SYS_DISPLAY_SET_SAVE);
    }
}

static void draw_display_question(void) {
    int32_t x, y, width, height;
    dialog_bounds(&x, &y, &width, &height);
    draw_dialog_frame(x, y, width, height);
    wm_icon(x + 22, y + 18, MOSWM_ICON_DESKTOP, 28u);
    bool restart = display_question == DISPLAY_ASK_RESTART;
    wm_text(x + 62, y + 24, restart ? "Restart now?"
                                    : "Keep this resolution?",
            0xFF273640u, 0, 2);
    wm_text(x + 24, y + 68, dialog_path, 0xFF34434Cu, 0, 1);
    wm_text(x + 24, y + 92, dialog_text, 0xFF667680u, 0, 1);
    int32_t button_y = y + height - 52;
    int32_t confirm_x = x + width - 24 - 112;
    draw_dialog_button(confirm_x - 110, button_y, 100, 34,
                       restart ? "Later" : "Go back", false, false, false);
    draw_dialog_button(confirm_x, button_y, 112, 34,
                       restart ? "Restart" : "Keep", true, false, false);
}

/* ------------------------------------------------------------ the requests */

static void display_request(uint32_t width, uint32_t height) {
    syscall_display_info_t info;
    if (mos_display_info(0, &info) != SYS_SUCCESS) {
        open_note(false, "The resolution cannot be changed here.", true);
        return;
    }
    display_new_width = width;
    display_new_height = height;
    if (!(info.flags & SYS_DISPLAY_CAN_SWITCH)) {
        if (!(info.flags & SYS_DISPLAY_CAN_SAVE)) {
            open_note(false, "Install Minimal-OS to change the resolution.",
                      true);
        } else if (mos_display_set(0, width, height, SYS_DISPLAY_SET_SAVE |
                       (width ? SYS_DISPLAY_SET_TRIAL : 0u)) !=
                   SYS_SUCCESS) {
            open_note(false, "The resolution could not be saved.", true);
        } else {
            display_ask(DISPLAY_ASK_RESTART);
        }
        return;
    }
    display_old_width = info.width;
    display_old_height = info.height;
    display_remember_windows();
    uint64_t result = mos_display_set(0, width, height, SYS_DISPLAY_SET_NOW);
    if (result != SYS_SUCCESS) {
        open_note(false, result == SYS_ERR_AGAIN
            ? "Close the programs that use 3D, then try again."
            : "The screen does not take this resolution.", true);
        return;
    }
    if (!display_reopen(false)) {
        mos_display_set(0, display_old_width, display_old_height,
                        SYS_DISPLAY_SET_NOW);
        scene_valid = false;
        open_note(false, "There is not enough memory for this resolution.",
                  true);
        return;
    }
    display_until = mos_syscall1(SYS_UPTIME, 0) + DISPLAY_KEEP_MS;
    display_question = DISPLAY_ASK_KEEP;
    if (screen_width == display_old_width &&
        screen_height == display_old_height)
        display_answer(true);       /* nothing to see: only remember it */
    else
        display_ask(DISPLAY_ASK_KEEP);
}

/* Once a frame. `poll` is true about twice a second. */
static void display_tick(bool poll) {
    static bool start_checked;
    static uint32_t request_seen;
    if (dialog_kind == DIALOG_DISPLAY &&
        display_question == DISPLAY_ASK_KEEP) {
        uint64_t now = mos_syscall1(SYS_UPTIME, 0);
        if (now >= display_until) {
            display_answer(false);
            return;
        }
        strcpy(dialog_text, "It goes back by itself in ");
        net_append_uint(dialog_text, sizeof(dialog_text),
                        (uint32_t)((display_until - now + 999u) / 1000u));
        net_append(dialog_text, sizeof(dialog_text), " s.");
    }
    if (!poll) return;
    if (mosdesk_display_scale(desktop_settings.display_scale, screen_width,
                              screen_height) != display_scale)
        display_reopen(false);
    if (auth_state != AUTH_NONE || dialog_kind != DIALOG_NONE) return;
    if (!start_checked) {
        start_checked = true;
        request_seen = desktop_settings.display_request;    /* an old one */
        syscall_display_info_t info;
        if (mos_display_info(0, &info) == SYS_SUCCESS &&
            (info.flags & SYS_DISPLAY_ON_TRIAL)) {
            if (info.width == info.wanted_width &&
                info.height == info.wanted_height) {
                display_new_width = info.wanted_width;
                display_new_height = info.wanted_height;
                display_ask(DISPLAY_ASK_KEEP_BOOT);
            } else {
                mos_display_set(0, 0, 0, SYS_DISPLAY_SET_SAVE);
                open_note(false,
                          "The screen did not take the new resolution.",
                          true);
            }
            return;
        }
    }
    if (desktop_settings.display_request != request_seen) {
        request_seen = desktop_settings.display_request;
        display_request(desktop_settings.display_request_width,
                        desktop_settings.display_request_height);
    }
}
