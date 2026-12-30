/* The page cache and HTTPS trust. From the Mxplorer directory:
 *   gcc -DMX_HOST -I include -idirafter ../../Minimal-OS-SDK/include \
 *       tests/host/cache_test.c cache.c util.c -o /tmp/cache_test
 *   export MX_CACHE_DIR=$(mktemp -d); /tmp/cache_test && /tmp/cache_test old */
#include "mxplorer/cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cert_error, down;            /* what the pretend server does */

int mx_http_get_ex(const char* url, char* body, size_t capacity, size_t* length,
                   int insecure, char* error, size_t error_capacity, mx_http_info_t* info,
                   const char* etag, const char* last_modified) {
    (void)capacity; (void)error; (void)error_capacity; (void)etag; (void)last_modified;
    memset(info, 0, sizeof(*info));
    if (down) return 0;
    if (cert_error && !insecure) { info->cert_error = cert_error; return 0; }
    strcpy(body, cert_error ? "evil" : "good");
    *length = 4;
    info->status = 200;
    strcpy(info->content_type, "text/html");
    strcpy(info->final_url, url);
    return 1;
}
int mx_http_get(const char* url, char* body, size_t capacity, size_t* length, int insecure,
                char* error, size_t error_capacity, mx_http_info_t* info) {
    return mx_http_get_ex(url, body, capacity, length, insecure, error, error_capacity, info, "", "");
}

static int fails;
static void expect(const char* what, const char* want, int insecure) {
    char body[64] = "", error[64];
    size_t n = 0;
    int how;
    mx_http_info_t info;
    int ok = mx_cache_get("https://a.test/", body, sizeof(body), &n, insecure, error,
                          sizeof(error), &info, &how);
    body[n] = '\0';
    if (strcmp(ok ? body : "refused", want)) { printf("FAIL %s: %s\n", what, ok ? body : "refused"); fails++; }
}

int main(int argc, char** argv) {
    if (!getenv("MX_CACHE_DIR")) { puts("set MX_CACHE_DIR"); return 2; }
    if (argc > 1) {                     /* second run, see below */
        down = 1;
        expect("pages saved before HTTPS was checked are dropped", "refused", 0);
        puts(fails ? "cache: FAILED" : "cache: ok (old index)");
        return fails;
    }
    expect("first load", "good", 0);
    down = 1;       expect("offline copy", "good", 0);
    down = 0; cert_error = 4;
    expect("a bad certificate does not fall back to the copy", "refused", 0);
    expect("unsafe HTTPS loads", "evil", 1);
    cert_error = 0; down = 1;
    expect("the unsafe page was not kept", "good", 0);
    mx_cache_flush();
    /* Rewrite the index as an old version's, then start again. */
    char path[512];
    snprintf(path, sizeof(path), "%s/index.dat", getenv("MX_CACHE_DIR"));
    FILE* f = fopen(path, "r+b");
    if (!f) { puts("FAIL no index"); return 1; }
    fwrite("MXC1", 1, 4, f);
    fclose(f);
    puts(fails ? "cache: FAILED" : "cache: ok");
    return fails;
}
