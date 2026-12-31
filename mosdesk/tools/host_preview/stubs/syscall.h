#pragma once
/* Host stub of the Minimal-OS SDK syscall header: only what MOSdesk uses. */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#define SYS_SUCCESS 0ull
#define SYS_ERR_AGAIN ((uint64_t)-2)
#define SYS_ERR_BUSY ((uint64_t)-3)
#define SYS_OPEN 10u
#define SYS_READ 11u
#define SYS_CLOSE 12u
#define SYS_SIZE 13u
#define SYS_SEEK 14u
#define SYS_FWRITE 15u
#define SYS_GETTIME 16u
#define SYS_UPTIME 4u
#define SYS_HEAP 17u
#define SYS_O_RDONLY 0u
uint64_t mos_syscall(uint64_t n, uint64_t a, uint64_t b, uint64_t c);
uint64_t mos_syscall1(uint64_t n, uint64_t a);
uint64_t mos_syscall3(uint64_t n, uint64_t a, uint64_t b, uint64_t c);
/* --- additions: newer syscalls used by current mosWM --- */
#define SYS_ERR_NOTFOUND ((uint64_t)-4)
#define SYS_RANDOM 90u
#define SYS_USB 91u
#define SYS_USB_KEY_TO_ASCII 1u
#define SYS_LISTDIR 92u
#define SYS_EXEC 33u
#define SYSCALL_DIRENT_TYPE_FILE 1u
#define SYSCALL_DIRENT_TYPE_DIR 2u
#define SYSCALL_DIRENT_TYPE_EXECUTABLE 3u
#define SYSCALL_DIRENT_NAME_SIZE 64u
typedef struct { char name[64]; uint32_t type; uint32_t hidden; } syscall_dirent_t;
/* --- additions: file operations and right-click used by the shell --- */
#define SYS_EXISTS 9u
#define SYS_RMDIR 21u
#define SYS_GET_METADATA 22u
/* --- additions: the user folders (0:/users/<username>/...) --- */
#define SYS_IS_DIR 93u
#define SYS_MKDIR 94u
#define SYSCALL_MOUSE_BTN_RIGHT (1u << 1)
typedef struct {
    char filetype[64];
    char fileformat[16];
    uint32_t data_length;
    uint8_t runnable;
    uint8_t hidden;
    uint64_t entrypoint;
    char created_date[32];
    char last_changed[32];
} syscall_file_metadata_t;
/* --- additions: the panel's sound menu (SYS_AUDIO_MIXER) --- */
#define SYS_AUDIO_MIXER 43
#define SYS_AUDIO_MIXER_GET    1u
#define SYS_AUDIO_MIXER_VOLUME 2u
#define SYS_AUDIO_MIXER_MUTE   3u
#define SYS_AUDIO_MIXER_OUTPUT 4u
#define SYSCALL_AUDIO_MAX_OUTPUTS 8u
#define SYSCALL_AUDIO_OUTPUT_NAME 40u
typedef struct {
    uint32_t op;
    uint32_t value;
    uint32_t volume;
    uint32_t muted;
    uint32_t output_count;
    int32_t output;
    char driver[24];
    char outputs[SYSCALL_AUDIO_MAX_OUTPUTS][SYSCALL_AUDIO_OUTPUT_NAME];
} syscall_audio_mixer_t;

/* --- the displays (copied from the SDK) --- */
#define SYS_DISPLAY 58
#define SYS_DISPLAY_COUNT 1u
#define SYS_DISPLAY_INFO  2u
#define SYS_DISPLAY_MODES 3u
#define SYS_DISPLAY_SET   4u
#define SYS_DISPLAY_LAYOUT  5u
#define SYS_DISPLAY_CHANGES 6u
#define SYS_DISPLAY_MAX 8u
#define SYS_DISPLAY_MODES_MAX 64u

#define SYS_DISPLAY_SET_NOW   (1u << 0)  // switch now (SYS_DISPLAY_CAN_SWITCH); the window
                                         // manager then reads SYS_GRAPHICS_INFO again
#define SYS_DISPLAY_SET_SAVE  (1u << 1)  // keep it for the next starts (SYS_DISPLAY_CAN_SAVE)
#define SYS_DISPLAY_SET_TRIAL (1u << 2)  // with SAVE: only for the next start, unless that one
                                         // saves it again (SYS_DISPLAY_ON_TRIAL)
#define SYS_DISPLAY_SET_DRIVER (1u << 3) // alone: the user sees a picture, so keep the display
                                         // driver being tried (SYS_DISPLAY_DRIVER_TRIAL)

#define SYS_DISPLAY_CAN_SWITCH (1u << 0)
#define SYS_DISPLAY_CAN_SAVE   (1u << 1)
#define SYS_DISPLAY_ON_TRIAL   (1u << 2)  // this start tries wanted_width x wanted_height: ask
                                          // the user, and SAVE it if they want to keep it

#define SYS_DISPLAY_SHOWN      (1u << 3)  // it shows a part of the desktop
#define SYS_DISPLAY_DRIVER_TRIAL (1u << 4)  // the graphics card's display driver is used for the
                                            // first time: ask the user. Without a
                                            // SYS_DISPLAY_SET_DRIVER the PC restarts, without the
                                            // driver, in trial_ms

#define SYS_DISPLAY_MODE_CURRENT   (1u << 0)
#define SYS_DISPLAY_MODE_PREFERRED (1u << 1)  // the screen's own, as far as it is known

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t refresh_mhz;      // thousandths of a hertz, 0 = not known
    uint32_t flags;            // SYS_DISPLAY_MODE_*
} syscall_display_mode_t;

typedef struct {
    uint32_t size;             // sizeof(syscall_display_info_t)
    uint32_t flags;            // SYS_DISPLAY_CAN_* | SYS_DISPLAY_ON_TRIAL
    uint32_t width;            // now
    uint32_t height;
    uint32_t refresh_mhz;      // 0 = not known
    uint32_t saved_width;      // for the next starts, 0 = the screen's own
    uint32_t saved_height;
    uint32_t wanted_width;     // ON_TRIAL: what this start asked for (compare with width)
    uint32_t wanted_height;
    int32_t  x;                // where it is on the desktop
    int32_t  y;
    uint32_t trial_ms;         // DRIVER_TRIAL
    uint32_t reserved[4];
    char     name[32];         // the screen's name, "" = not known
    char     adapter[64];      // the graphics card
} syscall_display_info_t;

typedef struct {
    uint32_t display;
    int32_t  x;                // its top left corner on the desktop, from 0
    int32_t  y;
    uint32_t reserved;
} syscall_display_place_t;
