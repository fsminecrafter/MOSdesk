/* The screens: which there are, how they make one desktop, drawing at 200 %,
 * and changing the resolution or the refresh rate.
 *
 * `display` is the size of the whole desktop, `screens` where each screen is
 * on it (wm_screens.h). A screen at 200 % takes half as much of the desktop
 * as it has pixels, and shows each one as 2 x 2. In the kernel the screens
 * stand side by side in their own pixels; only this file knows that.
 *
 * Settings > Display writes where the screens go and asks for a mode with
 * display_request in the settings. Only mosWM owns the screens, so it does
 * the work: at once where the graphics driver can switch, with 15 seconds to
 * say "Keep"; elsewhere for the next start, which then asks the same question
 * (SYS_DISPLAY, syscall.h).
 *
 * Part of main.c, which includes it. */

#define SCALE_ROWS 32u
#define DISPLAY_KEEP_MS 15000u

static uint32_t* scale_rows;                    /* SCALE_ROWS screen rows */

typedef struct { uint32_t width, height, refresh_mhz; } display_mode_t;
/* The mode each screen should have; 0 x 0 is its own. */
static display_mode_t display_modes[MOSDESK_DISPLAYS_MAX];
static bool display_modes_read;
static uint64_t display_setup;                  /* what display_open() used */
static uint64_t display_changes;

/* ------------------------------------------------------------ presenting */

/* The part of an area of the desktop that a screen shows. */
static bool screen_part(const screen_t* screen, rect_t* area) {
    if (area->left < screen->area.left) area->left = screen->area.left;
    if (area->top < screen->area.top) area->top = screen->area.top;
    if (area->right > screen->area.right) area->right = screen->area.right;
    if (area->bottom > screen->area.bottom) area->bottom = screen->area.bottom;
    return area->left < area->right && area->top < area->bottom;
}

/* `from` is the top left pixel; (x, y) are the kernel's coordinates. */
static bool blit_twice(const uint32_t* from, uint32_t stride, int32_t width,
                       int32_t height, int32_t x, int32_t y) {
    uint32_t wide = (uint32_t)width * 2u;
    for (int32_t done = 0; done < height;) {
        int32_t some = height - done;
        if (some > (int32_t)SCALE_ROWS / 2) some = (int32_t)SCALE_ROWS / 2;
        for (int32_t row = 0; row < some; row++) {
            const uint32_t* source = from + (size_t)(done + row) * stride;
            uint32_t* to = scale_rows + (size_t)row * 2u * wide;
            for (int32_t i = 0; i < width; i++) {
                to[2 * i] = source[i];
                to[2 * i + 1] = source[i];
            }
            copy_pixels(to + wide, to, wide);
        }
        if (mos_graphics_blit_surface(scale_rows, wide, (uint32_t)some * 2u,
                wide * sizeof(uint32_t), 0, 0, (int32_t)wide, some * 2, x,
                y + done * 2, SYS_GRAPHICS_BLIT_OPAQUE) != SYS_SUCCESS)
            return false;
        done += some;
    }
    return true;
}

/* A part of a surface goes to (dx, dy) on the desktop. */
static bool screen_blit(const uint32_t* pixels, uint32_t stride,
                        uint32_t rows, int32_t sx, int32_t sy, int32_t width,
                        int32_t height, int32_t dx, int32_t dy) {
    bool ok = true;
    for (uint32_t i = 0; i < screen_count; i++) {
        const screen_t* screen = &screens[i];
        rect_t part = {dx, dy, dx + width, dy + height};
        if (!screen_part(screen, &part)) continue;
        int32_t from_x = sx + part.left - dx, from_y = sy + part.top - dy;
        int32_t w = part.right - part.left, h = part.bottom - part.top;
        int32_t scale = (int32_t)screen->scale;
        int32_t x = screen->at_x + (part.left - screen->area.left) * scale;
        int32_t y = screen->at_y + (part.top - screen->area.top) * scale;
        if (scale == 1)
            ok = mos_graphics_blit_surface(pixels, stride, rows,
                stride * sizeof(uint32_t), from_x, from_y, w, h, x, y,
                SYS_GRAPHICS_BLIT_OPAQUE) == SYS_SUCCESS && ok;
        else
            ok = blit_twice(pixels + (size_t)from_y * stride +
                                (uint32_t)from_x, stride, w, h, x, y) && ok;
    }
    return ok;
}

static bool screen_present(int32_t x, int32_t y, int32_t width,
                           int32_t height) {
    bool ok = true;
    for (uint32_t i = 0; i < screen_count; i++) {
        const screen_t* screen = &screens[i];
        rect_t part = {x, y, x + width, y + height};
        if (!screen_part(screen, &part)) continue;
        int32_t scale = (int32_t)screen->scale;
        ok = mos_graphics_present(
            screen->at_x + (part.left - screen->area.left) * scale,
            screen->at_y + (part.top - screen->area.top) * scale,
            (part.right - part.left) * scale,
            (part.bottom - part.top) * scale) == SYS_SUCCESS && ok;
    }
    return ok;
}

/* ------------------------------------------------- the screens there are */

static uint32_t display_known(void) {
    uint32_t count = mos_display_count();
    if (!count) return 1u;              /* an older kernel */
    return count < MOSDESK_DISPLAYS_MAX ? count : MOSDESK_DISPLAYS_MAX;
}

/* What Settings chose about the screens: when it changes, or a screen comes,
 * display_open() has to run again. */
static uint64_t display_wish(void) {
    uint64_t hash = hash_u64(0xCBF29CE484222325ull,
                             desktop_settings.display_main);
    for (uint32_t i = 0; i < MOSDESK_DISPLAYS_MAX; i++) {
        hash = hash_u64(hash, desktop_settings.displays[i].place);
        hash = hash_bytes(hash, desktop_settings.displays[i].name,
                          sizeof(desktop_settings.displays[i].name));
    }
    return hash_u64(hash, desktop_settings.display_scale);
}

static bool display_mode_is(const syscall_display_info_t* info,
                            const display_mode_t* mode) {
    return info->width == mode->width && info->height == mode->height &&
           (!mode->refresh_mhz || !info->refresh_mhz ||
            info->refresh_mhz == mode->refresh_mhz);
}

/* Reads a screen, giving it the mode it should have first. */
static bool display_prepare(uint32_t display, syscall_display_info_t* info) {
    if (mos_display_info(display, info) != SYS_SUCCESS) return false;
    const display_mode_t* mode = &display_modes[display];
    if (!(info->flags & SYS_DISPLAY_CAN_SWITCH)) return info->width != 0u;
    if (info->width && (!mode->width || display_mode_is(info, mode)))
        return true;
    if (mos_display_set_mode(display, mode->width, mode->height,
                             mode->refresh_mhz, SYS_DISPLAY_SET_NOW) !=
            SYS_SUCCESS &&
        !info->width)
        mos_display_set(display, 0, 0, SYS_DISPLAY_SET_NOW);
    return mos_display_info(display, info) == SYS_SUCCESS && info->width;
}

static uint32_t display_scale_of(uint32_t width, uint32_t height) {
    return mosdesk_display_scale(desktop_settings.display_scale, width,
                                 height);
}

/* Fills `list` with the screens to use, the main one first, and tells the
 * kernel where they are. With `alone` that is the first screen only. */
static uint32_t display_collect(screen_t* list, bool alone) {
    static syscall_display_info_t info[MOSDESK_DISPLAYS_MAX];
    syscall_display_place_t places[MOSDESK_DISPLAYS_MAX];
    memset(places, 0, sizeof(places));
    uint32_t known = alone ? 1u : display_known(), count = 0;
    if (known > 1u) {
        bool there[MOSDESK_DISPLAYS_MAX] = {false};
        uint32_t place[MOSDESK_DISPLAYS_MAX] = {0};
        for (uint32_t i = 0; i < known; i++) {
            there[i] = mos_display_info(i, &info[i]) == SYS_SUCCESS;
            const mosdesk_display_t* entry = there[i] ? mosdesk_display_entry(
                &desktop_settings, i, info[i].name) : NULL;
            if (entry) place[i] = entry->place;
            if (!display_modes_read) {
                if (entry && i)
                    display_modes[i] = (display_mode_t){entry->width,
                        entry->height, entry->refresh_mhz};
                else if (!i && there[0])
                    display_modes[0] = (display_mode_t){info[0].width,
                        info[0].height, info[0].refresh_mhz};
            }
        }
        display_modes_read = true;
        uint32_t main = desktop_settings.display_main;
        if (main >= known || !there[main] ||
            !display_prepare(main, &info[main])) {
            main = 0;
            if (!there[0] || !display_prepare(0, &info[0])) return 0;
        }
        int32_t at = 0;
        uint32_t used = 0;
        for (uint32_t n = 0; n < known; n++) {
            /* the main screen first, then the others by number */
            uint32_t i = n == 0 ? main : n <= main ? n - 1u : n;
            if (!there[i]) continue;
            bool off = place[i] == MOSDESK_PLACE_OFF && i != main;
            if (off && i) continue;     /* screen 0 is always on */
            if (i != main && place[i] == MOSDESK_PLACE_SAME) {
                display_mode_t same = {info[main].width, info[main].height, 0};
                if (display_mode_is(&info[i], &same) ||
                    (mos_display_set(i, same.width, same.height,
                                     SYS_DISPLAY_SET_NOW) == SYS_SUCCESS)) {
                    places[used++] = (syscall_display_place_t){
                        .display = i, .x = list[0].at_x, .y = list[0].at_y};
                    continue;
                }
            }
            if (i != main && !display_prepare(i, &info[i])) continue;
            list[count] = (screen_t){
                .display = i, .place = place[i], .width = info[i].width,
                .height = info[i].height,
                .scale = display_scale_of(info[i].width, info[i].height),
                .at_x = at};
            places[used++] = (syscall_display_place_t){.display = i, .x = at};
            at += (int32_t)info[i].width;
            count++;
        }
        if (mos_display_layout(places, used) == SYS_SUCCESS) return count;
    }
    /* One screen, as it is. */
    mos_display_layout(places, 0);
    syscall_graphics_info_t screen;
    if (mos_graphics_info(&screen) != SYS_SUCCESS) return 0;
    list[0] = (screen_t){.width = screen.width, .height = screen.height,
        .scale = display_scale_of(screen.width, screen.height)};
    return 1u;
}

/* ------------------------------------------------------------ the buffers */

/* Allocates everything that depends on the size of the desktop. False, with
 * the buffers as they were, when that does not work. */
static bool display_use(const screen_t* list, uint32_t count, uint32_t width,
                        uint32_t height) {
    if (list[0].width / list[0].scale < 320u ||
        list[0].height / list[0].scale < TASKBAR_HEIGHT + 120u ||
        (size_t)width > SIZE_MAX / height / sizeof(uint32_t))
        return false;
    size_t bytes = (size_t)width * height * sizeof(uint32_t);
    uint32_t widest = 0;
    for (uint32_t i = 0; i < count; i++)
        if (list[i].scale > 1u && list[i].width > widest)
            widest = list[i].width;
    uint32_t* new_canvas = wm_malloc(bytes);
    uint32_t* new_rows = widest
        ? wm_malloc((size_t)widest * SCALE_ROWS * sizeof(uint32_t)) : NULL;
    if (!new_canvas || (widest && !new_rows)) {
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
    memset(canvas, 0, bytes);           /* the corners no screen shows */
    scale_rows = new_rows;
    glass_source = NULL;
    anim_columns = NULL;
    /* Without these two mosWM still works, it only draws more. */
    wallpaper = wm_malloc(bytes);
    desktop_layer = wallpaper ? wm_malloc(bytes) : NULL;

    /* The pointer stays on its screen, at the same place of it. */
    rect_t from = {0};
    const screen_t* to = &list[0];
    if (screen_count) {
        const screen_t* on = screen_at(cursor_x, cursor_y);
        from = on->area;
        for (uint32_t i = 0; i < count; i++)
            if (list[i].display == on->display) to = &list[i];
    }
    int32_t to_w = to->area.right - to->area.left;
    int32_t to_h = to->area.bottom - to->area.top;
    if (from.right) {
        cursor_x = to->area.left + (int32_t)((int64_t)(cursor_x - from.left) *
                       to_w / (from.right - from.left));
        cursor_y = to->area.top + (int32_t)((int64_t)(cursor_y - from.top) *
                       to_h / (from.bottom - from.top));
    } else {
        cursor_x = to->area.left + to_w / 2;
        cursor_y = to->area.top + to_h / 2;
    }
    memcpy(screens, list, count * sizeof(screens[0]));
    screen_count = count;
    desk = screens[0].area;
    screens_keep(&cursor_x, &cursor_y);
    display.width = width;
    display.height = height;
    painted_wallpaper_style = UINT32_MAX;
    glass_generation = UINT32_MAX;
    desktop_layer_signature = 0;
    scene_valid = false;
    cursor_drawn = false;
    return true;
}

/* Looks at the screens and makes the desktop. */
static bool display_open(void) {
    syscall_graphics_info_t info;
    if (mos_graphics_info(&info) != SYS_SUCCESS ||
        info.pixel_format != SYS_GRAPHICS_PIXEL_FORMAT_ARGB8888)
        return false;
    display_setup = display_wish();
    display_changes = mos_display_changes();
    for (uint32_t alone = 0; alone < 2u; alone++) {
        screen_t list[MOSDESK_DISPLAYS_MAX];
        uint32_t width, height;
        uint32_t count = display_collect(list, alone != 0u);
        if (!count) continue;
        screens_arrange(list, count, &width, &height);
        if (display_use(list, count, width, height)) return true;
        if (count == 1u) break;         /* no memory for less either */
    }
    return false;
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

/* After the desktop changed from the `old` screens: windows stay on the
 * screen they were on. Those that fill it fill it again, the others are
 * moved (and shrunk, if they must be) onto a screen. `back` puts them where display_remember_windows() saw them. */
static void display_fit_windows(const screen_t* old, uint32_t old_count,
                                bool back) {
    static syscall_window_info_t windows[MAX_WINDOWS];
    uint64_t count = mos_window_list(windows, MAX_WINDOWS);
    if (count > MAX_WINDOWS) return;
    for (uint64_t i = 0; i < count; i++) {
        syscall_window_info_t* info = &windows[i];
        cached_window_t* entry = cache_for(info->id);
        uint32_t mode = window_mode(info);
        /* The screen the middle of the window was on: where is it now? */
        const screen_t* to = &screens[0];
        int32_t least = INT32_MAX, by_x = 0, by_y = 0;
        for (uint32_t k = 0; k < old_count; k++) {
            int32_t x = (int32_t)info->x + (int32_t)info->width / 2;
            int32_t y = (int32_t)info->y + (int32_t)info->height / 2;
            int32_t from_x = x, from_y = y;
            rect_nearest(&old[k].area, &x, &y);
            int32_t away = (x > from_x ? x - from_x : from_x - x) +
                           (y > from_y ? y - from_y : from_y - y);
            if (away >= least) continue;
            least = away;
            to = &screens[0];
            for (uint32_t n = 0; n < screen_count; n++)
                if (screens[n].display == old[k].display) to = &screens[n];
            by_x = to->area.left - old[k].area.left;
            by_y = to->area.top - old[k].area.top;
        }
        if (by_x || by_y) {
            int32_t x = (int32_t)info->x + by_x, y = (int32_t)info->y + by_y;
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (mos_window_set_bounds(info->id, (uint32_t)x, (uint32_t)y,
                                      info->width, info->height) ==
                SYS_SUCCESS) {
                info->x = x;
                info->y = y;
            }
            if (entry && entry->saved_width) {
                x = (int32_t)entry->saved_x + by_x;
                y = (int32_t)entry->saved_y + by_y;
                entry->saved_x = x < 0 ? 0u : (uint32_t)x;
                entry->saved_y = y < 0 ? 0u : (uint32_t)y;
            }
        }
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

/* The screens changed, or what Settings says about them. */
static bool display_reopen(bool back) {
    screen_t old[MOSDESK_DISPLAYS_MAX];
    uint32_t old_count = screen_count;
    memcpy(old, screens, sizeof(old));
    if (!display_open()) return false;
    menu_open = false;
    start_menu_open = false;
    sound_menu_open = false;
    net_menu_open = false;
    dragging_id = 0;
    desktop_icon_drag_index = UINT32_MAX;
    display_fit_windows(old, old_count, back);
    return true;
}

/* ------------------------------------------------------------ the question */

typedef enum {
    DISPLAY_ASK_KEEP,       /* tried out now: goes back by itself */
    DISPLAY_ASK_KEEP_BOOT,  /* tried out by this start */
    DISPLAY_ASK_RESTART,    /* saved for the next start */
    DISPLAY_ASK_DRIVER      /* the graphics card's own driver, used for the
                               first time: without a yes the kernel restarts
                               the PC */
} display_question_t;

static display_question_t display_question;
static uint64_t display_until;                  /* DISPLAY_ASK_KEEP */
static uint32_t display_asked;                  /* the screen it is about */
static display_mode_t display_old;              /* its mode before */
static display_mode_t display_old_wish;
static display_mode_t display_new;              /* 0 x 0 = automatic */

static void display_mode_text(char* text, size_t size, const char* before,
                              const display_mode_t* mode) {
    text[0] = '\0';
    net_append(text, size, before);
    if (mode->width) {
        net_append_uint(text, size, mode->width);
        net_append(text, size, " x ");
        net_append_uint(text, size, mode->height);
        if (mode->refresh_mhz) {
            net_append(text, size, " at ");
            net_append_uint(text, size, (mode->refresh_mhz + 500u) / 1000u);
            net_append(text, size, " Hz");
        }
        net_append(text, size, ".");
    } else {
        net_append(text, size, "the screen's own resolution.");
    }
}

static void display_ask(display_question_t question) {
    char text[BROWSER_PATH_SIZE], before[64];
    display_question = question;
    if (question == DISPLAY_ASK_RESTART) {
        display_mode_text(text, sizeof(text), "The next start uses ",
                          &display_new);
    } else if (question == DISPLAY_ASK_DRIVER) {
        strcpy(text, "The graphics card's own display driver is on.");
    } else {
        syscall_display_info_t info;
        display_mode_t now = display_new;
        strcpy(before, "The screen now shows ");
        if (mos_display_info(display_asked, &info) == SYS_SUCCESS) {
            now = (display_mode_t){info.width, info.height, info.refresh_mhz};
            if (screen_count > 1u && info.name[0]) {
                before[0] = '\0';
                net_append(before, sizeof(before), info.name);
                net_append(before, sizeof(before), " now shows ");
            }
        }
        display_mode_text(text, sizeof(text), before, &now);
    }
    if (dialog_kind != DIALOG_NONE) close_dialog();
    open_dialog(DIALOG_DISPLAY, text,
        question == DISPLAY_ASK_KEEP || question == DISPLAY_ASK_DRIVER ? ""
        : question == DISPLAY_ASK_KEEP_BOOT
            ? "Otherwise the next start uses the screen's own."
            : "That start asks whether to keep it.");
}

/* Remembers the mode that was kept. The kernel does it for screen 0. */
static bool display_save_mode(void) {
    syscall_display_info_t info;
    if (mos_display_info(display_asked, &info) != SYS_SUCCESS) return false;
    if (!display_asked)
        return !(info.flags & SYS_DISPLAY_CAN_SAVE) ||
                                /* started from the ISO: until shutdown */
               mos_display_set_mode(0, display_new.width, display_new.height,
                   display_new.refresh_mhz, SYS_DISPLAY_SET_SAVE) ==
                   SYS_SUCCESS;
    /* Read fresh, so nothing Settings just saved is lost. */
    mosdesk_settings_t settings = mosdesk_settings_load();
    mosdesk_display_t* entry = mosdesk_display_claim(&settings, display_asked,
                                                     info.name);
    if (!entry) return false;
    entry->width = display_new.width;
    entry->height = display_new.height;
    entry->refresh_mhz = display_new.refresh_mhz;
    if (!mosdesk_settings_save(&settings)) return false;
    desktop_settings = settings;
    display_setup = display_wish();     /* the places are the same */
    return true;
}

/* Back to the mode before the question. */
static bool display_undo(void) {
    display_modes[display_asked] = display_old_wish;
    return mos_display_set_mode(display_asked, display_old.width,
                                display_old.height, display_old.refresh_mhz,
                                SYS_DISPLAY_SET_NOW) == SYS_SUCCESS;
}

static void display_answer(bool yes) {
    dialog_kind = DIALOG_NONE;
    if (display_question == DISPLAY_ASK_RESTART) {
        if (yes) run_menu_action(MENU_ACTION_RESTART);
        return;
    }
    /* Whoever says yes sees a picture. Nothing happens without a trial. */
    if (yes) mos_display_set(0, 0, 0, SYS_DISPLAY_SET_DRIVER);
    if (display_question == DISPLAY_ASK_DRIVER) {
        if (!yes) run_menu_action(MENU_ACTION_RESTART);
    } else if (yes) {
        if (!display_save_mode())
            open_note(false, "The resolution could not be saved.", true);
    } else if (display_question == DISPLAY_ASK_KEEP) {
        if (!display_undo() | !display_reopen(true))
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
        : display_question == DISPLAY_ASK_DRIVER ? "Keep this driver?"
                                    : "Keep this setting?",
            0xFF273640u, 0, 2);
    wm_text(x + 24, y + 68, dialog_path, 0xFF34434Cu, 0, 1);
    wm_text(x + 24, y + 92, dialog_text, 0xFF667680u, 0, 1);
    int32_t button_y = y + height - 52;
    int32_t confirm_x = x + width - 24 - 112;
    draw_dialog_button(confirm_x - 110, button_y, 100, 34,
                       restart ? "Later"
                       : display_question == DISPLAY_ASK_DRIVER ? "Restart"
                                                                : "Go back",
                       false, false, false);
    draw_dialog_button(confirm_x, button_y, 112, 34,
                       restart ? "Restart" : "Keep", true, false, false);
}

/* ------------------------------------------------------------ the requests */

static void display_request(uint32_t which, const display_mode_t* mode) {
    syscall_display_info_t info;
    if (which >= MOSDESK_DISPLAYS_MAX ||
        mos_display_info(which, &info) != SYS_SUCCESS) {
        open_note(false, "The resolution cannot be changed here.", true);
        return;
    }
    display_asked = which;
    display_new = *mode;
    if (!(info.flags & SYS_DISPLAY_CAN_SWITCH)) {
        if (!(info.flags & SYS_DISPLAY_CAN_SAVE)) {
            open_note(false, "Install Minimal-OS to change the resolution.",
                      true);
        } else if (mos_display_set(0, mode->width, mode->height,
                       SYS_DISPLAY_SET_SAVE |
                       (mode->width ? SYS_DISPLAY_SET_TRIAL : 0u)) !=
                   SYS_SUCCESS) {
            open_note(false, "The resolution could not be saved.", true);
        } else {
            display_ask(DISPLAY_ASK_RESTART);
        }
        return;
    }
    display_old = (display_mode_t){info.width, info.height, info.refresh_mhz};
    display_old_wish = display_modes[which];
    display_remember_windows();
    uint64_t result = mos_display_set_mode(which, mode->width, mode->height,
                                           mode->refresh_mhz,
                                           SYS_DISPLAY_SET_NOW);
    if (result != SYS_SUCCESS) {
        open_note(false, result == SYS_ERR_AGAIN
            ? "Close the programs that use 3D, then try again."
            : "The screen does not take this resolution.", true);
        return;
    }
    display_modes[which] = *mode;
    if (!display_reopen(false)) {
        display_undo();
        display_reopen(true);
        scene_valid = false;
        open_note(false, "There is not enough memory for this resolution.",
                  true);
        return;
    }
    display_until = mos_syscall1(SYS_UPTIME, 0) + DISPLAY_KEEP_MS;
    display_question = DISPLAY_ASK_KEEP;
    if (mos_display_info(which, &info) == SYS_SUCCESS &&
        info.width == display_old.width && info.height == display_old.height &&
        info.refresh_mhz == display_old.refresh_mhz)
        display_answer(true);       /* nothing to see: only remember it */
    else
        display_ask(DISPLAY_ASK_KEEP);
}

static void display_count_down(const char* before, uint64_t left_ms) {
    strcpy(dialog_text, before);
    net_append_uint(dialog_text, sizeof(dialog_text),
                    (uint32_t)((left_ms + 999u) / 1000u));
    net_append(dialog_text, sizeof(dialog_text), " s.");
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
        display_count_down("It goes back by itself in ", display_until - now);
    }
    if (!poll) return;
    if (display_wish() != display_setup ||
        mos_display_changes() != display_changes)
        display_reopen(false);
    syscall_display_info_t first;
    if (auth_state == AUTH_NONE &&
        mos_display_info(0, &first) == SYS_SUCCESS) {
        const bool trial = (first.flags & SYS_DISPLAY_DRIVER_TRIAL) != 0;
        const bool asked = dialog_kind == DIALOG_DISPLAY &&
                           display_question == DISPLAY_ASK_DRIVER;
        if (trial && dialog_kind == DIALOG_NONE)
            display_ask(DISPLAY_ASK_DRIVER);
        if (trial && dialog_kind == DIALOG_DISPLAY &&
            display_question == DISPLAY_ASK_DRIVER)
            display_count_down("Without an answer the PC restarts without it "
                               "in ", first.trial_ms);
        else if (asked && !trial)
            close_dialog();                 /* answered in the terminal */
    }
    if (auth_state != AUTH_NONE || dialog_kind != DIALOG_NONE) return;
    if (!start_checked) {
        start_checked = true;
        request_seen = desktop_settings.display_request;    /* an old one */
        syscall_display_info_t info;
        if (mos_display_info(0, &info) == SYS_SUCCESS &&
            (info.flags & SYS_DISPLAY_ON_TRIAL)) {
            if (info.width == info.wanted_width &&
                info.height == info.wanted_height) {
                display_asked = 0;
                display_new = (display_mode_t){info.wanted_width,
                                               info.wanted_height, 0};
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
        const display_mode_t mode = {
            desktop_settings.display_request_width,
            desktop_settings.display_request_height,
            desktop_settings.display_request_refresh};
        display_request(desktop_settings.display_request_display, &mode);
    }
}
