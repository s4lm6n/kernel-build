/* SPDX-License-Identifier: MIT */
#include "lvgl.h"
#include "demo.h"

#define MAX_WIDTH 1440
#define ROWS 32
static lv_color_t pixels[MAX_WIDTH * ROWS];
static demo_pixel_fn put_pixel;
static void *pixel_context;

static void flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color)
{
    for (int y = area->y1; y <= area->y2; y++)
        for (int x = area->x1; x <= area->x2; x++, color++)
            put_pixel(pixel_context, x, y,
                      ((unsigned int)color->ch.red << 16) |
                      ((unsigned int)color->ch.green << 8) | color->ch.blue);
    lv_disp_flush_ready(drv);
}

static void panel(lv_obj_t *parent, int x, int y, int w, int h,
                  unsigned int bg, const char *name)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_radius(card, 32, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *label = lv_label_create(card);
    lv_label_set_text(label, name);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0xf4f6ff), 0);
    lv_obj_center(label);
}

int boot_demo_render(int width, int height, demo_pixel_fn pixel, void *ctx)
{
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t driver;
    if (!pixel || width < 320 || width > MAX_WIDTH || height < 560 || height > 4096)
        return -1;
    put_pixel = pixel;
    pixel_context = ctx;
    lv_init();
    lv_disp_draw_buf_init(&buffer, pixels, NULL, width * ROWS);
    lv_disp_drv_init(&driver);
    driver.hor_res = width;
    driver.ver_res = height;
    driver.draw_buf = &buffer;
    driver.flush_cb = flush;
    lv_disp_t *disp = lv_disp_drv_register(&driver);
    if (!disp) {
        lv_deinit();
        return -1;
    }
    lv_obj_t *screen = lv_disp_get_scr_act(disp);
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x10141e), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "Boot Manager");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xf4f6ff), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, height / 14);
    int margin = width / 12;
    int card_height = height / 9;
    panel(screen, margin, height * 2 / 9, width - 2 * margin, card_height, 0x334e79, "Mobian");
    panel(screen, margin, height * 4 / 11, width - 2 * margin, card_height, 0x265c4e, "Android");
    panel(screen, margin, height / 2, width - 2 * margin, card_height, 0x54456b, "Recovery");
    panel(screen, margin, height * 7 / 11, width - 2 * margin, card_height, 0x3d4658, "Fastboot");
    lv_obj_t *footer = lv_label_create(screen);
    lv_label_set_text(footer, "Display test only");
    lv_obj_set_style_text_color(footer, lv_color_hex(0xb8c3d6), 0);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -height / 15);
    lv_refr_now(disp);
    lv_disp_remove(disp);
    lv_deinit();
    put_pixel = NULL;
    pixel_context = NULL;
    return 0;
}

/* Reuse the proven software display path; no OS actions live in the renderer. */
int boot_menu_move(int count, int selected, int direction)
{
    if (count < 1 || selected < 0 || selected >= count ||
        (direction != -1 && direction != 1))
        return -1;
    int next = selected + direction;
    return next < 0 || next >= count ? selected : next;
}

static lv_obj_t *menu_label(lv_obj_t *parent, const char *name,
                            const lv_font_t *font, unsigned int rgb, int width)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, name);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(rgb), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    if (width > 0) {
        lv_obj_set_width(label, width);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }
    return label;
}

int boot_menu_render(int width, int height, const char *const *titles,
                     int count, int selected, const char *touch_hint, demo_pixel_fn pixel, void *ctx)
{
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t driver;
    if (!pixel || !titles || count < 1 || count > 100 ||
        selected < 0 || selected >= count ||
        width < 320 || width > MAX_WIDTH || height < 560 || height > 4096)
        return -1;
    for (int i = 0; i < count; ++i)
        if (!titles[i]) return -1;
    put_pixel = pixel;
    pixel_context = ctx;
    lv_init();
    lv_disp_draw_buf_init(&buffer, pixels, NULL, width * ROWS);
    lv_disp_drv_init(&driver);
    driver.hor_res = width;
    driver.ver_res = height;
    driver.draw_buf = &buffer;
    driver.flush_cb = flush;
    lv_disp_t *disp = lv_disp_drv_register(&driver);
    if (!disp) {
        lv_deinit();
        return -1;
    }
    lv_obj_t *screen = lv_disp_get_scr_act(disp);
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x10141e), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t *body = width >= 800 ? &lv_font_montserrat_48 : &lv_font_montserrat_32;
    const lv_font_t *small = width >= 800 ? &lv_font_montserrat_32 : &lv_font_montserrat_14;
    lv_obj_t *title = menu_label(screen, "Boot Manager", body, 0xf4f6ff, width - 32);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, height / 18);
    char status[48];
    lv_snprintf(status, sizeof(status), "%d / %d", selected + 1, count);
    lv_obj_t *page = menu_label(screen, status, small, 0xb8c3d6, width - 32);
    lv_obj_align(page, LV_ALIGN_TOP_MID, 0, height / 10);

    int margin = width / 14;
    int top = height * 15 / 100;
    int step = height * 73 / 100 / BOOT_MENU_ROWS;
    int card_h = step - height / 100;
    int first = selected / BOOT_MENU_ROWS * BOOT_MENU_ROWS;
    for (int row = 0; row < BOOT_MENU_ROWS && first + row < count; ++row) {
        int index = first + row;
        int active = index == selected;
        lv_obj_t *card = lv_obj_create(screen);
        lv_obj_remove_style_all(card);
        lv_obj_set_pos(card, margin, top + row * step);
        lv_obj_set_size(card, width - 2 * margin, card_h);
        lv_obj_set_style_radius(card, width / 30, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(active ? 0xb7d4ff : 0x263245), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *label = menu_label(card, titles[index], body,
                                    active ? 0x132c4d : 0xf4f6ff,
                                    width - 2 * margin - 32);
        lv_obj_center(label);
    }
    lv_obj_t *footer = menu_label(screen, touch_hint ? touch_hint : "Volume: Move   Power: Select", small,
                                 0xb8c3d6, width - 24);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -height / 24);
    if (touch_hint) {
        lv_obj_t *keys = menu_label(screen, "Volume: Move   Power: Select", small,
                                    0xb8c3d6, width - 24);
        lv_obj_align(keys, LV_ALIGN_BOTTOM_MID, 0, -height / 100);
    }
    lv_refr_now(disp);
    lv_disp_remove(disp);
    lv_deinit();
    put_pixel = NULL;
    pixel_context = NULL;
    return 0;
}
