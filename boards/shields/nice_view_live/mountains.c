/*
 * Right half: typing mountains. Each line is a few seconds of typing on this half.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <zmk/battery.h>
#include <zmk/display.h>
#include <zmk/display/status_screen.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/split/bluetooth/peripheral.h>
#include <zmk/usb.h>

#include "gfx.h"

#define BLACK false
#define WHITE true

#define LINE_SECONDS 3
#define LINES 19
#define LINE_GAP 6
#define FIRST_LINE_Y 34
#define MARGIN 3
#define WIDTH (GFX_W - 2 * MARGIN)
#define MAX_HEIGHT 22

#define COLUMNS 6
#define RATE_LINES 5  /* lines averaged for the keys per minute number */
#define QUIET_LINES 6 /* flat lines drawn before redrawing stops */

static atomic_t presses[COLUMNS];
static uint8_t lines[LINES][WIDTH]; /* oldest first */
static uint16_t recent[RATE_LINES];
static int quiet;
static bool ready;

static uint32_t next_random(uint32_t range) {
    static uint32_t state = 2463534242;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % range;
}

static int column_for(uint32_t position) {
    if (position >= 7 && position <= 12) {
        return position - 7;
    }
    if (position >= 22 && position <= 27) {
        return position - 22;
    }
    if (position >= 36 && position <= 41) {
        return position - 36;
    }
    if (position >= 45 && position <= 47) {
        return position - 45;
    }
    return 0; /* joystick, next to the inner column */
}

static void add_line(const int counts[COLUMNS]) {
    static const uint8_t height[] = {0, 4, 8, 11, 13, 15, 17, 18, 19, 20};
    static const uint8_t slope[] = {64, 58, 44, 28, 16, 9, 5, 3, 2, 1, 1}; /* bell curve */
    int shape[WIDTH] = {0}; /* height * 64 */
    int total = 0;

    for (int c = 0; c < COLUMNS; c++) {
        if (counts[c] == 0) {
            continue;
        }
        total += counts[c];
        const int peak = height[MIN(counts[c], (int)ARRAY_SIZE(height) - 1)];
        const int centre = 13 + c * 7 + (int)next_random(5) - 2;
        for (int d = -10; d <= 10; d++) {
            const int x = centre + d;
            if (x >= 0 && x < WIDTH) {
                shape[x] = MAX(shape[x], peak * slope[d < 0 ? -d : d]);
            }
        }
    }

    memmove(lines[0], lines[1], sizeof(lines) - sizeof(lines[0]));
    for (int x = 0; x < WIDTH; x++) {
        int h = (shape[x] + 32) / 64;
        if (h > 1) {
            h += (int)next_random(3) - 1; /* a little roughness */
        }
        lines[LINES - 1][x] = CLAMP(h, 0, MAX_HEIGHT);
    }

    memmove(recent, recent + 1, sizeof(recent) - sizeof(recent[0]));
    recent[RATE_LINES - 1] = total;
    quiet = total > 0 ? 0 : quiet + 1;
}

static bool usb_powered(void) {
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
    return zmk_usb_is_powered();
#else
    return false;
#endif
}

/* Same place and size as the battery on the left screen */
static void draw_battery(void) {
    const int level = MIN(zmk_battery_state_of_charge(), 100);
    char text[5];

    gfx_tiny(2, 3, "R", WHITE, 1);
    gfx_box(8, 2, 42, 7, WHITE);
    gfx_rect(10, 4, 38 * level / 100, 3, WHITE);
    snprintf(text, sizeof(text), "%d%s", level, usb_powered() && level < 100 ? "+" : "");
    gfx_tiny(52, 3, text, WHITE, 1);
}

static void draw(void) {
    char text[12];
    int rate = 0;

    gfx_clear(BLACK);
    for (int i = 0; i < LINES; i++) {
        const int base = FIRST_LINE_Y + i * LINE_GAP;
        int previous = base - lines[i][0];

        for (int x = 0; x < WIDTH; x++) {
            const int y = base - lines[i][x];
            const int top = MIN(y, previous);

            /* hide the older lines behind this one, then draw its edge */
            gfx_rect(MARGIN + x, y, 1, base - y + 1, BLACK);
            gfx_rect(MARGIN + x, top, 1, MAX(1, MAX(y, previous) - top), WHITE);
            previous = y;
        }
    }

    for (int i = 0; i < RATE_LINES; i++) {
        rate += recent[i];
    }
    rate = rate * 60 / (RATE_LINES * LINE_SECONDS);
    if (!zmk_split_bt_peripheral_is_connected()) {
        snprintf(text, sizeof(text), "NO LINK");
    } else if (rate == 0) {
        snprintf(text, sizeof(text), "QUIET");
    } else {
        snprintf(text, sizeof(text), "%d KPM", rate);
    }
    gfx_tiny_center(152, text, WHITE, 1);

    draw_battery();
    gfx_flush();
}

static void next_line(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(line_work, next_line);

static void next_line(struct k_work *work) {
    int counts[COLUMNS];

    for (int c = 0; c < COLUMNS; c++) {
        counts[c] = atomic_set(&presses[c], 0);
    }
    add_line(counts);
    draw();
    if (quiet < QUIET_LINES) {
        k_work_schedule_for_queue(zmk_display_work_q(), &line_work, K_SECONDS(LINE_SECONDS));
    }
}

static void status_changed(struct k_work *work) { draw(); }
static K_WORK_DEFINE(status_work, status_changed);

/* Runs with the key events, so it only counts and makes sure the next line is scheduled */
static int mountains_listener(const zmk_event_t *eh) {
    if (!ready) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    const struct zmk_position_state_changed *key = as_zmk_position_state_changed(eh);
    if (key == NULL) {
        k_work_submit_to_queue(zmk_display_work_q(), &status_work);
    } else if (key->state) {
        atomic_inc(&presses[column_for(key->position)]);
        k_work_schedule_for_queue(zmk_display_work_q(), &line_work, K_SECONDS(LINE_SECONDS));
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(live_mountains, mountains_listener);
ZMK_SUBSCRIPTION(live_mountains, zmk_position_state_changed);
ZMK_SUBSCRIPTION(live_mountains, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(live_mountains, zmk_split_peripheral_status_changed);
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
ZMK_SUBSCRIPTION(live_mountains, zmk_usb_conn_state_changed);
#endif

lv_obj_t *zmk_display_status_screen(void) {
    lv_obj_t *screen = lv_obj_create(NULL);

    gfx_init(screen);
    draw();
    ready = true;
    return screen;
}
