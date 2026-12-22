/* SPDX-License-Identifier: MIT */
#ifndef LVGL_BOOT_DEMO_H
#define LVGL_BOOT_DEMO_H
/* RGB888 packed as 0x00RRGGBB. Coordinates are inclusive. */
typedef void (*demo_pixel_fn)(void *ctx, int x, int y, unsigned int rgb);
int boot_demo_render(int width, int height, demo_pixel_fn pixel, void *ctx);
#endif
