# nice_view_live

Live screens for the nice!view on both halves.

- **Left (`dashboard.c`)**: battery, WPM, Bluetooth and modifiers. While a layer is held it
  shows what every key on that layer does. Labels are read from the live keymap (`legend.c`), so
  they follow keymap and ZMK Studio changes.
  Hold SYMBOL and press the top left key (`&layer_map`) to turn the key map off or on. The
  dashboard shows which it is, and the choice is remembered.
- **Right (`mountains.c`)**: battery and typing mountains. Each line is 3 seconds of
  right-hand typing, placed by key column. Redrawing stops a few lines after the last key press.

Key events only set counters or schedule work. All drawing runs on ZMK's dedicated display thread.

To go back to the previous screens, set `shield: nice_view_mementori` (right) and
`shield: nice_view` (left) in `build.yaml`.
