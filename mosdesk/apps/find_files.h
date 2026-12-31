#ifndef MOSDESK_FIND_FILES_H
#define MOSDESK_FIND_FILES_H

/* Start pages: lists the user's files of one kind (".vid", or several with a
 * ; between them) from the
 * home folder, the folders in it and the top of the disk, as items of an
 * easyui start page. */

#include "easyui.h"
#include "string.h"
#include "../settings.h"

#define FIND_PATH 256

static inline int find_ends_with(const char* name, const char* ending) {
    size_t n = strlen(name), e = strlen(ending);
    if (n <= e) return 0;
    for (size_t i = 0; i < e; i++) {
        char c = name[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != ending[i]) return 0;
    }
    return 1;
}

/* One of several endings: ".png;.jpg". */
static inline int find_ends_with_any(const char* name, const char* endings) {
    char one[16];
    while (*endings) {
        size_t n = 0;
        for (; *endings && *endings != ';'; endings++) if (n + 1 < sizeof one) one[n++] = *endings;
        one[n] = '\0';
        if (n && find_ends_with(name, one)) return 1;
        if (*endings) endings++;
    }
    return 0;
}

static inline void find_join(char* out, const char* folder, const char* name) {
    size_t n = 0;
    for (; folder[n] && n + 1 < FIND_PATH; n++) out[n] = folder[n];
    if (n && out[n - 1] != '/' && n + 1 < FIND_PATH) out[n++] = '/';
    for (; *name && n + 1 < FIND_PATH; name++) out[n++] = *name;
    out[n] = '\0';
}

/* Adds the files of `folder`; with `depth` also those one level down. */
static inline void find_in(easyui_widget page, const char* folder, const char* ending, int max, int depth) {
    syscall_dirent_t* list = (syscall_dirent_t*)malloc(sizeof(syscall_dirent_t) * 128u);
    if (!list) return;
    char path[FIND_PATH];
    long n = mos_listdir(folder, list, 128);
    for (int pass = 0; pass < (depth ? 2 : 1); pass++) {
        for (long i = 0; i < n && i < 128 && easyui.itemcount(page) < max; i++) {
            const int dir = list[i].type == SYSCALL_DIRENT_TYPE_DIR;
            if (list[i].hidden || list[i].name[0] == '.' || dir != pass) continue;
            find_join(path, folder, list[i].name);
            if (dir) find_in(page, path, ending, max, 0);
            else if (find_ends_with_any(list[i].name, ending)) easyui.additem(page, path);
        }
    }
    free(list);
}

static inline void find_files(easyui_widget page, const char* ending) {
    char home[FIND_PATH];
    mosdesk_settings_t settings = mosdesk_settings_load();
    easyui.clearitems(page);
    if (mosdesk_user_path(home, sizeof home, settings.username, 0)) find_in(page, home, ending, 6, 1);
    find_in(page, "0:/", ending, 6, 0);
}

/* The user's folder for pictures, videos... ("Pictures"), or 0 (easyui's
 * pickers then start in the home folder). */
static inline const char* find_user_folder(const char* name) {
    static char path[FIND_PATH];
    mosdesk_settings_t settings = mosdesk_settings_load();
    return mosdesk_user_path(path, sizeof path, settings.username, name) && mos_is_dir(path) == 1 ? path : 0;
}

#endif
