/* The screens and where they are on the desktop. `display` in main.c is the
 * whole desktop, the rectangle around all screens; between screens of
 * different sizes it has corners nobody sees. One screen is the main one,
 * with the taskbar, the desktop icons and the dialogs.
 *
 * No drawing and no system calls: tested on the host by
 * mosdesk/tools/host_preview/screens_test.c. */
#ifndef MOSWM_SCREENS_H
#define MOSWM_SCREENS_H

#include <stdbool.h>
#include <stdint.h>
#include "../mosdesk/settings.h"

typedef struct {
    int32_t left, top, right, bottom;
} rect_t;

typedef struct {
    uint32_t display;       /* its number for SYS_DISPLAY */
    uint32_t place;         /* MOSDESK_PLACE_*, seen from the main screen */
    uint32_t width, height; /* in its own pixels */
    uint32_t scale;         /* 1 or 2 of them for one of the desktop's */
    int32_t at_x, at_y;     /* where the kernel has it (own pixels) */
    rect_t area;            /* where it is on the desktop */
} screen_t;

/* Settings draws its map with screens_arrange() alone. */
#define SCREENS_STATE static __attribute__((unused))
SCREENS_STATE screen_t screens[MOSDESK_DISPLAYS_MAX];
SCREENS_STATE uint32_t screen_count;
/* The main screen's area. */
SCREENS_STATE rect_t desk;

static inline bool rect_overlaps(const rect_t* a, const rect_t* b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom &&
           b->top < a->bottom;
}

static inline bool rect_has(const rect_t* area, int32_t x, int32_t y) {
    return x >= area->left && x < area->right && y >= area->top &&
           y < area->bottom;
}

/* Gives every screen its area. The first one is the main screen; the others
 * go next to it, further out when there is one already, so none overlap.
 * Returns the size of the desktop, which starts at 0, 0. */
static inline void screens_arrange(screen_t* list, uint32_t count,
                                   uint32_t* width, uint32_t* height) {
    int32_t least_x = 0, least_y = 0, most_x = 0, most_y = 0;
    for (uint32_t i = 0; i < count; i++) {
        int32_t w = (int32_t)(list[i].width / list[i].scale);
        int32_t h = (int32_t)(list[i].height / list[i].scale);
        uint32_t place = list[i].place;
        const rect_t main_area = list[0].area;
        int32_t x = 0, y = 0;
        if (i) {
            if (place == MOSDESK_PLACE_LEFT) x = -w;
            else if (place == MOSDESK_PLACE_ABOVE) y = -h;
            else if (place == MOSDESK_PLACE_BELOW) y = main_area.bottom;
            else x = main_area.right;
        }
        for (uint32_t k = 0; k < i; k++) {
            const rect_t here = {x, y, x + w, y + h};
            const rect_t* other = &list[k].area;
            if (!rect_overlaps(&here, other)) continue;
            if (place == MOSDESK_PLACE_LEFT) x = other->left - w;
            else if (place == MOSDESK_PLACE_ABOVE) y = other->top - h;
            else if (place == MOSDESK_PLACE_BELOW) y = other->bottom;
            else x = other->right;
            k = UINT32_MAX;         /* look at all of them again */
        }
        list[i].area = (rect_t){x, y, x + w, y + h};
        if (x < least_x) least_x = x;
        if (y < least_y) least_y = y;
        if (x + w > most_x) most_x = x + w;
        if (y + h > most_y) most_y = y + h;
    }
    for (uint32_t i = 0; i < count; i++) {
        list[i].area.left -= least_x;
        list[i].area.right -= least_x;
        list[i].area.top -= least_y;
        list[i].area.bottom -= least_y;
    }
    *width = (uint32_t)(most_x - least_x);
    *height = (uint32_t)(most_y - least_y);
}

/* The point of `area` nearest to (x, y), and how far that is. */
static inline int64_t rect_nearest(const rect_t* area, int32_t* x,
                                   int32_t* y) {
    int32_t nx = *x < area->left ? area->left
                 : *x >= area->right ? area->right - 1 : *x;
    int32_t ny = *y < area->top ? area->top
                 : *y >= area->bottom ? area->bottom - 1 : *y;
    int64_t dx = (int64_t)nx - *x, dy = (int64_t)ny - *y;
    *x = nx;
    *y = ny;
    return dx * dx + dy * dy;
}

/* The screen under a point, or the one nearest to it. */
static inline const screen_t* screen_at(int32_t x, int32_t y) {
    const screen_t* best = &screens[0];
    int64_t least = INT64_MAX;
    for (uint32_t i = 0; i < screen_count; i++) {
        int32_t nx = x, ny = y;
        int64_t away = rect_nearest(&screens[i].area, &nx, &ny);
        if (away < least) {
            least = away;
            best = &screens[i];
        }
    }
    return best;
}

/* Keeps a point, the pointer, where a screen shows it. */
static inline void screens_keep(int32_t* x, int32_t* y) {
    rect_nearest(&screen_at(*x, *y)->area, x, y);
}

#endif
