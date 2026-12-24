/*
 * Key that turns the key map on or off. The choice is kept across sleep and restarts.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_behavior_layer_map_toggle

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/display.h>

#include "layer_map.h"

static atomic_t enabled = ATOMIC_INIT(1);

bool layer_map_enabled(void) { return atomic_get(&enabled) != 0; }

#if IS_ENABLED(CONFIG_SETTINGS)
/* Several presses in a row are written to flash once */
#define SAVE_DELAY K_SECONDS(2)

static int load(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    const char *next;
    uint8_t value;

    if (!settings_name_steq(name, "enabled", &next) || next) {
        return -ENOENT;
    }
    if (len != sizeof(value)) {
        return -EINVAL;
    }
    const int rc = read_cb(cb_arg, &value, sizeof(value));
    if (rc < 0) {
        return rc;
    }
    atomic_set(&enabled, value != 0);
    dashboard_refresh();
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(layer_map, "layer_map", NULL, load, NULL, NULL);

static void save(struct k_work *work) {
    const uint8_t value = layer_map_enabled();
    settings_save_one("layer_map/enabled", &value, sizeof(value));
}

static K_WORK_DELAYABLE_DEFINE(save_work, save);
#endif

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

static int on_pressed(struct zmk_behavior_binding *binding,
                      struct zmk_behavior_binding_event event) {
    atomic_set(&enabled, !layer_map_enabled());
    dashboard_refresh();
#if IS_ENABLED(CONFIG_SETTINGS)
    /* Flash writes are slow, so they stay off the thread that handles keys */
    k_work_reschedule_for_queue(zmk_display_work_q(), &save_work, SAVE_DELAY);
#endif
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_released(struct zmk_behavior_binding *binding,
                       struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api api = {
    .binding_pressed = on_pressed,
    .binding_released = on_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &api);

#endif
