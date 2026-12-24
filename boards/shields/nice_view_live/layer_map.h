/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>

/* Whether holding a layer key shows that layer's key map */
bool layer_map_enabled(void);

/* Implemented by the dashboard: redraw soon */
void dashboard_refresh(void);
