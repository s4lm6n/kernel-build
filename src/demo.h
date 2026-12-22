/* SPDX-License-Identifier: MIT */
#ifndef LVGL_BOOT_DEMO_H
#define LVGL_BOOT_DEMO_H
/* RGB888 packed as 0x00RRGGBB. Coordinates are inclusive. */
typedef void (*demo_pixel_fn)(void *ctx, int x, int y, unsigned int rgb);
int boot_demo_render(int width, int height, demo_pixel_fn pixel, void *ctx);
#define BOOT_MENU_ROWS 7
/* Return the next bounded selection, or -1 for invalid input. */
int boot_menu_move(int count, int selected, int direction);
int boot_menu_render(int width, int height, const char *const *titles,
                     int count, int selected, const char *touch_hint, demo_pixel_fn pixel, void *ctx);
#endif
