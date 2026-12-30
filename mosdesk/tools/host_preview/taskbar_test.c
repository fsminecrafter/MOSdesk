/* Checks mosWM/wm_taskbar.h for 1 to 32 windows on panels of several widths:
 * the buttons fit, do not overlap, and a click on a button finds the window
 * that is drawn there. Built and run by taskbar_test.sh. */
#include <stdio.h>
#include "mosWM/wm_taskbar.h"

#define CHECK(x) do { if (!(x)) { printf("taskbar test: %s fails for %d..%d, " \
    "%u windows\n", #x, left, right, n); return 1; } } while (0)

int main(void) {
    static const int32_t widths[] = {640, 800, 1024, 1280, 1366, 1920, 2560, 3840};
    unsigned layouts = 0;
    for (unsigned w = 0; w < sizeof(widths) / sizeof(widths[0]); w++)
        for (uint32_t n = 1; n <= 32u; n++, layouts++) {
            int32_t left = 60, right = widths[w] - 250;
            taskbar_layout_t l = taskbar_layout(left, right, n);
            int32_t wide = taskbar_button_width(&l);
            CHECK(l.total == n && l.shown <= n);
            CHECK(wide >= 36 && wide <= 176);
            CHECK(l.labels == (l.step >= TASKBAR_BUTTON_LABEL));
            for (uint32_t i = 0; i < l.shown; i++) {
                int32_t x = taskbar_button_x(&l, i);
                CHECK(x >= left && x + wide <= right);
                CHECK(taskbar_button_at(&l, x) == i);
                CHECK(taskbar_button_at(&l, x + wide - 1) == i);
                CHECK(taskbar_button_at(&l, x + wide) == TASKBAR_NONE);
            }
            if (l.shown < n) {              /* the rest is behind "+N" */
                int32_t x = taskbar_button_x(&l, TASKBAR_MORE);
                CHECK(x + wide <= right);
                CHECK(taskbar_button_at(&l, x) == TASKBAR_MORE);
                CHECK(taskbar_button_at(&l, x + l.step) == TASKBAR_NONE);
                /* The menu above it is as high as it needs to be. */
                CHECK(widths[w] < 1024 ||
                      (int32_t)(n - l.shown) * 30 + 12 <= 768 - 56);
            } else {
                CHECK(taskbar_button_at(&l, taskbar_button_x(&l, n)) == TASKBAR_NONE);
            }
        }
    printf("taskbar test: %u layouts are right\n", layouts);
    return 0;
}
