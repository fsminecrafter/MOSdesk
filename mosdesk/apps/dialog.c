/*
 * dialog.c - message, warning, error and crash pop-ups
 *
 *     mos_dialog <message|warning|error|crash> <title> [text] [details] [program]
 *
 * Bundled with MOSdesk as 0:/programs/mos_dialog.run. Programs show one with
 * mos_popup() (popup.h in the SDK), the Terminal with `popup`, and mosWM
 * starts the crash kind whenever a program crashes. `details` is a small
 * second text (where it crashed); `program` adds an "Open again" button that
 * starts that program.
 *
 * Enter, Space, Escape or the close button dismiss it.
 */
#include "easyui.h"
#include "string.h"
#include "graphics.h"
#include "../settings.h"
#include "window.h"

#define W         440
#define PAD       22
#define ICON      44
#define TEXT_X    (PAD + ICON + 18)
#define TEXT_W    (W - TEXT_X - PAD)
#define BUTTON_W  100
#define BUTTON_H  32
#define LINE_H    18

static int kind, canvas, ok, keys_on;
static const char *title = "", *text = "", *details = "", *program = "";

/* How much of `s` fits on one line of `width` pixels, breaking at a space
 * when there is one. */
static int line_fit(const char* s, int width, char* line, int cap) {
    int n = 0, space = -1;
    while (s[n] && s[n] != '\n' && n < cap - 1) {
        line[n] = s[n];
        line[n + 1] = '\0';
        if (easyui.textwidth(line, 1) > width) break;
        if (s[n] == ' ') space = n;
        n++;
    }
    if (s[n] && s[n] != '\n' && space > 0) n = space;
    if (!n && s[0] && s[0] != '\n') n = 1;
    line[n] = '\0';
    return n;
}

/* Draws (or only measures) wrapped text; returns the y below it. */
static int paragraph(int x, int y, int width, const char* s, uint32_t color, int draw) {
    char line[128];
    for (int count = 0; *s && count < 14; count++) {
        int n = line_fit(s, width, line, (int)sizeof line);
        if (draw) easyui.drawtext(x, y, line, color, 1);
        y += LINE_H;
        s += n;
        if (*s == ' ' || *s == '\n') s++;
    }
    return y;
}

static int content(int draw) {
    const easyui_theme_t* t = easyui.theme();
    int y = PAD - 2;
    char line[128];
    if (draw) easyui.drawalerticon(kind, PAD, PAD, ICON);
    const char* s = title;
    for (int count = 0; *s && count < 3; count++) {
        /* Titles are drawn at size 2: measure them at that size. */
        int n = 0, space = -1;
        while (s[n] && s[n] != '\n' && n < (int)sizeof line - 1) {
            line[n] = s[n];
            line[n + 1] = '\0';
            if (easyui.textwidth(line, 2) > TEXT_W) break;
            if (s[n] == ' ') space = n;
            n++;
        }
        if (s[n] && s[n] != '\n' && space > 0) n = space;
        if (!n && s[0] != '\n') n = 1;
        line[n] = '\0';
        if (draw) easyui.drawtext(TEXT_X, y, line, t->text, 2);
        y += 25;
        s += n;
        if (*s == ' ' || *s == '\n') s++;
    }
    y += 5;
    y = paragraph(TEXT_X, y, TEXT_W, text, t->text, draw);
    if (details[0]) y = paragraph(TEXT_X, y + 8, TEXT_W, details, t->muted, draw);
    if (y < PAD + ICON) y = PAD + ICON;
    return y;
}

static void on_draw(int v) { (void)v; content(1); }
static void on_ok(int v) { (void)v; easyui.quit(); }
static void on_again(int v) {
    (void)v;
    if (mos_exec(program, 0, 0) < 0) {
        easyui.alert(EASYUI_ALERT_ERROR, "Could not open it", program);
        return;
    }
    easyui.quit();
}
/* A pop-up can appear while someone is typing in another window: keys count
 * only after it has been on screen for a moment. */
static void on_ready(int timer) {
    easyui.stoptimer(timer);
    keys_on = 1;
    easyui.setfocus(ok);
}
static void on_key(int v) {
    int key = v & 0xFF;
    if (!keys_on) return;
    if (key == EASYUI_KEY_ENTER || key == EASYUI_KEY_ESCAPE) easyui.quit();
}

int main(int argc, char** argv) {
    static const char* const kinds[] = {"message", "warning", "error", "crash"};
    static const char* const window_titles[] = {"Message", "Warning", "Error", "Program crashed"};
    for (int i = 0; argc > 1 && i < 4; i++) if (!strcmp(argv[1], kinds[i])) kind = i;
    if (argc > 2) title = argv[2];
    if (argc > 3) text = argv[3];
    if (argc > 4) details = argv[4];
    if (argc > 5 && mos_exists(argv[5]) == 1) program = argv[5];
    if (!title[0]) title = window_titles[kind];

    if (!easyui.init(window_titles[kind], W, 200)) {
        /* No desktop: say it on the terminal. */
        mos_puts(kinds[kind]); mos_puts(": "); mos_puts(title); mos_puts("\n");
        if (text[0]) { mos_puts(text); mos_puts("\n"); }
        if (details[0]) { mos_puts(details); mos_puts("\n"); }
        return 1;
    }
    /* The height follows from the text, which can only be measured now. */
    int body = content(0) + 18, height = body + BUTTON_H + 2 * 14;
    int x = 120, y = 80;
    syscall_graphics_info_t screen;
    if (mos_graphics_info(&screen) == SYS_SUCCESS) {
        /* Centred, a little above the middle. */
        mosdesk_settings_t settings = mosdesk_settings_load();
        uint32_t scale = mosdesk_display_scale(settings.display_scale,
                                               screen.width, screen.height);
        screen.width /= scale;
        screen.height /= scale;
        x = ((int)screen.width - W) / 2;
        y = ((int)screen.height - height) * 2 / 5;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
    }
    mos_window_set_bounds(easyui.window(), (uint32_t)x, (uint32_t)y, W, (uint32_t)height);
    mos_window_set_resizable(easyui.window(), false);
    canvas = easyui.createcanvas(0, 0, W, body);
    easyui.recallfunc(canvas, ONDRAW, on_draw);
    ok = easyui.createbutton(W - PAD - BUTTON_W, body + 14, BUTTON_W, BUTTON_H,
                                 program[0] ? "Close" : "OK");
    easyui.recallfunc(ok, ONCLICK, on_ok);
    if (program[0]) {
        int again = easyui.createbutton(W - PAD - 2 * BUTTON_W - 12, body + 14, BUTTON_W,
                                        BUTTON_H, "Open again");
        easyui.setstyle(again, EASYUI_SECONDARY);
        easyui.recallfunc(again, ONCLICK, on_again);
    }
    easyui.recallfunc(EASYUI_WINDOW, ONKEY, on_key);
    easyui.settimer(500, on_ready);
    return easyui.run();
}
