/*
 * Clock - an analogue clock, the date, and a stopwatch.
 *
 * Reads the kernel's clock through SYS_GETTIME, in the time zone and format
 * chosen in Settings > Time, and wakes up once a second.
 */
#include "easyui.h"
#include "../settings.h"
#include "string.h"

typedef struct {          // datetime_t from the kernel's time.h
    uint16_t year;
    uint8_t month, day, hour, minute, second;
} datetime_t;

#define BUTTON_H 34

static int face, start, reset;
static mosdesk_settings_t settings;
static int running;
static long run_since, run_total;       /* milliseconds */

/* sine * 1024 of an angle in 1/3600 turns */
static int sine(int a) {
    a %= 3600;
    if (a < 0) a += 3600;
    const int sign = a >= 1800 ? -1 : 1;
    if (a >= 1800) a -= 1800;
    /* Bhaskara's formula, exact enough for a clock hand */
    const int64_t p = (int64_t)a * (1800 - a);
    return sign * (int)(1024 * 4 * p / (5 * 810000 - p));
}

/* A line with round ends from (x, y), at angle `a`, from `from` to `to`
 * pixels away from it; `thick` in 1/8 pixels. */
static void hand(int x, int y, int a, int from, int to, int thick, uint32_t color) {
    uint32_t* px = easyui.pixels();
    const int W = easyui.width(), H = easyui.height();
    const int64_t x0 = x * 64 + (int64_t)sine(a) * from / 16, y0 = y * 64 - (int64_t)sine(a + 900) * from / 16;
    const int64_t x1 = x * 64 + (int64_t)sine(a) * to / 16, y1 = y * 64 - (int64_t)sine(a + 900) * to / 16;
    const int64_t dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy ? dx * dx + dy * dy : 1;
    const int half = thick * 4, pad = half / 64 + 2;
    int left = (int)((x0 < x1 ? x0 : x1) / 64) - pad, right = (int)((x0 > x1 ? x0 : x1) / 64) + pad;
    int top = (int)((y0 < y1 ? y0 : y1) / 64) - pad, bottom = (int)((y0 > y1 ? y0 : y1) / 64) + pad;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right >= W) right = W - 1;
    if (bottom >= H) bottom = H - 1;
    for (int py = top; py <= bottom; py++) {
        for (int pxx = left; pxx <= right; pxx++) {
            const int64_t ax = pxx * 64 + 32 - x0, ay = py * 64 + 32 - y0;
            int64_t t = ax * dx + ay * dy;
            if (t < 0) t = 0;
            if (t > len2) t = len2;
            const int64_t ex = ax - dx * t / len2, ey = ay - dy * t / len2, d2 = ex * ex + ey * ey;
            if (d2 > (int64_t)(half + 40) * (half + 40)) continue;
            int64_t r = 0, bit = 1 << 20, v = d2;
            while (bit > v) bit >>= 2;
            for (; bit; bit >>= 2) {
                if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
                else r >>= 1;
            }
            int cover = (half - (int)r) * 4 + 128;
            if (cover <= 0) continue;
            if (cover > 255) cover = 255;
            uint32_t* p = px + (size_t)py * (size_t)W + pxx;
            uint32_t out = *p & 0xFF000000u;
            for (int s = 0; s < 24; s += 8)
                out |= (((*p >> s & 255u) * (255u - (uint32_t)cover) + (color >> s & 255u) * (uint32_t)cover + 127u) / 255u) << s;
            *p = out | 0xFF000000u;
        }
    }
}

static void two(char* out, long v) {
    out += strlen(out);
    out[0] = (char)('0' + v / 10 % 10); out[1] = (char)('0' + v % 10); out[2] = '\0';
}
static void centered(int y, const char* text, int px, uint32_t color) {
    easyui.drawtextfont((easyui.width() - easyui.textwidthfont(text, EASYUI_FONT_MEDIUM, px)) / 2, y, text, color, EASYUI_FONT_MEDIUM, px);
}

static int leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int month_days(int y, int m) {
    static const uint8_t days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && leap(y) ? 29 : days[m - 1];
}

/* The clock in the user's time zone. */
static datetime_t local_time(void) {
    datetime_t t;
    mos_syscall(SYS_GETTIME, (long)(uintptr_t)&t, 0, 0);
    if (t.month < 1 || t.month > 12) t.month = 1;
    int minutes = t.hour * 60 + t.minute + settings.utc_offset_minutes;
    if (minutes < 0) {
        minutes += 1440;
        if (t.day > 1) t.day--;
        else {
            if (t.month > 1) t.month--;
            else { t.month = 12; t.year--; }
            t.day = (uint8_t)month_days(t.year, t.month);
        }
    } else if (minutes >= 1440) {
        minutes -= 1440;
        if (t.day < month_days(t.year, t.month)) t.day++;
        else {
            t.day = 1;
            if (t.month < 12) t.month++;
            else { t.month = 1; t.year++; }
        }
    }
    t.hour = (uint8_t)(minutes / 60); t.minute = (uint8_t)(minutes % 60);
    return t;
}

static void draw(int unused) {
    (void)unused;
    static const char* const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* const months[] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                          "September", "October", "November", "December" };
    const easyui_theme_t* th = easyui.theme();
    const datetime_t t = local_time();
    const int W = easyui.width(), H = easyui.height(), text_h = 78;
    int room = H - BUTTON_H - 32 - text_h;
    int r = (W < room ? W : room) / 2 - 14;
    const int cx = W / 2, cy = 14 + r;
    if (r >= 24) {
        easyui.fillcircle(cx, cy, r + 2, th->border | 0xFF000000u);
        easyui.fillcircle(cx, cy, r, th->surface | 0xFF000000u);
        for (int i = 0; i < 60; i++) {
            const int hour = i % 5 == 0;
            if (!hour && r < 60) continue;
            hand(cx, cy, i * 60, r - (hour ? r / 9 + 6 : 10), r - 6, hour ? 20 : 9, hour ? th->text : th->muted);
        }
        hand(cx, cy, t.hour % 12 * 300 + t.minute * 5, 0, r / 2, r / 6 + 20, th->text);
        hand(cx, cy, t.minute * 60 + t.second, 0, r * 3 / 4, r / 10 + 16, th->text);
        hand(cx, cy, t.second * 60, -(r / 7), r * 5 / 6, 12, th->accent);
        easyui.fillcircle(cx, cy, r / 22 + 2, th->accent);
    }
    char line[64] = "";
    if (running || run_total) {
        const long ms = run_total + (running ? mos_uptime() - run_since : 0);
        two(line, ms / 3600000); strcpy(line + strlen(line), ":");
        two(line, ms / 60000 % 60); strcpy(line + strlen(line), ":");
        two(line, ms / 1000 % 60);
        if (!running) { strcpy(line + strlen(line), "."); two(line, ms / 10 % 100); }
    } else {
        const int h = settings.clock_24h ? t.hour : t.hour % 12 ? t.hour % 12 : 12;
        two(line, h); strcpy(line + strlen(line), ":");
        two(line, t.minute); strcpy(line + strlen(line), ":");
        two(line, t.second);
        if (!settings.clock_24h) strcpy(line + strlen(line), t.hour < 12 ? " AM" : " PM");
    }
    const int y = H - BUTTON_H - 24 - text_h + 8;
    centered(y, line, 28, th->text);
    /* Sakamoto's day of the week */
    static const uint8_t shift[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    const int yy = t.year - (t.month < 3);
    char date[64] = "", num[8] = "";
    strcpy(date, running || run_total ? "Stopwatch" : days[(yy + yy / 4 - yy / 100 + yy / 400 + shift[t.month - 1] + t.day) % 7]);
    if (!running && !run_total) {
        strcpy(date + strlen(date), ", ");
        two(num, t.day);
        strcpy(date + strlen(date), num[0] == '0' ? num + 1 : num);
        strcpy(date + strlen(date), " "); strcpy(date + strlen(date), months[t.month - 1]);
        strcpy(date + strlen(date), " "); two(date, t.year / 100); two(date, t.year % 100);
    }
    centered(y + 40, date, 14, th->muted);
}

/* A little after each full second, so the time is never shown late. */
static void tick(int timer) {
    static int seconds;
    (void)timer;
    if (++seconds % 5 == 0) settings = mosdesk_settings_load();
    easyui.redraw();
}

static void on_start(int v) {
    (void)v;
    if (running) run_total += mos_uptime() - run_since;
    else run_since = mos_uptime();
    running = !running;
    easyui.settext(start, running ? "Stop" : "Start stopwatch");
    easyui.seticon(start, running ? EASYUI_ICON_PAUSE : EASYUI_ICON_PLAY);
    easyui.setvisible(reset, running || run_total);
}
static void on_reset(int v) {
    (void)v;
    running = 0;
    run_total = 0;
    easyui.settext(start, "Start stopwatch");
    easyui.seticon(start, EASYUI_ICON_PLAY);
    easyui.setvisible(reset, 0);
}

static void layout(int v) {
    (void)v;
    const int W = easyui.width(), y = easyui.height() - BUTTON_H - 16;
    easyui.setposition(start, W / 2 - (running || run_total ? 154 : 90), y);
    easyui.setsize(start, running || run_total ? 150 : 180, BUTTON_H);
    easyui.setposition(reset, W / 2 + 4, y);
}
static void start_clicked(int v) { on_start(v); layout(0); }
static void reset_clicked(int v) { on_reset(v); layout(0); }

int main(void) {
    settings = mosdesk_settings_load();
    if (!easyui.init("Clock", 340, 440)) return 1;
    face = easyui.createcanvas(0, 0, easyui.width(), easyui.height());
    easyui.setanchor(face, EASYUI_ANCHOR_LEFT | EASYUI_ANCHOR_RIGHT | EASYUI_ANCHOR_TOP | EASYUI_ANCHOR_BOTTOM);
    easyui.recallfunc(face, ONDRAW, draw);
    start = easyui.createbutton(0, 0, 180, BUTTON_H, "Start stopwatch");
    reset = easyui.createbutton(0, 0, 150, BUTTON_H, "Reset");
    easyui.setstyle(start, EASYUI_SECONDARY);
    easyui.setstyle(reset, EASYUI_SECONDARY);
    easyui.seticon(start, EASYUI_ICON_PLAY);
    easyui.seticon(reset, EASYUI_ICON_REFRESH);
    easyui.setvisible(reset, 0);
    easyui.recallfunc(start, ONCLICK, start_clicked);
    easyui.recallfunc(reset, ONCLICK, reset_clicked);
    easyui.recallfunc(EASYUI_WINDOW, ONRESIZE, layout);
    layout(0);
    /* start on a full second */
    const datetime_t first = local_time();
    for (int i = 0; i < 60 && local_time().second == first.second; i++) mos_sleep(17);
    easyui.settimer(1000, tick);
    return easyui.run();
}
