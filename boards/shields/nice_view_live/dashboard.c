/*
 * Left half: status dashboard on the base layer, key map while another layer is active
 * (unless the layer map is turned off).
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <dt-bindings/zmk/modifiers.h>
#include <zmk/battery.h>
#include <zmk/ble.h>
#include <zmk/display.h>
#include <zmk/display/status_screen.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/keycode_state_changed.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/wpm_state_changed.h>
#include <zmk/hid.h>
#include <zmk/keymap.h>
#include <zmk/keys.h>
#include <zmk/usb.h>

#include "layer_map.h"
#include "gfx.h"
#include "legend.h"

#define BLACK false
#define WHITE true

#define WPM_HISTORY 10
#define PROFILES 5

/* Changes that arrive close together share one redraw */
#define REDRAW_DELAY K_MSEC(60)
/* A quick layer tap, such as typing one number, does not flash the key map */
#define LAYER_DELAY K_MSEC(120)

static uint8_t wpm_history[WPM_HISTORY];
static atomic_t wpm_pending = ATOMIC_INIT(-1);
static atomic_t right_battery = ATOMIC_INIT(0); /* 0: not known yet, or disconnected */
static bool ready;

static const struct {
    zmk_mod_flags_t mask;
    const char *name;
    const char *letter;
} mods[] = {
    {MOD_LCTL | MOD_RCTL, "CTL", "C"},
    {MOD_LALT | MOD_RALT, "OPT", "O"},
    {MOD_LGUI | MOD_RGUI, "CMD", "M"},
    {MOD_LSFT | MOD_RSFT, "SFT", "S"},
};

static bool on_usb(void) { return zmk_endpoints_selected().transport == ZMK_TRANSPORT_USB; }

static bool usb_powered(void) {
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
    return zmk_usb_is_powered();
#else
    return false;
#endif
}

static void draw_battery(int y, const char *side, int level, bool charging) {
    char text[5] = "--";

    gfx_tiny(2, y + 1, side, BLACK, 1);
    gfx_box(8, y, 42, 7, BLACK);
    gfx_rect(10, y + 2, 38 * MIN(level, 100) / 100, 3, BLACK);
    if (level > 0) {
        snprintf(text, sizeof(text), "%d%s", MIN(level, 100), charging && level < 100 ? "+" : "");
    }
    gfx_tiny(52, y + 1, text, BLACK, 1);
}

static void draw_wpm(void) {
    char text[4];
    int max = 40; /* keeps slow typing from filling the whole graph */

    snprintf(text, sizeof(text), "%d", wpm_history[WPM_HISTORY - 1]);
    gfx_tiny_center(26, text, BLACK, strlen(text) > 2 ? 5 : 6);
    gfx_tiny_center(60, "WPM", BLACK, 1);

    for (int i = 0; i < WPM_HISTORY; i++) {
        max = MAX(max, wpm_history[i]);
    }
    for (int i = 0; i < WPM_HISTORY; i++) {
        const int h = MAX(1, wpm_history[i] * 18 / max);
        gfx_rect(4 + i * 6, 88 - h, 5, h, BLACK);
    }
}

static void draw_connection(void) {
    const int active = zmk_ble_active_profile_index();
    char text[16];

    if (on_usb()) {
        snprintf(text, sizeof(text), "USB");
    } else {
        snprintf(text, sizeof(text), "BT%d %s", active + 1,
                 zmk_ble_active_profile_is_open()        ? "PAIRING"
                 : zmk_ble_active_profile_is_connected() ? "LINKED"
                                                         : "SEARCHING");
    }
    gfx_rect(0, 92, GFX_W, 1, BLACK);
    gfx_tiny_center(96, text, BLACK, 1);

    for (int i = 0; i < MIN(PROFILES, ZMK_BLE_PROFILE_COUNT); i++) {
        const int x = 2 + i * 13;
        const char number[2] = {'1' + i, '\0'};

        if (i == active) {
            gfx_rect(x, 104, 12, 11, BLACK);
            gfx_tiny(x + 5, 107, number, WHITE, 1);
        } else if (!zmk_ble_profile_is_open(i)) {
            gfx_box(x, 104, 12, 11, BLACK);
            gfx_tiny(x + 5, 107, number, BLACK, 1);
        } else {
            gfx_pixel(x + 6, 109, BLACK);
        }
    }
    gfx_rect(0, 118, GFX_W, 1, BLACK);
}

static void draw_switch(int y, const char *name, bool on) {
    gfx_tiny(3, y, name, BLACK, 1);
    if (on) {
        gfx_rect(52, y - 1, 13, 7, BLACK);
        gfx_rect(59, y + 1, 4, 3, WHITE);
    } else {
        gfx_box(52, y - 1, 13, 7, BLACK);
        gfx_rect(54, y + 1, 4, 3, BLACK);
    }
}

static void draw_dashboard(const char *layer_name) {
    char name[9];
    const zmk_mod_flags_t held = zmk_hid_get_explicit_mods();

    draw_battery(2, "L", zmk_battery_state_of_charge(), usb_powered());
    draw_battery(12, "R", atomic_get(&right_battery), false);
    draw_wpm();
    draw_connection();

    for (int i = 0; i < ARRAY_SIZE(mods); i++) {
        const bool on = held & mods[i].mask;
        if (on) {
            gfx_rect(i * 17, 122, 17, 11, BLACK);
        } else {
            gfx_box(i * 17, 122, 17, 11, BLACK);
        }
        gfx_tiny(i * 17 + 3, 125, mods[i].name, on, 1);
    }

    draw_switch(137, "LAYER MAP", layer_map_enabled());

    snprintf(name, sizeof(name), "%s", layer_name);
    gfx_rect(0, 145, GFX_W, 15, BLACK);
    gfx_text((GFX_W - (int)strlen(name) * 8) / 2, 149, name, WHITE);
}

static void draw_arrow(int x, int y, enum legend_kind kind) {
    for (int i = 0; i < 4; i++) {
        for (int j = -i; j <= i; j++) {
            switch (kind) {
            case LEGEND_UP:
                gfx_pixel(x + 5 + j, y + 4 + i, BLACK);
                break;
            case LEGEND_DOWN:
                gfx_pixel(x + 5 + j, y + 7 - i, BLACK);
                break;
            case LEGEND_LEFT:
                gfx_pixel(x + 3 + i, y + 6 + j, BLACK);
                break;
            default:
                gfx_pixel(x + 6 - i, y + 6 + j, BLACK);
                break;
            }
        }
    }
}

/* First key position and screen column of each row. The joystick and knob are left out. */
static const struct {
    uint8_t first, count, column, y;
} key_rows[] = {
    {0, 6, 0, 18},  {13, 6, 0, 32}, {28, 6, 0, 46},  {42, 3, 3, 60},
    {7, 6, 0, 84}, {22, 6, 0, 98}, {36, 6, 0, 112}, {45, 3, 0, 126},
};

static void draw_key_row(zmk_keymap_layer_id_t layer, int row) {
    enum legend_kind kinds[6];
    char text[6][4];
    bool stagger = false; /* neighbouring 3-letter labels need two lines to fit */

    for (int i = 0; i < key_rows[row].count; i++) {
        kinds[i] = legend_for(
            zmk_keymap_get_layer_binding_at_idx(layer, key_rows[row].first + i), text[i]);
        if (i > 0 && strlen(text[i]) > 2 && strlen(text[i - 1]) > 2) {
            stagger = true;
        }
    }

    for (int i = 0; i < key_rows[row].count; i++) {
        const int column = key_rows[row].column + i;
        const int x = 1 + column * 11, y = key_rows[row].y;

        switch (kinds[i]) {
        case LEGEND_EMPTY:
            break;
        case LEGEND_TRANSPARENT:
            gfx_pixel(x + 5, y + 6, BLACK);
            break;
        case LEGEND_TEXT:
            if (strlen(text[i]) == 1) {
                gfx_text(x + 2, y + 2, text[i], BLACK);
            } else {
                gfx_tiny(x + (11 - gfx_tiny_width(text[i], 1)) / 2,
                         y + (stagger ? 1 + 6 * (column % 2) : 4), text[i], BLACK, 1);
            }
            break;
        default:
            draw_arrow(x, y, kinds[i]);
            break;
        }
    }
}

static void draw_key_map(zmk_keymap_layer_id_t layer, int index, const char *layer_name) {
    const zmk_mod_flags_t held = zmk_hid_get_explicit_mods();
    const int right = atomic_get(&right_battery);
    char text[8];

    gfx_rect(0, 0, GFX_W, 13, BLACK);
    snprintf(text, sizeof(text), "%d", index);
    gfx_text(3, 3, text, WHITE);
    snprintf(text, 7, "%s", layer_name);
    gfx_text(GFX_W - 3 - (int)strlen(text) * 8, 3, text, WHITE);

    for (int row = 0; row < ARRAY_SIZE(key_rows); row++) {
        draw_key_row(layer, row);
    }
    for (int x = 0; x < GFX_W; x += 3) {
        gfx_pixel(x, 78, BLACK);
    }

    gfx_rect(0, 143, GFX_W, 1, BLACK);
    if (on_usb()) {
        snprintf(text, sizeof(text), "USB");
    } else {
        snprintf(text, sizeof(text), "BT%d", zmk_ble_active_profile_index() + 1);
    }
    gfx_tiny(1, 150, text, BLACK, 1);
    snprintf(text, sizeof(text), "L%d", zmk_battery_state_of_charge());
    gfx_tiny(17, 150, text, BLACK, 1);
    if (right > 0) {
        snprintf(text, sizeof(text), "R%d", right);
        gfx_tiny(34, 150, text, BLACK, 1);
    }
    for (int i = 0; i < ARRAY_SIZE(mods); i++) {
        if (held & mods[i].mask) {
            gfx_tiny(52 + i * 4, 150, mods[i].letter, BLACK, 1);
        }
    }
}

static void redraw(struct k_work *work) {
    const int wpm = atomic_set(&wpm_pending, -1);
    if (wpm >= 0) {
        memmove(wpm_history, wpm_history + 1, WPM_HISTORY - 1);
        wpm_history[WPM_HISTORY - 1] = MIN(wpm, 255);
    }

    const zmk_keymap_layer_index_t index = zmk_keymap_highest_layer_active();
    const zmk_keymap_layer_id_t layer = zmk_keymap_layer_index_to_id(index);
    const char *name = zmk_keymap_layer_name(layer);
    if (name == NULL) {
        name = "";
    }

    gfx_clear(WHITE);
    if (index == 0 || !layer_map_enabled()) {
        draw_dashboard(name);
    } else {
        draw_key_map(layer, index, name);
    }
    gfx_flush();
}

static K_WORK_DELAYABLE_DEFINE(redraw_work, redraw);

void dashboard_refresh(void) {
    if (ready) {
        k_work_schedule_for_queue(zmk_display_work_q(), &redraw_work, REDRAW_DELAY);
    }
}

/* Runs with the key events, so it only stores a value and schedules the drawing */
static int dashboard_listener(const zmk_event_t *eh) {
    const struct zmk_keycode_state_changed *key = as_zmk_keycode_state_changed(eh);
    if (key != NULL && !is_mod(key->usage_page, key->keycode)) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    const struct zmk_peripheral_battery_state_changed *right =
        as_zmk_peripheral_battery_state_changed(eh);
    if (right != NULL) {
        atomic_set(&right_battery, right->state_of_charge);
    }
    const struct zmk_wpm_state_changed *wpm = as_zmk_wpm_state_changed(eh);
    if (wpm != NULL) {
        atomic_set(&wpm_pending, wpm->state);
    }

    if (!ready) {
        return ZMK_EV_EVENT_BUBBLE;
    }
    if (as_zmk_layer_state_changed(eh) != NULL) {
        k_work_reschedule_for_queue(zmk_display_work_q(), &redraw_work, LAYER_DELAY);
    } else {
        k_work_schedule_for_queue(zmk_display_work_q(), &redraw_work, REDRAW_DELAY);
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(live_dashboard, dashboard_listener);
ZMK_SUBSCRIPTION(live_dashboard, zmk_layer_state_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_keycode_state_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_wpm_state_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_peripheral_battery_state_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(live_dashboard, zmk_ble_active_profile_changed);
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
ZMK_SUBSCRIPTION(live_dashboard, zmk_usb_conn_state_changed);
#endif

lv_obj_t *zmk_display_status_screen(void) {
    lv_obj_t *screen = lv_obj_create(NULL);

    gfx_init(screen);
    redraw(NULL);
    ready = true;
    return screen;
}
