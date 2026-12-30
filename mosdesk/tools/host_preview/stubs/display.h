#pragma once
#include "syscall.h"
uint64_t mos_display_info(uint32_t display, syscall_display_info_t* info);
uint32_t mos_display_modes(uint32_t display, syscall_display_mode_t* modes, uint32_t max);
uint64_t mos_display_set(uint32_t display, uint32_t width, uint32_t height, uint32_t flags);
