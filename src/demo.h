/* SPDX-License-Identifier: MIT */
#ifndef LVGL_BOOT_DEMO_H
#define LVGL_BOOT_DEMO_H
typedef void (*demo_pixel_fn)(void *ctx, int x, int y, unsigned int rgb);
int boot_demo_render(int width, int height, demo_pixel_fn pixel, void *ctx);
#define BOOT_MENU_ROWS 8
#define BOOT_MENU_COLS 2
#define BOOT_MENU_PAGE (BOOT_MENU_ROWS * BOOT_MENU_COLS)
struct ui_rect { int x, y, w, h; };
int ui_contains(struct ui_rect r, int x, int y);
struct ui_rect boot_menu_rect(int width, int height, int slot);
int boot_menu_move(int count, int selected, int direction);
int boot_menu_render(int width, int height, const char *const *titles,
                     int count, int selected, const char *touch_hint, demo_pixel_fn pixel, void *ctx);
int boot_menu_live(int width,int height,const char *const *titles,int count,int selected,
                   const char *hint,const char *battery,demo_pixel_fn pixel,void *ctx);
void boot_menu_end(void);
int battery_percent(int a,int b);
/* Lightweight LVGL splash and charging display, separate from existing menu. */
int phone_power_render(int width, int height, const char *title,
                       const char *value, const char *detail, int progress,
                       demo_pixel_fn pixel, void *ctx);
struct ui_rect phone_control(int w,int h,int slot);
int phone_panel(int width,int height,const char *title,const char *value,
                const char *detail,int progress,int brightness,demo_pixel_fn pixel,void *ctx);
#endif
