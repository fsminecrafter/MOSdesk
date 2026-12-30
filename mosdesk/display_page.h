/* Settings > Display: resolution, scale and what is known about the screen.
 * The resolution is asked for with display_request in the settings: mosWM
 * owns the screen, changes it, and shows the question whether to keep it.
 * Part of main.c, which includes it. */

#define DISPLAY_NOW_Y 62
#define DISPLAY_LABEL_Y 124
#define DISPLAY_FIELD_Y 148
#define DISPLAY_FIELD_W 238
#define DISPLAY_FIELD_H 34
#define DISPLAY_ROW_H 28
#define DISPLAY_BUTTON_W 116
#define DISPLAY_PITCH_X 122
#define DISPLAY_MODES_MAX 24u

static syscall_display_info_t display_info;
static syscall_display_mode_t display_modes[DISPLAY_MODES_MAX];
static uint32_t display_mode_count;
static bool display_known;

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

/* The resolutions to choose from: 0 is Automatic, then the modes. */
static uint32_t display_choices(void) {
    return display_can_change() ? display_mode_count + 1u : 0u;
}
static int32_t display_scale_y(void) {
    return display_choices() ? DISPLAY_FIELD_Y + DISPLAY_FIELD_H + 50
                             : DISPLAY_LABEL_Y + 36;
}
static int32_t display_page_height(void) { return display_scale_y() + 176; }

static void append_size(char* line, size_t capacity, uint32_t width,
                        uint32_t height) {
    append_number(line, capacity, width);
    append(line, capacity, " x ");
    append_number(line, capacity, height);
}

/* The choice that stands for what is set. Saved for the next start comes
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

/* ------------------------------------------------ the resolution dropdown */

static bool display_open;
static uint32_t display_mark;        /* the row the pointer or a key is on */
static uint32_t display_first;       /* the first row shown */
static uint32_t display_ui_generation;

typedef struct { int32_t x, y, width, height; uint32_t rows; } display_list_t;

/* Where the open list is: under the field, or above it when there is more
 * room, in window coordinates. */
static display_list_t display_list(void) {
    display_list_t list = {content_left(), 0, DISPLAY_FIELD_W, 0,
                           display_choices()};
    int32_t field = DISPLAY_FIELD_Y - display_scroll;
    int32_t below = (int32_t)surface.height - field - DISPLAY_FIELD_H - 12;
    int32_t above = field - 12;
    int32_t full = (int32_t)list.rows * DISPLAY_ROW_H + 8;
    bool up = full > below && above > below;
    int32_t room = up ? above : below;
    if (full > room) {
        int32_t rows = (room - 8) / DISPLAY_ROW_H;
        list.rows = rows < 1 ? 1u : (uint32_t)rows;
    }
    list.height = (int32_t)list.rows * DISPLAY_ROW_H + 8;
    list.y = up ? field - 4 - list.height : field + DISPLAY_FIELD_H + 4;
    return list;
}

static void display_show_mark(void) {
    uint32_t rows = display_list().rows, count = display_choices();
    if (display_mark < display_first) display_first = display_mark;
    if (display_mark >= display_first + rows)
        display_first = display_mark + 1u - rows;
    if (display_first + rows > count)
        display_first = count > rows ? count - rows : 0u;
}

static void display_open_list(bool open) {
    if (open == display_open) return;
    display_open = open;
    display_ui_generation++;
    if (!open) return;
    display_mark = display_selected();
    display_first = 0;
    display_show_mark();
}

static void display_choose(uint32_t choice) {
    display_open_list(false);
    if (choice >= display_choices() ||
        (choice && choice == display_selected())) return;
    mosdesk_settings_t previous = preferences;
    preferences.display_request++;
    preferences.display_request_width =
        choice ? display_modes[choice - 1u].width : 0u;
    preferences.display_request_height =
        choice ? display_modes[choice - 1u].height : 0u;
    save_preferences(&previous);
}

static void display_choice_name(char* line, size_t capacity, uint32_t choice) {
    line[0] = '\0';
    if (choice) append_size(line, capacity, display_modes[choice - 1u].width,
                            display_modes[choice - 1u].height);
    else append(line, capacity, "Automatic");
}

/* A round-ended line, 2 pixels thick, for the arrow and the check mark. */
static void display_stroke(int32_t x, int32_t y, int32_t dx, int32_t dy,
                           int32_t steps, uint32_t color) {
    for (int32_t i = 0; i <= steps * 2; i++)
        for (int32_t py = y + dy * i / 2 - 2; py <= y + dy * i / 2 + 2; py++)
            for (int32_t px = x + dx * i / 2 - 2; px <= x + dx * i / 2 + 2;
                 px++)
                blend_pixel(px, py, color,
                            disc_cover(px, py, x * 8 + 4 + dx * i * 4,
                                       y * 8 + 4 + dy * i * 4, 7));
}

static void draw_display_field(int32_t y) {
    int32_t x = content_left();
    char line[48];
    fill_round(x, y, DISPLAY_FIELD_W, DISPLAY_FIELD_H, 7,
               display_open ? preferences.accent_color : 0xFFBCC6CDu);
    fill_round(x + 1, y + 1, DISPLAY_FIELD_W - 2, DISPLAY_FIELD_H - 2, 6,
               0xFFFFFFFFu);
    draw_ripple(x, y, DISPLAY_FIELD_W, DISPLAY_FIELD_H, 7,
                preferences.accent_color);
    display_choice_name(line, sizeof(line), display_selected());
    draw_text(x + 12, y + 10, line, 0xFF273640u, false);
    int32_t ax = x + DISPLAY_FIELD_W - 23, ay = y + 15;
    display_stroke(ax, ay, 1, 1, 5, 0xFF667680u);
    display_stroke(ax + 10, ay, -1, 1, 5, 0xFF667680u);
}

static void draw_display_list(void) {
    display_list_t list = display_list();
    char line[48];
    display_show_mark();
    fill_round(list.x - 1, list.y + 2, list.width + 2, list.height + 1, 8,
               0xFFD3DADFu);
    fill_round(list.x, list.y, list.width, list.height, 7, 0xFFBCC6CDu);
    fill_round(list.x + 1, list.y + 1, list.width - 2, list.height - 2, 6,
               0xFFFFFFFFu);
    uint32_t selected = display_selected(), count = display_choices();
    bool longer = list.rows < count;
    for (uint32_t i = 0; i < list.rows; i++) {
        uint32_t choice = display_first + i;
        int32_t y = list.y + 4 + (int32_t)i * DISPLAY_ROW_H;
        if (choice == display_mark)
            fill_round(list.x + 4, y, list.width - (longer ? 18 : 8),
                       DISPLAY_ROW_H, 5, 0xFFE3EBF1u);
        if (choice == selected) {
            display_stroke(list.x + 13, y + 14, 1, 1, 3,
                           preferences.accent_color);
            display_stroke(list.x + 16, y + 17, 1, -1, 7,
                           preferences.accent_color);
        }
        display_choice_name(line, sizeof(line), choice);
        draw_text(list.x + 34, y + 7, line, 0xFF34434Cu, false);
    }
    if (longer) {
        int32_t track = list.height - 12;
        int32_t thumb = track * (int32_t)list.rows / (int32_t)count;
        int32_t top = (track - thumb) * (int32_t)display_first /
                      (int32_t)(count - list.rows);
        fill_round(list.x + list.width - 11, list.y + 6 + top, 6, thumb, 3,
                   0xFF94A5B1u);
    }
}

/* The page's keyboard: Space, Enter or Down open the list, the arrow keys
 * mark, Enter chooses, Escape closes. */
static void display_page_key(const syscall_window_event_t* event) {
    uint32_t key = event->key, count = display_choices();
    bool enter = key == 40u || key == 44u || key == 88u;
    if (!event->buttons || !count) return;
    if (!display_open) {
        if (enter || key == 81u) {
            display_scroll = 0;
            display_open_list(true);
        }
        return;
    }
    if (enter) display_choose(display_mark);
    else if (key == 41u) display_open_list(false);
    else if (key == 82u && display_mark) display_mark--;
    else if (key == 81u && display_mark + 1u < count) display_mark++;
    else if (key == 74u || key == 75u) display_mark = 0;
    else if (key == 77u || key == 78u) display_mark = count - 1u;
    if (display_open) display_show_mark();
}

/* Pointer events while the list is open. True when the list took them. */
static bool display_list_mouse(int32_t x, int32_t y, bool pressed) {
    if (!display_open) return false;
    display_list_t list = display_list();
    bool over = inside(x, y, list.x, list.y, list.width, list.height);
    if (over && y >= list.y + 4 &&
        y < list.y + 4 + (int32_t)list.rows * DISPLAY_ROW_H) {
        uint32_t row = display_first +
                       (uint32_t)((y - list.y - 4) / DISPLAY_ROW_H);
        if (row != display_mark) {
            display_mark = row;
            display_ui_generation++;
        }
        if (pressed) display_choose(row);
    } else if (pressed && !over) {
        display_open_list(false);
    }
    return true;
}

static void display_list_wheel(int32_t wheel) {
    uint32_t rows = display_list().rows, count = display_choices();
    uint32_t last = count > rows ? count - rows : 0u;
    if (wheel > 0) display_first = display_first > 2u ? display_first - 2u : 0u;
    else display_first = display_first + 2u < last ? display_first + 2u : last;
    /* keep the mark in sight, or drawing would scroll back to it */
    if (display_mark < display_first) display_mark = display_first;
    if (display_mark >= display_first + rows)
        display_mark = display_first + rows - 1u;
}

/* -------------------------------------------------------------- the page */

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

    bool choices = display_choices() != 0u;
    if (choices) {
        draw_text(left, DISPLAY_LABEL_Y - s, "Resolution", 0xFF34434Cu, true);
        draw_display_field(DISPLAY_FIELD_Y - s);
    }
    int32_t y = display_scale_y();
    draw_text(left, y - 36 - s,
        !choices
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
    if (display_open) draw_display_list();
}

static void display_page_mouse(int32_t x, int32_t y, bool pressed) {
    if (!pressed || y < CONTENT_TOP || x < (int32_t)NAV_WIDTH) return;
    int32_t left = content_left(), py = y + display_scroll;
    if (display_choices() &&
        inside(x, py, left, DISPLAY_FIELD_Y, DISPLAY_FIELD_W,
               DISPLAY_FIELD_H)) {
        display_open_list(true);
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
