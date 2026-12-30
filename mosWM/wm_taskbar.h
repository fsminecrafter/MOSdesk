/* Where the window buttons on the panel are. Drawing, hovering and clicking
 * all ask here, so they cannot disagree. No drawing and no state: tested on
 * the host by mosdesk/tools/host_preview/taskbar_test.sh. */
#ifndef MOSWM_TASKBAR_H
#define MOSWM_TASKBAR_H

#include <stdbool.h>
#include <stdint.h>

#define TASKBAR_BUTTON_FULL 180     /* icon and title */
#define TASKBAR_BUTTON_LABEL 124    /* narrower than this: the icon alone */
#define TASKBAR_BUTTON_ICON 48
#define TASKBAR_BUTTON_TIGHT 40
#define TASKBAR_BUTTON_GAP 4
#define TASKBAR_NONE UINT32_MAX
#define TASKBAR_MORE (UINT32_MAX - 1u)

typedef struct {
    int32_t left;
    int32_t step;           /* from one button to the next */
    uint32_t shown;         /* windows with a button of their own */
    uint32_t total;
    bool labels;            /* wide enough for the title */
} taskbar_layout_t;

/* `total` windows between x = left and right. Buttons get narrower, then
 * lose their titles; windows that still do not fit go behind "+N". */
static inline taskbar_layout_t taskbar_layout(int32_t left, int32_t right,
                                              uint32_t total) {
    taskbar_layout_t layout = {left, TASKBAR_BUTTON_FULL, total, total, true};
    int32_t space = right - left;
    if (!total) return layout;
    if (space < 0) space = 0;
    if (space / (int32_t)total < layout.step)
        layout.step = space / (int32_t)total;
    if (layout.step >= TASKBAR_BUTTON_LABEL) return layout;
    layout.labels = false;
    layout.step = space / (int32_t)total >= TASKBAR_BUTTON_ICON
        ? TASKBAR_BUTTON_ICON : TASKBAR_BUTTON_TIGHT;
    uint32_t fit = (uint32_t)(space / layout.step);
    if (total > fit) layout.shown = fit ? fit - 1u : 0u;    /* and "+N" */
    return layout;
}

static inline int32_t taskbar_button_width(const taskbar_layout_t* layout) {
    return layout->step - TASKBAR_BUTTON_GAP;
}

/* Button `index`, or TASKBAR_MORE (after the last button). */
static inline int32_t taskbar_button_x(const taskbar_layout_t* layout,
                                       uint32_t index) {
    if (index == TASKBAR_MORE) index = layout->shown;
    return layout->left + (int32_t)index * layout->step;
}

/* The window under x, TASKBAR_MORE, or TASKBAR_NONE. */
static inline uint32_t taskbar_button_at(const taskbar_layout_t* layout,
                                         int32_t x) {
    if (x < layout->left || layout->step <= 0) return TASKBAR_NONE;
    uint32_t index = (uint32_t)(x - layout->left) / (uint32_t)layout->step;
    int32_t into = (x - layout->left) % layout->step;
    if (into >= taskbar_button_width(layout)) return TASKBAR_NONE;
    if (index < layout->shown) return index;
    return index == layout->shown && layout->shown < layout->total
        ? TASKBAR_MORE : TASKBAR_NONE;
}

#endif
