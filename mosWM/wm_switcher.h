/* Alt+Tab: the open windows, the one used last first, in a panel in the
 * middle of the screen. Tab goes on, Shift+Tab goes back, letting go of Alt
 * switches and Esc does not. Part of main.c, which includes it. */

#define SWITCHER_TILE 72
#define SWITCHER_PAD 16
#define SWITCHER_TITLE 34

static bool switcher_open;
static uint32_t switcher_ids[MAX_WINDOWS];
static uint32_t switcher_count;
static uint32_t switcher_at;

static void switcher_grid(int32_t* x, int32_t* y, int32_t* width,
                          int32_t* height, int32_t* columns) {
    int32_t most = ((int32_t)display.width - 48 - 2 * SWITCHER_PAD) /
                   SWITCHER_TILE;
    int32_t count = switcher_count ? (int32_t)switcher_count : 1;
    *columns = count < most ? count : most;
    int32_t rows = (count + *columns - 1) / *columns;
    *width = *columns * SWITCHER_TILE + 2 * SWITCHER_PAD;
    if (*width < 280) *width = 280;
    *height = rows * SWITCHER_TILE + 2 * SWITCHER_PAD + SWITCHER_TITLE;
    *x = ((int32_t)display.width - *width) / 2;
    *y = ((int32_t)display.height - *height) / 2;
}

static void switcher_tile(uint32_t index, int32_t* tile_x, int32_t* tile_y) {
    int32_t x, y, width, height, columns;
    switcher_grid(&x, &y, &width, &height, &columns);
    *tile_x = x + (width - columns * SWITCHER_TILE) / 2 +
              (int32_t)index % columns * SWITCHER_TILE;
    *tile_y = y + SWITCHER_PAD + (int32_t)index / columns * SWITCHER_TILE;
}

static uint32_t switcher_tile_at(int32_t px, int32_t py) {
    for (uint32_t i = 0; i < switcher_count; i++) {
        int32_t x, y;
        switcher_tile(i, &x, &y);
        if (px >= x && px < x + SWITCHER_TILE && py >= y &&
            py < y + SWITCHER_TILE)
            return i;
    }
    return UINT32_MAX;
}

static bool switcher_has(uint32_t id) {
    for (uint32_t i = 0; i < switcher_count; i++)
        if (switcher_ids[i] == id) return true;
    return false;
}

static void switcher_step(const syscall_window_info_t* windows,
                          uint64_t count, bool back) {
    if (!switcher_open) {
        switcher_count = 0;
        for (uint32_t h = 0; h < MAX_WINDOWS; h++)
            for (uint64_t i = 0; i < count; i++)
                if (focus_history[h] && windows[i].id == focus_history[h] &&
                    (windows[i].flags & SYSCALL_WINDOW_VISIBLE) &&
                    !switcher_has(windows[i].id))
                    switcher_ids[switcher_count++] = windows[i].id;
        for (uint64_t i = 0; i < count; i++)
            if ((windows[i].flags & SYSCALL_WINDOW_VISIBLE) &&
                !switcher_has(windows[i].id))
                switcher_ids[switcher_count++] = windows[i].id;
        if (!switcher_count) return;
        switcher_open = true;
        switcher_at = 0;
        menu_open = false;
        start_menu_open = false;
        sound_menu_open = false;
        net_menu_open = false;
        /* No window has the focus (all minimized): the first one is not
         * the current window, so it is the first choice. */
        if (!focused_id && !back) return;
    }
    switcher_at = (switcher_at + (back ? switcher_count - 1u : 1u)) %
                  switcher_count;
}

static void switcher_choose(syscall_window_info_t* windows, uint64_t count) {
    switcher_open = false;
    for (uint64_t i = 0; i < count; i++)
        if (windows[i].id == switcher_ids[switcher_at])
            activate_window(&windows[i]);
}

/* A window closed while the switcher is open. */
static void switcher_tick(const syscall_window_info_t* windows,
                          uint64_t count) {
    if (!switcher_open) return;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < switcher_count; i++) {
        bool found = false;
        for (uint64_t k = 0; k < count && !found; k++)
            found = windows[k].id == switcher_ids[i];
        if (found) switcher_ids[kept++] = switcher_ids[i];
        else if (i < switcher_at) switcher_at--;
    }
    switcher_count = kept;
    if (switcher_at >= kept) switcher_at = 0;
    if (!kept) switcher_open = false;
}

static uint64_t switcher_signature(void) {
    uint64_t hash = hash_u64(0xCBF29CE484222325ull, switcher_open);
    if (!switcher_open) return hash;
    hash = hash_u64(hash, switcher_at);
    return hash_bytes(hash, switcher_ids,
                      switcher_count * sizeof(switcher_ids[0]));
}

static rect_t switcher_area(void) {
    if (!switcher_open) return (rect_t){0};
    int32_t x, y, width, height, columns;
    switcher_grid(&x, &y, &width, &height, &columns);
    return (rect_t){x - 6, y - 4, x + width + 6, y + height + 12};
}

static void draw_switcher(const syscall_window_info_t* windows,
                          uint64_t count) {
    if (!switcher_open) return;
    int32_t x, y, width, height, columns;
    switcher_grid(&x, &y, &width, &height, &columns);
    bool aero = ui_style == MOSDESK_UI_STYLE_AERO;
    uint32_t accent = 0xFF000000u | (accent_color & 0x00FFFFFFu);
    if (aero) {
        glass_rounded(x, y, width, height, 8u, accent, 0x80u, 0x50u, 30,
                      NULL);
        stroke_rounded_rect(x, y, width, height, 8u, 0xC0102030u);
        stroke_rounded_rect(x + 1, y + 1, width - 2, height - 2, 7u,
                            0x70FFFFFFu);
    } else if (liquid_style()) {
        liquid_menu(x, y, width, height, 18);
    } else {
        fill_rounded_rect(x - 5, y - 3, width + 10, height + 10, 12,
                          0x2E000000u);
        fill_rounded_rect(x, y, width, height, 10, 0xFF3A4249u);
        fill_rounded_rect(x + 1, y + 1, width - 2, height - 2, 9,
                          0xFF1F2428u);
    }
    for (uint32_t i = 0; i < switcher_count; i++) {
        const syscall_window_info_t* info = NULL;
        for (uint64_t k = 0; k < count && !info; k++)
            if (windows[k].id == switcher_ids[i]) info = &windows[k];
        if (!info) continue;
        int32_t tx, ty;
        switcher_tile(i, &tx, &ty);
        if (i == switcher_at) {
            fill_rounded_rect(tx + 2, ty + 2, SWITCHER_TILE - 4,
                              SWITCHER_TILE - 4, 8,
                              0x60000000u | (accent & 0x00FFFFFFu));
            stroke_rounded_rect(tx + 2, ty + 2, SWITCHER_TILE - 4,
                                SWITCHER_TILE - 4, 8, accent);
            char title[SYSCALL_WINDOW_MAX_TITLE];
            fit_text_px(title, sizeof(title), info->title, width - 32, 2u);
            wm_text(x + (width - (int32_t)moswm_text_width(title, 2u)) / 2,
                    y + height - SWITCHER_TITLE - 2, title, 0xFFF2F6F9u,
                    aero ? 0xA0000000u : 0u, 2u);
        }
        draw_window_icon(info, tx + (SWITCHER_TILE - 40) / 2,
                         ty + (SWITCHER_TILE - 40) / 2, 40u);
    }
}
