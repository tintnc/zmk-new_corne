/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <lvgl.h>

/* Portrait size, as seen on the keyboard. The panel itself is mounted sideways. */
#define GFX_W 68
#define GFX_H 160

/* All functions must run on the display work queue. "white" is the light LCD colour. */
void gfx_init(lv_obj_t *parent);
void gfx_clear(bool white);
void gfx_pixel(int x, int y, bool white);
void gfx_rect(int x, int y, int w, int h, bool white);
void gfx_box(int x, int y, int w, int h, bool white);
/* 3x5 pixel font, 4 pixels per character */
void gfx_tiny(int x, int y, const char *text, bool white, int scale);
void gfx_tiny_center(int y, const char *text, bool white, int scale);
int gfx_tiny_width(const char *text, int scale);
/* 8x8 pixel font */
void gfx_text(int x, int y, const char *text, bool white);
/* Push the picture to the screen, only if it changed */
void gfx_flush(void);
