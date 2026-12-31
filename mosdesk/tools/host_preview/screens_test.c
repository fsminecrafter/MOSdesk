/* Checks how mosWM puts the screens next to each other (wm_screens.h). */
#include <stdio.h>
#include <stdlib.h>
#include "mosWM/wm_screens.h"

static int failures;
#define CHECK(what) do { if (!(what)) { printf("line %d: %s\n", __LINE__, #what); failures++; } } while (0)

int main(void) {
    uint32_t width, height;
    screen_t two[2] = {{.width = 1920, .height = 1080, .scale = 1},
                       {.place = MOSDESK_PLACE_LEFT, .width = 3840, .height = 2160, .scale = 2}};
    screens_arrange(two, 2, &width, &height);
    CHECK(width == 3840 && height == 1080);
    CHECK(two[1].area.left == 0 && two[0].area.left == 1920 && two[0].area.right == 3840);
    two[1].place = MOSDESK_PLACE_ABOVE;
    screens_arrange(two, 2, &width, &height);
    CHECK(width == 1920 && height == 2160 && two[0].area.top == 1080);

    /* The pointer goes from one to the other, and nowhere else. */
    screen_t odd[2] = {{.width = 1000, .height = 1000, .scale = 1}, {.width = 800, .height = 600, .scale = 1}};
    screens_arrange(odd, 2, &width, &height);
    screens[0] = odd[0]; screens[1] = odd[1]; screen_count = 2;
    desk = screens[0].area;
    CHECK(rect_has(&desk, 0, 999) && !rect_has(&desk, 1000, 0));
    int32_t x = 1005, y = 900;
    screens_keep(&x, &y);
    CHECK(x == 999 && y == 900);
    x = 1500; y = 900; screens_keep(&x, &y);
    CHECK(x == 1500 && y == 599);
    x = 1500; y = 300; screens_keep(&x, &y);
    CHECK(x == 1500 && y == 300 && screen_at(x, y) == &screens[1]);
    x = -5; y = -5; screens_keep(&x, &y);
    CHECK(x == 0 && y == 0);

    /* Any mix: no two overlap, all inside, the desktop starts at 0, 0. */
    srand(1);
    for (int round = 0; round < 200000; round++) {
        screen_t list[MOSDESK_DISPLAYS_MAX] = {0};
        uint32_t count = 1u + (uint32_t)rand() % MOSDESK_DISPLAYS_MAX;
        for (uint32_t i = 0; i < count; i++) {
            list[i].place = (uint32_t)rand() % (MOSDESK_PLACE_OFF + 1u);
            list[i].width = 640u + (uint32_t)rand() % 3200u;
            list[i].height = 480u + (uint32_t)rand() % 1700u;
            list[i].scale = 1u + (uint32_t)rand() % 2u;
        }
        screens_arrange(list, count, &width, &height);
        int32_t least_x = 1, least_y = 1;
        for (uint32_t i = 0; i < count; i++) {
            const rect_t* a = &list[i].area;
            if (a->left < least_x) least_x = a->left;
            if (a->top < least_y) least_y = a->top;
            CHECK(a->right <= (int32_t)width && a->bottom <= (int32_t)height);
            CHECK(a->right - a->left == (int32_t)(list[i].width / list[i].scale));
            for (uint32_t k = 0; k < i; k++) CHECK(!rect_overlaps(a, &list[k].area));
        }
        CHECK(!least_x && !least_y);
        if (failures > 5) return 1;
    }
    if (!failures) printf("screens test: ok\n");
    return failures != 0;
}
