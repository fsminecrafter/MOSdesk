#pragma once
#include "syscall.h"
uint64_t mos_display_info(uint32_t display, syscall_display_info_t* info);
uint32_t mos_display_modes(uint32_t display, syscall_display_mode_t* modes, uint32_t max);
uint64_t mos_display_set(uint32_t display, uint32_t width, uint32_t height, uint32_t flags);
uint32_t mos_display_count(void);
uint64_t mos_display_set_mode(uint32_t display, uint32_t width, uint32_t height, uint32_t refresh_mhz, uint32_t flags);
uint64_t mos_display_layout(const syscall_display_place_t* places, uint32_t count);
uint64_t mos_display_changes(void);
/* What the harness pretends to have (sdk_impl.c). */
#include <stdbool.h>
typedef struct { char name[32]; uint32_t width, height, refresh_mhz; bool shown; int32_t x, y; } harness_display_t;
extern harness_display_t harness_displays[4];
extern uint32_t harness_display_count;
