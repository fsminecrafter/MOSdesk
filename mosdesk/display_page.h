/* Settings > Display: which screens there are and where they go, their
 * resolution and refresh rate, and the scale. Everything is a dropdown in a
 * grid of fields; with several screens a small map shows how they stand.
 *
 * Places are written to the settings. A mode is asked for with
 * display_request: mosWM owns the screens, changes them, and shows the
 * question whether to keep it. Part of main.c, which includes it. */

#include "../mosWM/wm_screens.h"

#define DISPLAY_TOP_Y 62
#define DISPLAY_MAP_H 142
#define DISPLAY_FIELD_H 34
#define DISPLAY_FIELD_PITCH 72       /* label, field and the space below */
#define DISPLAY_FIELD_GAP 20
#define DISPLAY_FIELD_MAX_W 274
#define DISPLAY_ROW_H 28

static syscall_display_info_t display_infos[MOSDESK_DISPLAYS_MAX];
static uint32_t display_count;       /* 0: this kernel cannot tell */
static uint32_t display_chosen;      /* the screen the page is about */
static uint32_t display_ui_generation;

/* Its modes: the sizes, and the rates the present size has. */
static syscall_display_mode_t display_modes[SYS_DISPLAY_MODES_MAX];
static uint32_t display_mode_count, display_modes_of = UINT32_MAX;
static uint32_t display_sizes[SYS_DISPLAY_MODES_MAX], display_size_count;
static uint32_t display_rates[SYS_DISPLAY_MODES_MAX], display_rate_count;

static const syscall_display_info_t* display_now(void) {
    return &display_infos[display_chosen];
}

static uint32_t display_main(void) {
    return preferences.display_main < display_count ? preferences.display_main
                                                    : 0u;
}

static uint32_t display_place(uint32_t display) {
    const mosdesk_display_t* entry = mosdesk_display_entry(&preferences,
        display, display_infos[display].name);
    uint32_t place = entry ? entry->place : MOSDESK_PLACE_RIGHT;
    /* The first screen, where the PC starts, is never off. */
    return place == MOSDESK_PLACE_OFF && !display ? MOSDESK_PLACE_RIGHT : place;
}

static bool display_has_size(uint32_t width, uint32_t height) {
    for (uint32_t i = 0; i < display_mode_count; i++)
        if (display_modes[i].width == width &&
            display_modes[i].height == height)
            return true;
    return false;
}

static void display_read_modes(void) {
    const syscall_display_info_t* now = display_now();
    display_modes_of = display_chosen;
    display_mode_count = mos_display_modes(display_chosen, display_modes,
                                           SYS_DISPLAY_MODES_MAX);
    display_size_count = display_rate_count = 0;
    for (uint32_t i = 0; i < display_mode_count; i++) {
        const syscall_display_mode_t* mode = &display_modes[i];
        bool known = false;
        for (uint32_t k = 0; k < display_size_count; k++)
            known |= display_modes[display_sizes[k]].width == mode->width &&
                     display_modes[display_sizes[k]].height == mode->height;
        if (!known) display_sizes[display_size_count++] = i;
        if (mode->width == now->width && mode->height == now->height &&
            mode->refresh_mhz)
            display_rates[display_rate_count++] = i;
    }
}

/* True when something on the page changed. */
static bool display_refresh(void) {
    static syscall_display_info_t infos[MOSDESK_DISPLAYS_MAX];
    memset(infos, 0, sizeof(infos));
    uint32_t count = mos_display_count();
    if (!count) count = 1u;                 /* a kernel for one screen */
    if (count > MOSDESK_DISPLAYS_MAX) count = MOSDESK_DISPLAYS_MAX;
    for (uint32_t i = 0; i < count; i++)
        if (mos_display_info(i, &infos[i]) != SYS_SUCCESS) count = i;
    if (count == display_count && display_modes_of == display_chosen &&
        !memcmp(infos, display_infos, sizeof(infos)))
        return false;
    display_count = count;
    memcpy(display_infos, infos, sizeof(infos));
    if (display_chosen >= count) display_chosen = 0;
    if (count) display_read_modes();
    return true;
}

static void append_size(char* line, size_t capacity, uint32_t width,
                        uint32_t height) {
    append_number(line, capacity, width);
    append(line, capacity, " x ");
    append_number(line, capacity, height);
}

/* "60 Hz", "59.94 Hz" */
static void append_rate(char* line, size_t capacity, uint32_t refresh_mhz) {
    uint32_t hundredths = (refresh_mhz + 5u) / 10u;
    append_number(line, capacity, hundredths / 100u);
    if (hundredths % 100u) {
        append(line, capacity, hundredths % 100u < 10u ? ".0" : ".");
        append_number(line, capacity, hundredths % 100u);
    }
    append(line, capacity, " Hz");
}

/* "1: Dell U2720Q" */
static void append_screen(char* line, size_t capacity, uint32_t display) {
    append_number(line, capacity, display + 1u);
    append(line, capacity, ": ");
    append(line, capacity, display_infos[display].name[0]
                               ? display_infos[display].name : "Screen");
}

/* ------------------------------------------------------------- the fields */

typedef enum {
    DISPLAY_SCREEN, DISPLAY_MAIN, DISPLAY_PLACE, DISPLAY_SIZE, DISPLAY_RATE,
    DISPLAY_SCALE, DISPLAY_FIELDS
} display_field_t;

/* The fields that are there now, in the order they stand. */
static uint32_t display_fields(display_field_t* fields) {
    uint32_t count = 0;
    bool several = display_count > 1u;
    bool main = display_chosen == display_main();
    uint32_t place = main ? MOSDESK_PLACE_RIGHT : display_place(display_chosen);
    if (!display_count) return 0;
    if (several) {
        fields[count++] = DISPLAY_SCREEN;
        fields[count++] = DISPLAY_MAIN;
        if (!main) fields[count++] = DISPLAY_PLACE;
    }
    if (place != MOSDESK_PLACE_OFF && place != MOSDESK_PLACE_SAME) {
        fields[count++] = DISPLAY_SIZE;
        fields[count++] = DISPLAY_RATE;
    }
    fields[count++] = DISPLAY_SCALE;
    return count;
}

static bool display_can_change(void) {
    return (display_now()->flags &
            (SYS_DISPLAY_CAN_SWITCH | SYS_DISPLAY_CAN_SAVE)) != 0;
}

/* The place that stands in this row of its list. */
static uint32_t display_place_choice(uint32_t choice) {
    static const uint32_t order[] = {
        MOSDESK_PLACE_LEFT, MOSDESK_PLACE_RIGHT, MOSDESK_PLACE_ABOVE,
        MOSDESK_PLACE_BELOW, MOSDESK_PLACE_SAME, MOSDESK_PLACE_OFF};
    const syscall_display_info_t* main = &display_infos[display_main()];
    for (uint32_t i = 0; i < 6u; i++) {
        /* The same picture needs a size that both have. */
        if (order[i] == MOSDESK_PLACE_SAME &&
            display_place(display_chosen) != MOSDESK_PLACE_SAME &&
            !display_has_size(main->width, main->height))
            continue;
        if (order[i] == MOSDESK_PLACE_OFF && !display_chosen) continue;
        if (!choice--) return order[i];
    }
    return UINT32_MAX;
}

/* How many rows a field's list has; with less than two there is nothing to
 * choose and the field is grey. */
static uint32_t display_choices(display_field_t field) {
    switch (field) {
    case DISPLAY_SCREEN: case DISPLAY_MAIN: return display_count;
    case DISPLAY_PLACE: {
        uint32_t count = 0;
        while (display_place_choice(count) != UINT32_MAX) count++;
        return count;
    }
    case DISPLAY_SIZE:      /* Automatic comes first */
        return display_can_change() ? display_size_count + 1u : 0u;
    case DISPLAY_RATE:
        return display_now()->flags & SYS_DISPLAY_CAN_SWITCH
            ? display_rate_count : 0u;
    default: return 3u;
    }
}

/* The row that stands for what is set, UINT32_MAX for none of them. */
static uint32_t display_selected(display_field_t field) {
    const syscall_display_info_t* now = display_now();
    uint32_t width = now->width, height = now->height;
    switch (field) {
    case DISPLAY_SCREEN: return display_chosen;
    case DISPLAY_MAIN: return display_main();
    case DISPLAY_PLACE:
        for (uint32_t i = 0; display_place_choice(i) != UINT32_MAX; i++)
            if (display_place_choice(i) == display_place(display_chosen))
                return i;
        return UINT32_MAX;
    case DISPLAY_SIZE:
        /* Where a mode counts only from the next start, that one. */
        if (!(now->flags & SYS_DISPLAY_CAN_SWITCH)) {
            width = now->saved_width;
            height = now->saved_height;
            if (!width) return 0;
        }
        for (uint32_t i = 0; i < display_size_count; i++)
            if (display_modes[display_sizes[i]].width == width &&
                display_modes[display_sizes[i]].height == height)
                return i + 1u;
        return 0;
    case DISPLAY_RATE:
        for (uint32_t i = 0; i < display_rate_count; i++)
            if (display_modes[display_rates[i]].refresh_mhz == now->refresh_mhz)
                return i;
        return UINT32_MAX;
    default: return preferences.display_scale;
    }
}

static void display_choice_name(char* line, size_t capacity,
                                display_field_t field, uint32_t choice) {
    static const char* const places[] = {
        "Right of the main screen", "Left of the main screen",
        "Above the main screen", "Below the main screen", "Same picture",
        "Off"};
    static const char* const scales[] = {"Automatic", "100 %", "200 %"};
    line[0] = '\0';
    switch (field) {
    case DISPLAY_SCREEN: case DISPLAY_MAIN:
        append_screen(line, capacity, choice);
        break;
    case DISPLAY_PLACE:
        append(line, capacity, places[display_place_choice(choice)]);
        break;
    case DISPLAY_SIZE:
        if (choice)
            append_size(line, capacity,
                        display_modes[display_sizes[choice - 1u]].width,
                        display_modes[display_sizes[choice - 1u]].height);
        else append(line, capacity, "Automatic");
        break;
    case DISPLAY_RATE:
        append_rate(line, capacity,
                    display_modes[display_rates[choice]].refresh_mhz);
        break;
    default: append(line, capacity, scales[choice]);
    }
}

/* What a field shows when nothing can be chosen, or nothing fits. */
static void display_field_text(char* line, size_t capacity,
                               display_field_t field) {
    const syscall_display_info_t* now = display_now();
    uint32_t selected = display_selected(field);
    line[0] = '\0';
    if (display_choices(field) && selected < display_choices(field))
        display_choice_name(line, capacity, field, selected);
    else if (field == DISPLAY_SIZE)
        append_size(line, capacity, now->width, now->height);
    else if (now->refresh_mhz) append_rate(line, capacity, now->refresh_mhz);
    else append(line, capacity, "Set by the screen");
}

static const char* display_field_label(display_field_t field) {
    static const char* const labels[] = {"Screen", "Main screen", "Where it is",
                                         "Resolution", "Refresh rate", "Scale"};
    return field == DISPLAY_SCALE && display_count > 1u
        ? "Scale of all screens" : labels[field];
}

/* ------------------------------------------------------------ choosing */

static void display_choose_screen(uint32_t display) {
    if (display >= display_count || display == display_chosen) return;
    display_chosen = display;
    display_read_modes();
    display_ui_generation++;
}

static void display_choose(display_field_t field, uint32_t choice) {
    if (choice >= display_choices(field)) return;
    /* "Automatic" can be chosen again: the screen may be another one. */
    if (choice == display_selected(field) &&
        !(field == DISPLAY_SIZE && !choice))
        return;
    if (field == DISPLAY_SCREEN) {
        display_choose_screen(choice);
        return;
    }
    mosdesk_settings_t previous = preferences;
    const syscall_display_info_t* now = display_now();
    switch (field) {
    case DISPLAY_MAIN: preferences.display_main = choice; break;
    case DISPLAY_PLACE:
        mosdesk_display_claim(&preferences, display_chosen, now->name)->place =
            display_place_choice(choice);
        break;
    case DISPLAY_SCALE: preferences.display_scale = choice; break;
    default: {
        const syscall_display_mode_t* mode =
            field == DISPLAY_RATE ? &display_modes[display_rates[choice]]
            : choice ? &display_modes[display_sizes[choice - 1u]] : NULL;
        preferences.display_request++;
        preferences.display_request_display = display_chosen;
        preferences.display_request_width = mode ? mode->width : 0u;
        preferences.display_request_height = mode ? mode->height : 0u;
        /* A new size takes the fastest rate it has. */
        preferences.display_request_refresh =
            field == DISPLAY_RATE ? mode->refresh_mhz : 0u;
    }
    }
    save_preferences(&previous);
}

/* ------------------------------------------------- where the fields are */

static bool display_wide(void) { return content_width() >= 440; }
static int32_t display_field_width(void) {
    int32_t width = display_wide() ? (content_width() - DISPLAY_FIELD_GAP) / 2
                                   : content_width();
    return width < DISPLAY_FIELD_MAX_W ? width : DISPLAY_FIELD_MAX_W;
}
static int32_t display_fields_y(void) {
    return DISPLAY_TOP_Y + (display_count > 1u ? DISPLAY_MAP_H + 44 : 62);
}
/* The box of field `index` on the page, without the scrolling. */
static void display_field_at(uint32_t index, int32_t* x, int32_t* y) {
    uint32_t columns = display_wide() ? 2u : 1u;
    *x = content_left() + (int32_t)(index % columns) *
                              (display_field_width() + DISPLAY_FIELD_GAP);
    *y = display_fields_y() + 24 +
         (int32_t)(index / columns) * DISPLAY_FIELD_PITCH;
}
static int32_t display_notes_y(void) {
    display_field_t fields[DISPLAY_FIELDS];
    int32_t x, y;
    display_field_at(display_fields(fields) - 1u, &x, &y);
    return y + DISPLAY_FIELD_H + 20;
}
static int32_t display_page_height(void) {
    return display_count ? display_notes_y() + 60 : 0;
}

/* ----------------------------------------------------- the open dropdown */

static bool display_open;
static display_field_t display_open_field;
static uint32_t display_focus;       /* the field the keyboard is on */
static bool display_keys;            /* show it: a key was used */
static uint32_t display_mark;        /* the row the pointer or a key is on */
static uint32_t display_first;       /* the first row shown */

typedef struct { int32_t x, y, width, height; uint32_t rows; } display_list_t;

/* Where the open list is: under the field, or above it when there is more
 * room, in window coordinates. */
static display_list_t display_list(void) {
    display_field_t fields[DISPLAY_FIELDS];
    uint32_t count = display_fields(fields);
    int32_t x = 0, field = 0;
    for (uint32_t i = 0; i < count; i++)
        if (fields[i] == display_open_field) display_field_at(i, &x, &field);
    field -= display_scroll;
    display_list_t list = {x, 0, display_field_width(), 0,
                           display_choices(display_open_field)};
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
    uint32_t rows = display_list().rows;
    uint32_t count = display_choices(display_open_field);
    if (display_mark >= count) display_mark = count ? count - 1u : 0u;
    if (display_mark < display_first) display_first = display_mark;
    if (display_mark >= display_first + rows)
        display_first = display_mark + 1u - rows;
    if (display_first + rows > count)
        display_first = count > rows ? count - rows : 0u;
}

static void display_close_list(void) {
    if (display_open) display_ui_generation++;
    display_open = false;
}

static void display_open_list(uint32_t index) {
    display_field_t fields[DISPLAY_FIELDS];
    if (index >= display_fields(fields) ||
        display_choices(fields[index]) < 2u)
        return;
    display_open = true;
    display_open_field = fields[index];
    display_focus = index;
    display_ui_generation++;
    display_mark = display_selected(display_open_field);
    if (display_mark == UINT32_MAX) display_mark = 0;
    display_first = 0;
    display_show_mark();
}

static void display_take(uint32_t choice) {
    display_close_list();
    display_choose(display_open_field, choice);
}

/* The page's keyboard: Tab goes to the next field, Space, Enter or Down
 * open its list, the arrow keys mark, Enter chooses, Escape closes. */
static void display_page_key(const syscall_window_event_t* event) {
    display_field_t fields[DISPLAY_FIELDS];
    uint32_t key = event->key, count = display_fields(fields);
    bool enter = key == 40u || key == 44u || key == 88u;
    if (!event->buttons || !count) return;
    display_keys = true;
    if (display_focus >= count) display_focus = 0;
    if (!display_open) {
        if (key == 43u) {
            uint32_t step = event->mods & SYSCALL_INPUT_MOD_SHIFT ? count - 1u
                                                                  : 1u;
            for (uint32_t i = 0; i < count; i++) {
                display_focus = (display_focus + step) % count;
                if (display_choices(fields[display_focus]) > 1u) break;
            }
        }
        /* The field comes into sight. */
        int32_t x, y;
        display_field_at(display_focus, &x, &y);
        if (y - display_scroll < CONTENT_TOP + 24)
            display_scroll = y - CONTENT_TOP - 24;
        if (y + DISPLAY_FIELD_H + 8 - display_scroll > (int32_t)surface.height)
            display_scroll = y + DISPLAY_FIELD_H + 8 - (int32_t)surface.height;
        if (display_scroll < 0) display_scroll = 0;
        if (enter || key == 81u) display_open_list(display_focus);
        return;
    }
    count = display_choices(display_open_field);
    if (enter) display_take(display_mark);
    else if (key == 41u) display_close_list();
    else if (key == 82u && display_mark) display_mark--;
    else if (key == 81u && display_mark + 1u < count) display_mark++;
    else if (key == 74u || key == 75u) display_mark = 0;
    else if (key == 77u || key == 78u) display_mark = count - 1u;
    if (display_open) display_show_mark();
}

/* Pointer events while a list is open. True when the list took them. */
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
        if (pressed) display_take(row);
    } else if (pressed && !over) {
        display_close_list();
    }
    return true;
}

static void display_list_wheel(int32_t wheel) {
    uint32_t rows = display_list().rows;
    uint32_t count = display_choices(display_open_field);
    uint32_t last = count > rows ? count - rows : 0u;
    if (wheel > 0) display_first = display_first > 2u ? display_first - 2u : 0u;
    else display_first = display_first + 2u < last ? display_first + 2u : last;
    /* keep the mark in sight, or drawing would scroll back to it */
    if (display_mark < display_first) display_mark = display_first;
    if (display_mark >= display_first + rows)
        display_mark = display_first + rows - 1u;
}

/* ---------------------------------------------------------------- drawing */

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

/* `line` cut so that it fits, with dots at the end. */
static void display_fit(char* line, int32_t width) {
    size_t length = strlen(line);
    while (length > 3u &&
           (int32_t)ttrend_text_width(line, &small_font) > width) {
        length--;
        line[length] = '\0';
        line[length - 1u] = line[length - 2u] = '.';
    }
}

static void draw_display_field(uint32_t index, display_field_t field) {
    int32_t x, y, width = display_field_width();
    char line[64];
    display_field_at(index, &x, &y);
    y -= display_scroll;
    bool choice = display_choices(field) > 1u;
    bool lit = choice && ((display_open && display_open_field == field) ||
                          (display_keys && display_focus == index));
    draw_text(x, y - 24, display_field_label(field), 0xFF34434Cu, false);
    fill_round(x, y, width, DISPLAY_FIELD_H, 7,
               lit ? preferences.accent_color : choice ? 0xFFBCC6CDu
                                                       : 0xFFDCE2E6u);
    fill_round(x + 1, y + 1, width - 2, DISPLAY_FIELD_H - 2, 6,
               choice ? 0xFFFFFFFFu : 0xFFF3F5F6u);
    display_field_text(line, sizeof(line), field);
    display_fit(line, width - 46);
    draw_text(x + 12, y + 10, line, choice ? 0xFF273640u : 0xFF667680u, false);
    if (!choice) return;
    draw_ripple(x, y, width, DISPLAY_FIELD_H, 7, preferences.accent_color);
    int32_t ax = x + width - 23, ay = y + 15;
    display_stroke(ax, ay, 1, 1, 5, 0xFF667680u);
    display_stroke(ax + 10, ay, -1, 1, 5, 0xFF667680u);
}

static void draw_display_list(void) {
    display_list_t list = display_list();
    char line[64];
    display_show_mark();
    fill_round(list.x - 1, list.y + 2, list.width + 2, list.height + 1, 8,
               0xFFD3DADFu);
    fill_round(list.x, list.y, list.width, list.height, 7, 0xFFBCC6CDu);
    fill_round(list.x + 1, list.y + 1, list.width - 2, list.height - 2, 6,
               0xFFFFFFFFu);
    uint32_t selected = display_selected(display_open_field);
    uint32_t count = display_choices(display_open_field);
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
        display_choice_name(line, sizeof(line), display_open_field, choice);
        display_fit(line, list.width - 54);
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

/* The screens as they stand, in the map's coordinates on the page. Returns
 * how many there are to see. */
static uint32_t display_map(screen_t* list) {
    uint32_t count = 0, width, height, main = display_main();
    for (uint32_t n = 0; n < display_count; n++) {
        uint32_t i = n == 0 ? main : n <= main ? n - 1u : n;
        const syscall_display_info_t* info = &display_infos[i];
        uint32_t place = i == main ? MOSDESK_PLACE_RIGHT : display_place(i);
        if (place == MOSDESK_PLACE_OFF || place == MOSDESK_PLACE_SAME) continue;
        uint32_t w = info->width ? info->width : 1920u;
        uint32_t h = info->width ? info->height : 1080u;
        list[count++] = (screen_t){.display = i, .place = place, .width = w,
            .height = h,
            .scale = mosdesk_display_scale(preferences.display_scale, w, h)};
    }
    screens_arrange(list, count, &width, &height);
    int32_t room_w = content_width() - 24, room_h = DISPLAY_MAP_H - 24;
    /* 1/1024 pixels of the map for one of the desktop's */
    int32_t zoom = room_w * 1024 / (int32_t)width;
    if (room_h * 1024 / (int32_t)height < zoom)
        zoom = room_h * 1024 / (int32_t)height;
    if (zoom > 56) zoom = 56;       /* small ones do not fill it */
    int32_t left = content_left() +
        (content_width() - (int32_t)width * zoom / 1024) / 2;
    int32_t top = DISPLAY_TOP_Y +
        (DISPLAY_MAP_H - (int32_t)height * zoom / 1024) / 2;
    for (uint32_t i = 0; i < count; i++) {
        rect_t* area = &list[i].area;
        area->left = left + area->left * zoom / 1024;
        area->right = left + area->right * zoom / 1024;
        area->top = top + area->top * zoom / 1024;
        area->bottom = top + area->bottom * zoom / 1024;
    }
    return count;
}

static void draw_display_map(void) {
    screen_t list[MOSDESK_DISPLAYS_MAX];
    uint32_t count = display_map(list), main = display_main();
    int32_t s = display_scroll;
    fill_round(content_left(), DISPLAY_TOP_Y - s, content_width(),
               DISPLAY_MAP_H, 8, 0xFFE4E9ECu);
    for (uint32_t i = 0; i < count; i++) {
        const rect_t* area = &list[i].area;
        int32_t x = area->left + 2, y = area->top + 2 - s;
        int32_t w = area->right - area->left - 4;
        int32_t h = area->bottom - area->top - 4;
        bool chosen = list[i].display == display_chosen ||
            (!i && display_place(display_chosen) == MOSDESK_PLACE_SAME &&
             display_chosen != main);
        uint32_t color = chosen ? preferences.accent_color : 0xFF9AA8B2u;
        fill_round(x, y, w, h, 5, color);
        fill_round(x + 2, y + 2, w - 4, h - 4, 3, 0xFF26333Cu);
        if (!i)     /* the taskbar tells which is the main one */
            fill_rect(x + 4, y + h - 9, w - 8, 5, 0xFF5D707Du);
        char line[24];
        line[0] = '\0';
        append_number(line, sizeof(line), list[i].display + 1u);
        for (uint32_t k = 0; !i && k < display_count; k++)
            if (k != main && display_place(k) == MOSDESK_PLACE_SAME) {
                append(line, sizeof(line), " + ");
                append_number(line, sizeof(line), k + 1u);
            }
        draw_text(x + (w - (int32_t)ttrend_text_width(line, &small_font)) / 2,
                  y + h / 2 - 10, line, 0xFFFFFFFFu, false);
    }
}

/* What there is to say about the screen the page is about. */
static const char* display_note(void) {
    const syscall_display_info_t* now = display_now();
    if (display_count > 1u && display_chosen != display_main()) {
        uint32_t place = display_place(display_chosen);
        if (place == MOSDESK_PLACE_OFF) return "This screen is off.";
        if (place == MOSDESK_PLACE_SAME)
            return "It shows the same picture as the main screen.";
    }
    if (!display_can_change())
        return "To change the resolution, install Minimal-OS on this PC.";
    if (!(now->flags & SYS_DISPLAY_CAN_SWITCH))
        return "A new resolution is used after a restart.";
    if (now->flags & SYS_DISPLAY_CAN_SAVE || display_chosen)
        return "Changes at once. You have 15 seconds to keep it.";
    return "Changes at once, until Minimal-OS is shut down.";
}

static void draw_display_page(void) {
    int32_t left = content_left(), s = display_scroll;
    char line[128];
    if (!display_count) {
        draw_text(left, DISPLAY_TOP_Y, "This kernel cannot tell about the "
                  "screen.", 0xFF667680u, false);
        return;
    }
    const syscall_display_info_t* now = display_now();
    int32_t y = DISPLAY_TOP_Y - s;
    if (display_count > 1u) {
        draw_display_map();
        y += DISPLAY_MAP_H + 14;
    } else {
        line[0] = '\0';
        append_size(line, sizeof(line), now->width, now->height);
        draw_text(left, y, line, 0xFF273640u, true);
        y += 26;
    }
    line[0] = '\0';
    append(line, sizeof(line), now->name[0] ? now->name : "Screen");
    if (now->adapter[0]) {
        append(line, sizeof(line), " on ");
        append(line, sizeof(line), now->adapter);
    }
    display_fit(line, content_width());
    draw_text(left, y, line, 0xFF667680u, false);

    display_field_t fields[DISPLAY_FIELDS];
    uint32_t count = display_fields(fields);
    for (uint32_t i = 0; i < count; i++) draw_display_field(i, fields[i]);
    y = display_notes_y() - s;
    draw_text(left, y, display_note(), 0xFF667680u, false);
    draw_text(left, y + 22,
              now->width && (now->width < 1600u || now->height < 1080u)
                  ? "200 % needs a screen of at least 1600 x 1080."
                  : "Automatic scale is 200 % on 4K screens.",
              0xFF667680u, false);
    draw_page_scrollbar();
    if (display_open) draw_display_list();
}

static void display_page_mouse(int32_t x, int32_t y, bool pressed) {
    if (!pressed || y < CONTENT_TOP || x < (int32_t)NAV_WIDTH ||
        !display_count)
        return;
    int32_t py = y + display_scroll;
    display_field_t fields[DISPLAY_FIELDS];
    uint32_t count = display_fields(fields);
    if (display_keys) display_ui_generation++;
    display_keys = false;
    for (uint32_t i = 0; i < count; i++) {
        int32_t fx, fy;
        display_field_at(i, &fx, &fy);
        if (inside(x, py, fx, fy, display_field_width(), DISPLAY_FIELD_H)) {
            display_open_list(i);
            return;
        }
    }
    if (display_count < 2u) return;
    screen_t list[MOSDESK_DISPLAYS_MAX];
    uint32_t shown = display_map(list);
    for (uint32_t i = 0; i < shown; i++)
        if (rect_has(&list[i].area, x, py))
            display_choose_screen(list[i].display);
}
