/*
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zmk/keys.h>
#include <dt-bindings/zmk/bt.h>
#include <dt-bindings/zmk/hid_usage_pages.h>
#include <dt-bindings/zmk/modifiers.h>
#include <dt-bindings/zmk/rgb.h>

#include "legend.h"

#define SHIFTS (MOD_LSFT | MOD_RSFT)

static enum legend_kind set(char text[4], const char *label) {
    snprintf(text, 4, "%s", label);
    return LEGEND_TEXT;
}

static enum legend_kind numbered(char text[4], const char *prefix, unsigned int number) {
    snprintf(text, 4, "%s%u", prefix, number % 100);
    return LEGEND_TEXT;
}

static enum legend_kind one(char text[4], char c) {
    text[0] = c;
    text[1] = '\0';
    return LEGEND_TEXT;
}

static enum legend_kind consumer_key(uint16_t id, char text[4]) {
    switch (id) {
    case 0xE9:
        return set(text, "V+");
    case 0xEA:
        return set(text, "V-");
    case 0xE2:
        return set(text, "MUT");
    case 0xCD:
        return set(text, "PLY");
    case 0xB5:
        return set(text, "NXT");
    case 0xB6:
        return set(text, "PRV");
    case 0x6F:
        return set(text, "BR+");
    case 0x70:
        return set(text, "BR-");
    default:
        return set(text, "?");
    }
}

static enum legend_kind key_press(uint32_t encoded, char text[4]) {
    static const char number[] = "1234567890", number_shifted[] = "!@#$%^&*()";
    static const char symbol[] = "-=[]\\#;'`,./", symbol_shifted[] = "_+{}|~:\"~<>?";
    static const char named[][4] = {"ENT", "ESC", "BSP", "TAB", "SPC"};          /* 0x28.. */
    static const char navigation[][4] = {"PSC", "SLK", "PAU", "INS", "HOM", "PGU",
                                         "DEL", "END", "PGD"};                   /* 0x46.. */
    static const char modifier[][4] = {"CTL", "SFT", "ALT", "GUI"};              /* 0xE0.. */

    const uint16_t page = ZMK_HID_USAGE_PAGE(encoded);
    const uint16_t id = ZMK_HID_USAGE_ID(encoded);
    const bool shifted = SELECT_MODS(encoded) & SHIFTS;

    if (page == 0x0C) {
        return consumer_key(id, text);
    }
    if (id >= 0x04 && id <= 0x1D) {
        return one(text, 'A' + id - 0x04);
    }
    if (id >= 0x1E && id <= 0x27) {
        return one(text, (shifted ? number_shifted : number)[id - 0x1E]);
    }
    if (id >= 0x28 && id <= 0x2C) {
        return set(text, named[id - 0x28]);
    }
    if (id >= 0x2D && id <= 0x38) {
        return one(text, (shifted ? symbol_shifted : symbol)[id - 0x2D]);
    }
    if (id == 0x39) {
        return set(text, "CAP");
    }
    if (id >= 0x3A && id <= 0x45) {
        return numbered(text, "F", id - 0x3A + 1);
    }
    if (id >= 0x46 && id <= 0x4E) {
        return set(text, navigation[id - 0x46]);
    }
    if (id >= 0x68 && id <= 0x73) {
        return numbered(text, "F", id - 0x68 + 13);
    }
    if (id >= 0xE0 && id <= 0xE7) {
        return set(text, modifier[(id - 0xE0) % 4]);
    }
    switch (id) {
    case 0x4F:
        return LEGEND_RIGHT;
    case 0x50:
        return LEGEND_LEFT;
    case 0x51:
        return LEGEND_DOWN;
    case 0x52:
        return LEGEND_UP;
    default:
        return set(text, "?");
    }
}

static enum legend_kind bluetooth(uint32_t command, uint32_t profile, char text[4]) {
    switch (command) {
    case BT_CLR_CMD:
        return set(text, "CLR");
    case BT_NXT_CMD:
        return set(text, "BT+");
    case BT_PRV_CMD:
        return set(text, "BT-");
    case BT_SEL_CMD:
        return numbered(text, "BT", profile + 1);
    case BT_CLR_ALL_CMD:
        return set(text, "CLA");
    default:
        return set(text, "BT");
    }
}

static enum legend_kind underglow(uint32_t command, char text[4]) {
    static const char labels[][4] = {
        [RGB_TOG_CMD] = "RGB", [RGB_ON_CMD] = "ON",   [RGB_OFF_CMD] = "OFF", [RGB_HUI_CMD] = "HU+",
        [RGB_HUD_CMD] = "HU-", [RGB_SAI_CMD] = "SA+", [RGB_SAD_CMD] = "SA-", [RGB_BRI_CMD] = "BR+",
        [RGB_BRD_CMD] = "BR-", [RGB_SPI_CMD] = "SP+", [RGB_SPD_CMD] = "SP-", [RGB_EFF_CMD] = "EF+",
        [RGB_EFR_CMD] = "EF-",
    };
    return set(text, command < ARRAY_SIZE(labels) ? labels[command] : "RGB");
}

static enum legend_kind mouse_button(uint32_t buttons, char text[4]) {
    switch (buttons) {
    case BIT(0):
        return set(text, "LMB");
    case BIT(1):
        return set(text, "RMB");
    case BIT(2):
        return set(text, "MMB");
    case BIT(3):
        return set(text, "M4");
    case BIT(4):
        return set(text, "M5");
    default:
        return set(text, "MB");
    }
}

enum legend_kind legend_for(const struct zmk_behavior_binding *binding, char text[4]) {
    /* Device names come from the behavior nodes in ZMK's dts/behaviors */
    static const struct {
        const char *name;
        const char *label;
    } fixed[] = {
        {"sysreset", "RST"}, {"bootload", "BLD"},  {"studio_unlock", "STU"},
        {"z_so_off", "OFF"}, {"caps_word", "CW"}, {"key_repeat", "REP"},
        {"layer_map", "MAP"},
    };

    text[0] = '\0';
    if (binding == NULL || binding->behavior_dev == NULL) {
        return LEGEND_EMPTY;
    }

    const char *name = binding->behavior_dev;
    if (strcmp(name, "none") == 0) {
        return LEGEND_EMPTY;
    }
    if (strcmp(name, "transparent") == 0) {
        return LEGEND_TRANSPARENT;
    }
    if (strcmp(name, "key_press") == 0) {
        return key_press(binding->param1, text);
    }
    if (strcmp(name, "momentary_layer") == 0 || strcmp(name, "layer_tap") == 0 ||
        strcmp(name, "toggle_layer") == 0 || strcmp(name, "to_layer") == 0) {
        return numbered(text, "L", binding->param1);
    }
    if (strcmp(name, "bluetooth") == 0) {
        return bluetooth(binding->param1, binding->param2, text);
    }
    if (strcmp(name, "rgb_ug") == 0) {
        return underglow(binding->param1, text);
    }
    if (strcmp(name, "mouse_key_press") == 0) {
        return mouse_button(binding->param1, text);
    }
    for (int i = 0; i < ARRAY_SIZE(fixed); i++) {
        if (strcmp(name, fixed[i].name) == 0) {
            return set(text, fixed[i].label);
        }
    }
    return set(text, name); /* unknown behavior: first letters of its name */
}
