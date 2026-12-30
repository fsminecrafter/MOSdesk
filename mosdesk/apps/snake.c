/*
 * Snake - the arrow keys or W A S D steer, Space starts and pauses.
 *
 * Colours come from the MOSdesk theme. A timer moves the snake, so the
 * program sleeps between two steps and altogether while nothing moves.
 */
#include "easyui.h"
#include "string.h"

#define CELL 16
#define COLS 30
#define ROWS 20
#define MAX_LEN (COLS * ROWS)

typedef struct { int x, y; } Cell;

#define HEAD 44
#define STEP_MS 110
enum { READY, PLAYING, PAUSED, DEAD };

static Cell body[MAX_LEN];
static int length, dir_x, dir_y, next_x, next_y, score, best, state, timer;
static Cell food;

// Is (x, y) covered by the first `n` body cells?
static int occupied_by(int x, int y, int n) {
    for (int i = 0; i < n; i++) if (body[i].x == x && body[i].y == y) return 1;
    return 0;
}

static int occupied(int x, int y) { return occupied_by(x, y, length); }

static void place_food(void) {
    do {
        uint64_t r = mos_random_u64();
        food.x = (int)(r % COLS);
        food.y = (int)((r >> 20) % ROWS);
    } while (occupied(food.x, food.y));
}

static void reset(void) {
    length = 4;
    for (int i = 0; i < length; i++) { body[i].x = 8 - i; body[i].y = ROWS / 2; }
    dir_x = next_x = 1; dir_y = next_y = 0;
    score = 0;
    place_food();
}

static void set_state(int to);

static void step(int unused) {
    (void)unused;
    dir_x = next_x; dir_y = next_y;
    int nx = body[0].x + dir_x, ny = body[0].y + dir_y;
    int grow = nx == food.x && ny == food.y;
    // The tail moves out of the way this step unless the snake grows.
    int solid = grow ? length : length - 1;
    if (nx < 0 || ny < 0 || nx >= COLS || ny >= ROWS || occupied_by(nx, ny, solid)) {
        if (score > best) best = score;
        set_state(DEAD);
        return;
    }
    if (grow && length < MAX_LEN) length++;
    memmove(&body[1], &body[0], sizeof(Cell) * (size_t)(length - 1));
    body[0].x = nx; body[0].y = ny;
    if (grow) { score += 10; place_food(); }
}

static void itoa10(int v, char* out) {
    char t[12]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *out++ = t[--n];
    *out = 0;
}

static void set_state(int to) {
    state = to;
    easyui.stoptimer(timer);
    timer = to == PLAYING ? easyui.settimer(STEP_MS, step) : 0;
    easyui.redraw();
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t t) {
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) out |= (((a >> s & 255u) * (255u - t) + (b >> s & 255u) * t) / 255u) << s;
    return out;
}

static void centered(int y, const char* text, int size, uint32_t color) {
    easyui.drawtext((easyui.width() - easyui.textwidth(text, size)) / 2, y, text, color, size);
}

static void draw(int unused) {
    (void)unused;
    const easyui_theme_t* th = easyui.theme();
    const uint32_t field = th->surface | 0xFF000000u, accent = th->accent;
    easyui.fillrect(0, HEAD, COLS * CELL, ROWS * CELL, field);
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++)
            if ((x + y) & 1) easyui.fillrect(x * CELL, HEAD + y * CELL, CELL, CELL, mix(field, th->text, 8));
    easyui.fillrect(0, HEAD - 1, COLS * CELL, 1, th->border);
    easyui.fillcircle(food.x * CELL + CELL / 2, HEAD + food.y * CELL + CELL / 2, CELL / 2 - 2, 0xFFE35D6Au);
    for (int i = length - 1; i >= 0; i--) {
        const int x = body[i].x * CELL, y = HEAD + body[i].y * CELL;
        const uint32_t c = i ? mix(accent, field, (uint32_t)(i * 110 / length)) : mix(accent, 0xFF000000u, 40);
        easyui.fillroundrect(x + 1, y + 1, CELL - 2, CELL - 2, i ? 4 : 6, c);
        /* closes the gap to the cell before */
        if (i) easyui.fillrect((body[i].x + body[i - 1].x) * CELL / 2 + 3, HEAD + (body[i].y + body[i - 1].y) * CELL / 2 + 3, CELL - 6, CELL - 6, c);
    }
    char line[48] = "Score ", num[12];
    itoa10(score, num); strcpy(line + strlen(line), num);
    easyui.drawtext(14, 15, line, th->text, 1);
    strcpy(line, "Best "); itoa10(best, num); strcpy(line + strlen(line), num);
    easyui.drawtext(COLS * CELL - 14 - easyui.textwidth(line, 1), 15, line, th->muted, 1);
    if (state != PLAYING) {
        const int y = HEAD + ROWS * CELL / 2 - 46;
        easyui.fillroundrect(COLS * CELL / 2 - 150, y, 300, 92, 10, th->border | 0xFF000000u);
        easyui.fillroundrect(COLS * CELL / 2 - 149, y + 1, 298, 90, 9, th->background | 0xFF000000u);
        centered(y + 22, state == READY ? "Snake" : state == PAUSED ? "Paused" : "Game over", 2, th->text);
        centered(y + 54, state == READY ? "Press Space, then steer with the arrow keys"
                       : state == PAUSED ? "Press Space to go on" : "Press Space to play again", 1, th->muted);
    }
}

static void on_key(int value) {
    const int key = value & 0xFF;
    const long k = key >= 4 && key <= 39 ? mos_syscall(SYS_USB, SYS_USB_KEY_TO_ASCII, key, 0) : 0;
    int x = 0, y = 0;
    if (key == EASYUI_KEY_SPACE || key == EASYUI_KEY_ENTER) {
        if (state == DEAD) reset();
        set_state(state == PLAYING ? PAUSED : PLAYING);
        return;
    }
    if (key == EASYUI_KEY_RIGHT || k == 'd') x = 1;
    else if (key == EASYUI_KEY_LEFT || k == 'a') x = -1;
    else if (key == EASYUI_KEY_DOWN || k == 's') y = 1;
    else if (key == EASYUI_KEY_UP || k == 'w') y = -1;
    else return;
    if (state == READY) set_state(PLAYING);
    if (state != PLAYING || (x && dir_x == -x) || (y && dir_y == -y)) return;
    next_x = x; next_y = y;
}

int main(void) {
    if (!easyui.init("Snake", COLS * CELL, ROWS * CELL + HEAD)) return 1;
    mos_window_set_resizable(easyui.window(), false);
    int canvas = easyui.createcanvas(0, 0, COLS * CELL, ROWS * CELL + HEAD);
    easyui.recallfunc(canvas, ONDRAW, draw);
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    reset();
    return easyui.run();
}
