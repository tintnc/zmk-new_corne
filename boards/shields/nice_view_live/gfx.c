/*
 * SPDX-License-Identifier: MIT
 */

#include <string.h>
#include "gfx.h"

#define PALETTE_SIZE 8
#define STRIDE (GFX_H / 8)
#define PIXELS_SIZE (STRIDE * GFX_W)

/*
 * LVGL 1-bit indexed image: two palette colours, then the pixels.
 * The colours are swapped because Zephyr's LVGL driver inverts them for this
 * panel: LVGL white comes out black. In our pixels, 1 is white on the glass.
 */
static uint8_t image[PALETTE_SIZE + PIXELS_SIZE] = {
    0xff, 0xff, 0xff, 0xff, /* 0: black on the panel */
    0x00, 0x00, 0x00, 0xff, /* 1: white on the panel */
};
static uint8_t back[PIXELS_SIZE];

static const lv_img_dsc_t image_dsc = {
    .header.cf = LV_IMG_CF_INDEXED_1BIT,
    .header.w = GFX_H,
    .header.h = GFX_W,
    .data_size = sizeof(image),
    .data = image,
};
static lv_obj_t *img;

void gfx_init(lv_obj_t *parent) {
    img = lv_img_create(parent);
    lv_img_set_src(img, &image_dsc);
    lv_obj_align(img, LV_ALIGN_TOP_LEFT, 0, 0);
}

void gfx_clear(bool white) { memset(back, white ? 0xff : 0x00, sizeof(back)); }

void gfx_pixel(int x, int y, bool white) {
    if (x < 0 || x >= GFX_W || y < 0 || y >= GFX_H) {
        return;
    }
    const int col = GFX_H - 1 - y;
    uint8_t *byte = &back[x * STRIDE + col / 8];
    const uint8_t mask = 0x80 >> (col % 8);
    *byte = white ? (*byte | mask) : (*byte & ~mask);
}

void gfx_rect(int x, int y, int w, int h, bool white) {
    for (int i = x; i < x + w; i++) {
        for (int j = y; j < y + h; j++) {
            gfx_pixel(i, j, white);
        }
    }
}

void gfx_box(int x, int y, int w, int h, bool white) {
    gfx_rect(x, y, w, 1, white);
    gfx_rect(x, y + h - 1, w, 1, white);
    gfx_rect(x, y, 1, h, white);
    gfx_rect(x + w - 1, y, 1, h, white);
}

/* Five rows of three pixels each, one octal digit per row, top row first */
static uint16_t tiny_glyph(char c) {
    static const uint16_t letters[26] = {
        075755, 065656, 034443, 065556, 074647, 074644, 034553, 055755, 072227,
        011152, 055655, 044447, 057755, 065555, 025552, 065644, 025563, 065655,
        034216, 072222, 055557, 055552, 055775, 055255, 055222, 071247};
    static const uint16_t digits[10] = {075557, 026227, 071747, 071717, 055711,
                                        074717, 074757, 071111, 075757, 075717};

    if (c >= 'a' && c <= 'z') {
        c -= 'a' - 'A';
    }
    if (c >= 'A' && c <= 'Z') {
        return letters[c - 'A'];
    }
    if (c >= '0' && c <= '9') {
        return digits[c - '0'];
    }
    switch (c) {
    case '+':
        return 002720;
    case '-':
        return 000700;
    case '?':
        return 071202;
    default:
        return 0;
    }
}

void gfx_tiny(int x, int y, const char *text, bool white, int scale) {
    for (; *text; text++, x += 4 * scale) {
        const uint16_t glyph = tiny_glyph(*text);
        for (int bit = 0; bit < 15; bit++) {
            if (glyph & (1 << (14 - bit))) {
                gfx_rect(x + (bit % 3) * scale, y + (bit / 3) * scale, scale, scale, white);
            }
        }
    }
}

int gfx_tiny_width(const char *text, int scale) { return ((int)strlen(text) * 4 - 1) * scale; }

void gfx_tiny_center(int y, const char *text, bool white, int scale) {
    gfx_tiny((GFX_W - gfx_tiny_width(text, scale)) / 2, y, text, white, scale);
}

void gfx_text(int x, int y, const char *text, bool white) {
    const lv_font_t *font = &lv_font_unscii_8;

    for (; *text; text++, x += 8) {
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(font, &g, *text, 0)) {
            continue;
        }
        const uint8_t *bits = lv_font_get_glyph_bitmap(font, *text);
        if (bits == NULL) {
            continue;
        }
        for (int i = 0; i < g.box_w * g.box_h; i++) {
            if (bits[i / 8] & (0x80 >> (i % 8))) {
                gfx_pixel(x + g.ofs_x + i % g.box_w, y + 8 - g.ofs_y - g.box_h + i / g.box_w,
                          white);
            }
        }
    }
}

void gfx_flush(void) {
    if (memcmp(&image[PALETTE_SIZE], back, sizeof(back)) == 0) {
        return;
    }
    memcpy(&image[PALETTE_SIZE], back, sizeof(back));
    lv_obj_invalidate(img);
}
