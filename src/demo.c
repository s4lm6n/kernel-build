/* SPDX-License-Identifier: MIT */
#include "lvgl.h"
#include "demo.h"
#include <string.h>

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

int ui_contains(struct ui_rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

struct ui_rect boot_menu_rect(int width, int height, int slot)
{
    int margin = width / 24, gap = width / 50;
    int w = (width - 2 * margin - gap) / 2;
    int step = height * 73 / 100 / BOOT_MENU_ROWS;
    return (struct ui_rect){ margin + (slot % 2) * (w + gap),
        height * 16 / 100 + (slot / 2) * step, w, step - height / 100 };
}

struct menu_style { const char *title, *label, *icon; };
static const struct menu_style styles[] = {
    {"Boot", "Boot", LV_SYMBOL_PLAY},
    {"Enable serial console gadget", "Serial console", LV_SYMBOL_KEYBOARD},
    {"Enable USB mass storage", "USB storage", LV_SYMBOL_USB},
    {"Reset device", "Restart", LV_SYMBOL_REFRESH},
    {"Touchscreen test", "Touch test", LV_SYMBOL_EDIT},
    {"Dump clocks", "Clocks", LV_SYMBOL_LOOP},
    {"Dump environment", "Environment", LV_SYMBOL_SETTINGS},
    {"Board info", "Board info", LV_SYMBOL_WARNING},
    {"Dump bootargs", "Boot args", LV_SYMBOL_FILE},
    {"Enable fastboot mode", "Fastboot", LV_SYMBOL_CHARGE},
    {"Drop to shell", "Shell", LV_SYMBOL_KEYBOARD},
    {"LVGL display test", "Display test", LV_SYMBOL_IMAGE},
    {"Exit", "Exit", LV_SYMBOL_POWER},
    {"Text menu", "Text menu", LV_SYMBOL_LIST},
};

static const struct menu_style *find_style(const char *title)
{
    for (unsigned i = 0; i < sizeof(styles)/sizeof(styles[0]); ++i)
        if (!strcmp(title, styles[i].title)) return &styles[i];
    return NULL;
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

    const lv_font_t *body = width >= 800 ? &lv_font_montserrat_32 : &lv_font_montserrat_14;
    const lv_font_t *heading = width >= 800 ? &lv_font_montserrat_48 : &lv_font_montserrat_32;
    const lv_font_t *small = width >= 800 ? &lv_font_montserrat_32 : &lv_font_montserrat_14;
    lv_obj_t *title = menu_label(screen, LV_SYMBOL_SETTINGS "  Boot Manager", heading, 0xf4f6ff, width - 32);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, width / 24, height / 23);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, 0);
    char status[64];
    lv_snprintf(status, sizeof(status), "Poco F1  |  U-Boot     %d / %d", selected + 1, count);
    lv_obj_t *page = menu_label(screen, status, small, 0xb8c3d6, width - 32);
    lv_obj_align(page, LV_ALIGN_TOP_LEFT, width / 24, height / 11);
    lv_obj_set_style_text_align(page, LV_TEXT_ALIGN_LEFT, 0);

    int first = selected / BOOT_MENU_PAGE * BOOT_MENU_PAGE;
    for (int slot = 0; slot < BOOT_MENU_PAGE && first + slot < count; ++slot) {
        int index = first + slot, active = index == selected;
        struct ui_rect r = boot_menu_rect(width, height, slot);
        const struct menu_style *style = find_style(titles[index]);
        unsigned int fg = active ? 0x132c4d : 0xf4f6ff;
        lv_obj_t *card = lv_obj_create(screen);
        lv_obj_remove_style_all(card);
        lv_obj_set_pos(card, r.x, r.y);
        lv_obj_set_size(card, r.w, r.h);
        lv_obj_set_style_radius(card, width / 40, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(active ? 0xb7d4ff : 0x263245), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *icon = menu_label(card, style ? style->icon : LV_SYMBOL_FILE, heading, fg, 0);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, r.w / 12, 0);
        lv_obj_t *label = menu_label(card, style ? style->label : titles[index], body, fg, r.w * 65 / 100);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, r.w * 30 / 100, 0);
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

#include "shell.h"
static lv_obj_t *shell_box(lv_obj_t *parent, struct ui_rect r, int radius, unsigned rgb)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,r.x,r.y);
    lv_obj_set_size(o,r.w,r.h);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(rgb),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_clear_flag(o,LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
int shell_render(struct shell_state *s,demo_pixel_fn pixel,void *ctx)
{
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t driver;
    if(!pixel || s->w<320 || s->w>MAX_WIDTH || s->h<560 || s->h>4096)return -1;
    put_pixel=pixel;pixel_context=ctx;
    lv_init();
    lv_disp_draw_buf_init(&buffer,pixels,NULL,s->w*ROWS);
    lv_disp_drv_init(&driver);
    driver.hor_res=s->w;driver.ver_res=s->h;driver.draw_buf=&buffer;driver.flush_cb=flush;
    lv_disp_t *disp=lv_disp_drv_register(&driver);
    if(!disp){lv_deinit();return -1;}
    lv_obj_t *screen=lv_disp_get_scr_act(disp);
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x10141e),0);
    lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    const lv_font_t *head=s->w>=800?&lv_font_montserrat_48:&lv_font_montserrat_32;
    const lv_font_t *keyfont=s->w>=800?&lv_font_montserrat_32:&lv_font_montserrat_14;
    struct ui_rect back=shell_back_rect(s);
    lv_obj_t *b=shell_box(screen,back,s->w/40,0x263245);
    lv_obj_center(menu_label(b,LV_SYMBOL_LEFT,head,0xf4f6ff,0));
    lv_obj_t *title=menu_label(screen,"U-Boot Shell",head,0xf4f6ff,0);
    lv_obj_set_pos(title,back.x+back.w+s->w/28,back.y+back.h/4);
    shell_box(screen,shell_terminal_rect(s),0,0x080e18);
    for(int i=0;i<shell_key_count(s);i++){
        struct shell_key k=shell_key_at(s,i);
        int active=k.code==SK_ENTER||(k.code==SK_SHIFT&&s->shift)||
          (k.code==SK_CTRL&&s->ctrl)||(k.code==SK_ALT&&s->alt)||(k.code==SK_SYMBOL&&s->symbols);
        lv_obj_t *o=shell_box(screen,k.rect,s->w/65,active?0xb7d4ff:0x263245);
        const char *label=k.label;
        if(k.code==SK_UP)label=LV_SYMBOL_UP;
        if(k.code==SK_DOWN)label=LV_SYMBOL_DOWN;
        if(k.code==SK_LEFT)label=LV_SYMBOL_LEFT;
        if(k.code==SK_RIGHT)label=LV_SYMBOL_RIGHT;
        lv_obj_center(menu_label(o,label,keyfont,active?0x132c4d:0xf4f6ff,k.rect.w-4));
    }
    lv_refr_now(disp);
    lv_disp_remove(disp);lv_deinit();put_pixel=NULL;pixel_context=NULL;
    shell_render_text(s,pixel,ctx);
    return 0;
}
/* Bitmap terminal uses LVGL's monospace 1-bpp font, scaled 1.5x on EBBG.
 * Redraw just this area for ordinary console output, not the keyboard. */
void shell_render_text(struct shell_state *s,demo_pixel_fn pixel,void *ctx)
{
    struct ui_rect r=shell_terminal_rect(s);
    int scale=s->cell==24?3:2;
    int first=s->last+1-s->visible;if(first<0)first=0;
    first-=s->scroll;if(first<0)first=0;
    for(int y=r.y;y<r.y+r.h;y++)
        for(int x=r.x;x<r.x+r.w;x++)pixel(ctx,x,y,0x080e18);
    for(int row=0;row<s->visible && first+row<=s->last;row++){
        for(int col=0;col<s->cols;col++){
            unsigned ch=s->cells[first+row][col];
            if(ch==' ')continue;
            lv_font_glyph_dsc_t d;
            if(!lv_font_get_glyph_dsc(&lv_font_unscii_16,&d,ch,0))continue;
            const uint8_t *bits=lv_font_get_glyph_bitmap(&lv_font_unscii_16,ch);
            if(!bits)continue;
            int x0=r.x+12+col*s->cell;
            int y0=r.y+12+row*s->line;
            int gy=17-d.box_h-d.ofs_y;
            for(int y=0;y<d.box_h;y++)for(int x=0;x<d.box_w;x++){
                int i=y*d.box_w+x;
                if(!(bits[i/8]&(0x80>>(i%8))))continue;
                for(int yy=(gy+y)*scale/2;yy<(gy+y+1)*scale/2;yy++)
                    for(int xx=(d.ofs_x+x)*scale/2;xx<(d.ofs_x+x+1)*scale/2;xx++)
                        if(ui_contains(r,x0+xx,y0+yy))pixel(ctx,x0+xx,y0+yy,0xf4f6ff);
            }
        }
    }
    if(!s->scroll && s->row>=first && s->row<first+s->visible){
        int x=r.x+12+s->col*s->cell,y=r.y+12+(s->row-first+1)*s->line-3;
        for(int dy=0;dy<2;dy++)for(int dx=0;dx<s->cell-2;dx++)
            if(ui_contains(r,x+dx,y+dy))pixel(ctx,x+dx,y+dy,0xb7d4ff);
    }
    s->dirty=0;
}
