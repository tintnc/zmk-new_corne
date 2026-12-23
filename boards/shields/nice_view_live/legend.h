/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <zmk/behavior.h>

enum legend_kind {
    LEGEND_EMPTY,       /* key does nothing */
    LEGEND_TRANSPARENT, /* same as the layer below */
    LEGEND_TEXT,        /* 1 to 3 characters */
    LEGEND_LEFT,
    LEGEND_DOWN,
    LEGEND_UP,
    LEGEND_RIGHT,
};

/* Work out a short label for a key binding. "text" is filled in for LEGEND_TEXT. */
enum legend_kind legend_for(const struct zmk_behavior_binding *binding, char text[4]);
