/* Settings > Display: resolution, scale and what is known about the screen.
 * The resolution is asked for with display_request in the settings: mosWM
 * owns the screen, changes it, and shows the question whether to keep it.
 * Part of main.c, which includes it. */

#define DISPLAY_NOW_Y 62
#define DISPLAY_GRID_Y 124
#define DISPLAY_BUTTON_W 116
#define DISPLAY_PITCH_X 122
#define DISPLAY_PITCH_Y 38
#define DISPLAY_MODES_MAX 24u

static syscall_display_info_t display_info;
static syscall_display_mode_t display_modes[DISPLAY_MODES_MAX];
static uint32_t display_mode_count;
static bool display_known;
static uint32_t display_poll_frames;

/* True when something on the page changed. */
static bool display_refresh(void) {
    syscall_display_info_t info;
    bool known = mos_display_info(0, &info) == SYS_SUCCESS;
    if (known == display_known &&
        (!known || !memcmp(&info, &display_info, sizeof(info))))
        return false;
    display_known = known;
    if (known) {
        display_info = info;
        display_mode_count = mos_display_modes(0, display_modes,
                                               DISPLAY_MODES_MAX);
    }
    return true;
}

static bool display_can_change(void) {
    return display_known && (display_info.flags &
        (SYS_DISPLAY_CAN_SWITCH | SYS_DISPLAY_CAN_SAVE)) != 0;
}

/* Buttons: 0 is Automatic, then the modes. */
static uint32_t display_buttons(void) {
    return display_can_change() ? display_mode_count + 1u : 0u;
}
static int32_t display_columns(void) {
    int32_t columns = (content_width() + DISPLAY_PITCH_X - DISPLAY_BUTTON_W) /
                      DISPLAY_PITCH_X;
    return columns < 1 ? 1 : columns;
}
static int32_t display_scale_y(void) {
    int32_t rows = ((int32_t)display_buttons() + display_columns() - 1) /
                   display_columns();
    return DISPLAY_GRID_Y + rows * DISPLAY_PITCH_Y + 38;
}
static int32_t display_page_height(void) { return display_scale_y() + 176; }

static void append_size(char* line, size_t capacity, uint32_t width,
                        uint32_t height) {
    append_number(line, capacity, width);
    append(line, capacity, " x ");
    append_number(line, capacity, height);
}

/* The button that stands for what is set. Saved for the next start comes
 * first, on a PC that changes only then. */
static uint32_t display_selected(void) {
    bool can_switch = (display_info.flags & SYS_DISPLAY_CAN_SWITCH) != 0;
    uint32_t width = display_info.width, height = display_info.height;
    if (!can_switch) {
        width = display_info.saved_width;
        height = display_info.saved_height;
        if (!width) return 0;
    }
    for (uint32_t i = 0; i < display_mode_count; i++)
        if (display_modes[i].width == width &&
            display_modes[i].height == height)
            return i + 1u;
    return 0;
}

static void draw_display_page(void) {
    int32_t left = content_left(), s = display_scroll;
    char line[128];
    if (!display_known) {
        draw_text(left, DISPLAY_NOW_Y, "This kernel cannot tell about the "
                  "screen.", 0xFF667680u, false);
        return;
    }
    line[0] = '\0';
    append_size(line, sizeof(line), display_info.width, display_info.height);
    draw_text(left, DISPLAY_NOW_Y - s, line, 0xFF273640u, true);
    line[0] = '\0';
    append(line, sizeof(line), display_info.name[0] ? display_info.name
                                                    : "Screen");
    if (display_info.adapter[0]) {
        append(line, sizeof(line), " on ");
        append(line, sizeof(line), display_info.adapter);
    }
    draw_text(left, DISPLAY_NOW_Y + 26 - s, line, 0xFF667680u, false);

    uint32_t buttons = display_buttons(), selected = display_selected();
    int32_t columns = display_columns();
    for (uint32_t i = 0; i < buttons; i++) {
        line[0] = '\0';
        if (i) append_size(line, sizeof(line), display_modes[i - 1u].width,
                           display_modes[i - 1u].height);
        else append(line, sizeof(line), "Automatic");
        draw_button(left + (int32_t)i % columns * DISPLAY_PITCH_X,
                    DISPLAY_GRID_Y + (int32_t)i / columns * DISPLAY_PITCH_Y -
                        s, DISPLAY_BUTTON_W, line, i == selected);
    }
    int32_t y = display_scale_y();
    draw_text(left, y - 32 - s,
        !buttons
            ? "To change the resolution, install Minimal-OS on this PC."
        : !(display_info.flags & SYS_DISPLAY_CAN_SWITCH)
            ? "A new resolution is used after a restart."
        : display_info.flags & SYS_DISPLAY_CAN_SAVE
            ? "Changes at once. You have 15 seconds to keep it."
            : "Changes at once, until Minimal-OS is shut down.",
        0xFF667680u, false);

    draw_text(left, y - s, "Scale", 0xFF34434Cu, true);
    static const char* const names[] = {"Automatic", "100 %", "200 %"};
    for (uint32_t i = 0; i < 3u; i++)
        draw_button(left + (int32_t)i * DISPLAY_PITCH_X, y + 26 - s,
                    DISPLAY_BUTTON_W, names[i],
                    preferences.display_scale == i);
    draw_text(left, y + 70 - s,
              display_info.width < 1600u || display_info.height < 1080u
                  ? "200 % needs a screen of at least 1600 x 1080."
                  : "How big everything is. Automatic is 200 % on 4K screens.",
              0xFF667680u, false);

    draw_text(left, y + 104 - s, "Refresh rate", 0xFF34434Cu, true);
    line[0] = '\0';
    if (display_info.refresh_mhz) {
        append_number(line, sizeof(line),
                      (display_info.refresh_mhz + 500u) / 1000u);
        append(line, sizeof(line), " Hz, set by the screen.");
    } else {
        append(line, sizeof(line), "Set by the screen. It cannot be changed "
                                   "yet.");
    }
    draw_text(left, y + 132 - s, line, 0xFF667680u, false);
    draw_page_scrollbar();
}

static void display_page_mouse(int32_t x, int32_t y, bool pressed) {
    if (!pressed || y < CONTENT_TOP || x < (int32_t)NAV_WIDTH) return;
    int32_t left = content_left(), py = y + display_scroll;
    int32_t columns = display_columns();
    for (uint32_t i = 0; i < display_buttons(); i++) {
        if (!inside(x, py, left + (int32_t)i % columns * DISPLAY_PITCH_X,
                    DISPLAY_GRID_Y + (int32_t)i / columns * DISPLAY_PITCH_Y,
                    DISPLAY_BUTTON_W, TIME_BUTTON_H))
            continue;
        mosdesk_settings_t previous = preferences;
        preferences.display_request++;
        preferences.display_request_width =
            i ? display_modes[i - 1u].width : 0u;
        preferences.display_request_height =
            i ? display_modes[i - 1u].height : 0u;
        save_preferences(&previous);
        return;
    }
    for (uint32_t i = 0; i < 3u; i++) {
        if (!inside(x, py, left + (int32_t)i * DISPLAY_PITCH_X,
                    display_scale_y() + 26, DISPLAY_BUTTON_W, TIME_BUTTON_H) ||
            preferences.display_scale == i)
            continue;
        mosdesk_settings_t previous = preferences;
        preferences.display_scale = i;
        save_preferences(&previous);
        return;
    }
}
