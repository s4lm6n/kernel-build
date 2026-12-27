/* SPDX-License-Identifier: MIT */
#include "lvgl.h"
#include "demo.h"
#include <string.h>
#include "terminal-font.h"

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
    lv_obj_set_style_text_color(label, lv_color_hex(0xf5f5f5), 0);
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
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "Boot Manager");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xf5f5f5), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, height / 14);
    int margin = width / 12;
    int card_height = height / 9;
    panel(screen, margin, height * 2 / 9, width - 2 * margin, card_height, 0x181818, "Mobian");
    panel(screen, margin, height * 4 / 11, width - 2 * margin, card_height, 0x242424, "Android");
    panel(screen, margin, height / 2, width - 2 * margin, card_height, 0x202020, "Recovery");
    panel(screen, margin, height * 7 / 11, width - 2 * margin, card_height, 0x303030, "Fastboot");
    lv_obj_t *footer = lv_label_create(screen);
    lv_label_set_text(footer, "Display test only");
    lv_obj_set_style_text_color(footer, lv_color_hex(0xbdbdbd), 0);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -height / 15);
    lv_refr_now(disp);
    lv_disp_remove(disp);
    lv_deinit();
    put_pixel = NULL;
    pixel_context = NULL;
    return 0;
}

/* PMI8998 MSOC shadow registers must agree. */
int battery_percent(int a,int b)
{
    if(a<0 || a>255 || a!=b)return -1;
    return (a*100+127)/255;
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
    {"Power off", "Power off", LV_SYMBOL_POWER},
    {"Exit", "Exit", LV_SYMBOL_CLOSE},
    {"Screen sleep", "Screen sleep", LV_SYMBOL_POWER},
    {"Charging monitor", "Charging monitor", LV_SYMBOL_CHARGE},
    {"Brightness", "Brightness", LV_SYMBOL_SETTINGS},
    {"USB boot", "USB boot", LV_SYMBOL_USB},
    {"Text menu", "Text menu", LV_SYMBOL_LIST},
};

static const struct menu_style *find_style(const char *title)
{
    for (unsigned i = 0; i < sizeof(styles)/sizeof(styles[0]); ++i)
        if (!strcmp(title, styles[i].title)) return &styles[i];
    return NULL;
}

static lv_disp_t *menu_disp;
static lv_obj_t *menu_cards[BOOT_MENU_PAGE], *menu_icons[BOOT_MENU_PAGE], *menu_labels[BOOT_MENU_PAGE], *menu_battery;
static lv_obj_t *menu_clock,*menu_current;
static int menu_first, menu_selected, menu_count;
static void battery_text(char *out,int len,const char *status)
{
    int soc=0,i=0;
    while(status[i]>='0' && status[i]<='9' && i<3){soc=soc*10+status[i]-'0';i++;}
    const char *symbol=i==0?LV_SYMBOL_BATTERY_EMPTY:soc>=90?LV_SYMBOL_BATTERY_FULL:
        soc>=65?LV_SYMBOL_BATTERY_3:soc>=40?LV_SYMBOL_BATTERY_2:
        soc>=15?LV_SYMBOL_BATTERY_1:LV_SYMBOL_BATTERY_EMPTY;
    const char *suffix=strstr(status," CHG")?" " LV_SYMBOL_CHARGE:
        strstr(status," FULL")?" Full":strstr(status," USB")?" USB":"";
    if(i && status[i]=='%')lv_snprintf(out,len,"%s %d%%%s",symbol,soc,suffix);
    else lv_snprintf(out,len,"%s --%%%s",symbol,suffix);
}
static void menu_status_update(const char *status)
{
    char battery[24],clock[24]="--:-- IST",current[24]="",label[48];
    const char *sep=strchr(status,'|');
    if(sep){
        int n=sep-status;
        if(n>=(int)sizeof(battery))n=sizeof(battery)-1;
        for(int i=0;i<n;i++)battery[i]=status[i];
        battery[n]=0;
        const char *end=strchr(sep+1,'|');
        if(end){
            n=end-sep-1;
            if(n>=(int)sizeof(clock))n=sizeof(clock)-1;
            for(int i=0;i<n;i++)clock[i]=sep[1+i];
            clock[n]=0;
            lv_snprintf(current,sizeof(current),"%s",end+1);
        }else lv_snprintf(clock,sizeof(clock),"%s",sep+1);
    }else lv_snprintf(battery,sizeof(battery),"%s",status);
    battery_text(label,sizeof(label),battery);
    lv_label_set_text(menu_battery,label);
    lv_label_set_text(menu_clock,clock);
    lv_label_set_text(menu_current,current);
}
static char menu_hint[80], menu_status[48];

void boot_menu_end(void)
{
    if(menu_disp) { lv_disp_remove(menu_disp); lv_deinit(); menu_disp=NULL; }
    put_pixel=NULL; pixel_context=NULL;
}
static void menu_card_active(int slot, int active)
{
    lv_obj_set_style_bg_color(menu_cards[slot], lv_color_hex(active?0xffffff:0x181818), 0);
    lv_obj_set_style_text_color(menu_icons[slot], lv_color_hex(active?0x000000:0xf5f5f5), 0);
    lv_obj_set_style_text_color(menu_labels[slot], lv_color_hex(active?0x000000:0xf5f5f5), 0);
}

int boot_menu_live(int width, int height, const char *const *titles,
                     int count, int selected, const char *touch_hint, const char *battery, demo_pixel_fn pixel, void *ctx)
{
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t driver;
    if (!pixel || !titles || count < 1 || count > 100 ||
        selected < 0 || selected >= count ||
        width < 320 || width > MAX_WIDTH || height < 560 || height > 4096)
        return -1;
    for (int i = 0; i < count; ++i)
        if (!titles[i]) return -1;
    int first = selected / BOOT_MENU_PAGE * BOOT_MENU_PAGE;
    const char *hint = touch_hint ? touch_hint : "";
    const char *status = battery ? battery : "";
    if(menu_disp && menu_first==first && menu_count==count && !strcmp(menu_hint,hint)) {
        if(menu_selected!=selected) {
            menu_card_active(menu_selected-first,0);
            menu_card_active(selected-first,1);
            menu_selected=selected;
        }
        if(strcmp(menu_status,status)) {
            menu_status_update(status);
            lv_snprintf(menu_status,sizeof(menu_status),"%s",status);
        }
        lv_refr_now(menu_disp);
        return 0;
    }
    boot_menu_end();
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
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t *body = width >= 800 ? &lv_font_montserrat_32 : &lv_font_montserrat_14;
    const lv_font_t *heading = width >= 800 ? &lv_font_montserrat_48 : &lv_font_montserrat_32;
    const lv_font_t *small = width >= 800 ? &lv_font_montserrat_32 : &lv_font_montserrat_14;
    lv_obj_t *title = menu_label(screen, LV_SYMBOL_SETTINGS "  Boot Manager", heading, 0xf5f5f5, width - 32);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, width / 24, height * 10 / 100);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_t *page = menu_label(screen, "Poco F1  |  U-Boot", small, 0xbdbdbd, width - 32);
    lv_obj_align(page, LV_ALIGN_TOP_LEFT, width / 24, height * 13 / 100);
    if(width<800)lv_obj_add_flag(page,LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_align(page, LV_TEXT_ALIGN_LEFT, 0);

    menu_disp=disp;
    menu_first=first;menu_selected=selected;menu_count=count;
    lv_snprintf(menu_hint,sizeof(menu_hint),"%s",hint);
    lv_snprintf(menu_status,sizeof(menu_status),"%s",status);
    /* 6% top inset clears the Beryllium notch; independent centered clock. */
    menu_clock=menu_label(screen,"--:-- IST",small,0xf5f5f5,0);
    lv_obj_align(menu_clock,LV_ALIGN_TOP_MID,0,height*6/100);
    menu_battery=menu_label(screen,"",small,0xf5f5f5,0);
    lv_obj_align(menu_battery,LV_ALIGN_TOP_RIGHT,-width/24,height*6/100);
    menu_current=menu_label(screen,"",small,0xbdbdbd,0);
    lv_obj_align(menu_current,LV_ALIGN_TOP_RIGHT,-width/24,height*13/100);
    if(width<800)lv_obj_add_flag(menu_current,LV_OBJ_FLAG_HIDDEN);
    menu_status_update(status);
    for (int slot = 0; slot < BOOT_MENU_PAGE && first + slot < count; ++slot) {
        int index = first + slot, active = index == selected;
        struct ui_rect r = boot_menu_rect(width, height, slot);
        const struct menu_style *style = find_style(titles[index]);
        unsigned int fg = active ? 0x000000 : 0xf5f5f5;
        lv_obj_t *card = lv_obj_create(screen);
        lv_obj_remove_style_all(card);
        lv_obj_set_pos(card, r.x, r.y);
        lv_obj_set_size(card, r.w, r.h);
        lv_obj_set_style_radius(card, width / 40, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(active ? 0xffffff : 0x181818), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *icon = menu_label(card, style ? style->icon : LV_SYMBOL_FILE, heading, fg, 0);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, r.w / 12, 0);
        lv_obj_t *label = menu_label(card, style ? style->label : titles[index], body, fg, r.w * 65 / 100);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, r.w * 30 / 100, 0);
        menu_cards[slot]=card;menu_icons[slot]=icon;menu_labels[slot]=label;
    }
    lv_obj_t *footer = menu_label(screen, touch_hint ? touch_hint : "Volume: Move   Power: Select", small,
                                 0xbdbdbd, width - 24);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -height / 24);
    if (touch_hint) {
        lv_obj_t *keys = menu_label(screen, "Volume: Move   Power: Select", small,
                                    0xbdbdbd, width - 24);
        lv_obj_align(keys, LV_ALIGN_BOTTOM_MID, 0, -height / 100);
    }
    lv_refr_now(disp);
    return 0;
}

int boot_menu_render(int width,int height,const char *const *titles,int count,int selected,
                     const char *hint,demo_pixel_fn pixel,void *ctx)
{
    boot_menu_end();
    int ret=boot_menu_live(width,height,titles,count,selected,hint,NULL,pixel,ctx);
    boot_menu_end();
    return ret;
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
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x000000),0);
    lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    const lv_font_t *head=s->w>=800?&lv_font_montserrat_48:&lv_font_montserrat_32;
    const lv_font_t *keyfont=s->w>=800?&lv_font_montserrat_32:&lv_font_montserrat_14;
    struct ui_rect back=shell_back_rect(s);
    int keyboard=shell_has_keyboard(s);
    lv_obj_t *b=shell_box(screen,back,s->w/40,s->confirm_exit?0xffffff:0x181818);
    const char *back_text=keyboard?LV_SYMBOL_LEFT:
        s->confirm_exit?"Confirm exit":LV_SYMBOL_LEFT "  Back to menu";
    lv_obj_center(menu_label(b,back_text,head,s->confirm_exit?0x000000:0xf5f5f5,0));
    lv_obj_t *title=menu_label(screen,s->title,head,0xf5f5f5,0);
    lv_obj_set_pos(title,keyboard?back.x+back.w+s->w/28:s->w/32,s->h/22);
    if(!keyboard) {
        const char *msg=s->mode==SHELL_UMS?"Eject on host before exiting":
                        s->mode==SHELL_FASTBOOT?"Wait for host transfers to finish":
                        "Swipe log to scroll";
        lv_obj_t *hint=menu_label(screen,msg,keyfont,0xbdbdbd,s->w-s->w/16);
        lv_obj_set_pos(hint,s->w/32,s->h*81/100);
    }
    if (s->battery[0]) {
        char label[48];
        battery_text(label,sizeof(label),s->battery);
        lv_obj_t *battery = menu_label(screen, label, keyfont, 0xbdbdbd, 0);
        lv_obj_align(battery, LV_ALIGN_TOP_RIGHT, -s->w/32, keyboard?back.y+back.h/3:s->h/22);
    }
    shell_box(screen,shell_terminal_rect(s),0,0x0a0a0a);
    for(int i=0;i<shell_key_count(s);i++){
        struct shell_key k=shell_key_at(s,i);
        int active=k.code==SK_ENTER||(k.code==SK_SHIFT&&s->shift)||
          (k.code==SK_CTRL&&s->ctrl)||(k.code==SK_ALT&&s->alt)||(k.code==SK_SYMBOL&&s->symbols);
        lv_obj_t *o=shell_box(screen,k.rect,s->w/65,active?0xffffff:0x181818);
        const char *label=k.label;
        if(k.code==SK_UP)label=LV_SYMBOL_UP;
        if(k.code==SK_DOWN)label=LV_SYMBOL_DOWN;
        if(k.code==SK_LEFT)label=LV_SYMBOL_LEFT;
        if(k.code==SK_RIGHT)label=LV_SYMBOL_RIGHT;
        lv_obj_center(menu_label(o,label,keyfont,active?0x000000:0xf5f5f5,k.rect.w-4));
    }
    lv_refr_now(disp);
    lv_disp_remove(disp);lv_deinit();put_pixel=NULL;pixel_context=NULL;
    s->render_valid=0;
    shell_render_text(s,pixel,ctx);
    return 0;
}
/* Antialiased fixed-width font. Redraw only changed visible cells and cursor. */
void shell_render_text(struct shell_state *s,demo_pixel_fn pixel,void *ctx)
{
    const int w=s->cell, h=s->line;
    struct ui_rect r=shell_terminal_rect(s);
    int first=s->last+1-s->visible;if(first<0)first=0;
    first-=s->scroll;if(first<0)first=0;
    int cursor_row=(!s->scroll && s->row>=first && s->row<first+s->visible)?s->row-first:-1;
    int cursor_col=s->col;
    if (!s->render_valid)
        for(int y=r.y;y<r.y+r.h;y++)
            for(int x=r.x;x<r.x+r.w;x++)pixel(ctx,x,y,0x0a0a0a);
    for(int row=0;row<s->visible;row++) {
        for(int col=0;col<s->cols;col++) {
            unsigned ch=first+row<=s->last?(unsigned char)s->cells[first+row][col]:' ';
            if (ch<32||ch>126)ch='?';
            int cursor = row==cursor_row && col==cursor_col;
            int previous = row==s->render_cursor_row && col==s->render_cursor_col;
            if(s->render_valid && s->rendered[row][col]==ch && cursor==previous)continue;
            s->rendered[row][col]=ch;
            const unsigned char *bits=w==16?terminal_26[ch-32]:terminal_17[ch-32];
            int x0=r.x+12+col*w,y0=r.y+12+row*h;
            for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
                int i=y*w+x;
                unsigned a=(bits[i/2] >> (i%2?0:4))&15;
                unsigned gray=10+(235*a+7)/15;
                unsigned rgb=(gray<<16)|(gray<<8)|gray;
                if(cursor && y>=h-2 && x<w-2)rgb=0xffffff;
                if(ui_contains(r,x0+x,y0+y))pixel(ctx,x0+x,y0+y,rgb);
            }
        }
    }
    s->render_valid=1;s->render_cursor_row=cursor_row;s->render_cursor_col=cursor_col;
    s->dirty=0;
}

struct ui_rect phone_control(int w,int h,int slot)
{
    if(slot==2)return (struct ui_rect){w/4,h*83/100,w/2,h/12};
    return (struct ui_rect){slot?w*53/100:w/10,h*63/100,w*37/100,h/12};
}
int phone_panel(int width, int height, const char *title,
                       const char *value, const char *detail, int progress, int brightness,
                       demo_pixel_fn pixel, void *ctx)
{
    static lv_disp_draw_buf_t buffer;
    static lv_disp_drv_t driver;
    if (!pixel || width < 320 || width > MAX_WIDTH || height < 560 || height > 4096)
        return -1;
    boot_menu_end();
    put_pixel = pixel;
    pixel_context = ctx;
    lv_init();
    lv_disp_draw_buf_init(&buffer, pixels, NULL, width * ROWS);
    lv_disp_drv_init(&driver);
    driver.hor_res=width; driver.ver_res=height;
    driver.draw_buf=&buffer; driver.flush_cb=flush;
    lv_disp_t *disp=lv_disp_drv_register(&driver);
    if(!disp){lv_deinit();put_pixel=NULL;return -1;}
    lv_obj_t *screen=lv_disp_get_scr_act(disp);
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x000000),0);
    lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    const lv_font_t *font=width>=720?&lv_font_montserrat_48:&lv_font_montserrat_32;
    lv_obj_t *name=menu_label(screen,title,font,0xf5f5f5,width*9/10);
    lv_obj_align(name,LV_ALIGN_TOP_MID,0,height/6);
    lv_obj_t *arc=lv_arc_create(screen);
    lv_obj_set_size(arc,width*3/5,width*3/5);
    lv_obj_align(arc,LV_ALIGN_CENTER,0,-height/16);
    lv_arc_set_bg_angles(arc,0,360);
    lv_arc_set_rotation(arc,270);
    lv_arc_set_range(arc,0,100);
    lv_arc_set_value(arc,progress<0?0:progress);
    lv_obj_remove_style(arc,NULL,LV_PART_KNOB);
    lv_obj_set_style_arc_color(arc,lv_color_hex(0x404040),LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc,lv_color_hex(0xffffff),LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc,width/42,LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc,width/42,LV_PART_INDICATOR);
    lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *num=menu_label(screen,value,font,0xffffff,width/2);
    lv_obj_align_to(num,arc,LV_ALIGN_CENTER,0,0);
    lv_obj_t *hint=menu_label(screen,detail,&lv_font_montserrat_32,0xbdbdbd,width*9/10);
    lv_obj_align(hint,LV_ALIGN_BOTTOM_MID,0,brightness?-height/4:-height/7);
    if(brightness){
        const char *labels[]={"- 5%","+ 5%",LV_SYMBOL_LEFT "  Back"};
        for(int i=0;i<3;i++){
            struct ui_rect r=phone_control(width,height,i);
            lv_obj_t *card=lv_obj_create(screen);
            lv_obj_remove_style_all(card);
            lv_obj_set_pos(card,r.x,r.y);
            lv_obj_set_size(card,r.w,r.h);
            lv_obj_set_style_radius(card,width/30,0);
            lv_obj_set_style_bg_color(card,lv_color_hex(i==2?0x242424:0xffffff),0);
            lv_obj_set_style_bg_opa(card,LV_OPA_COVER,0);
            lv_obj_center(menu_label(card,labels[i],font,i==2?0xffffff:0,0));
        }
    }
    lv_refr_now(disp);
    lv_disp_remove(disp);lv_deinit();put_pixel=NULL;pixel_context=NULL;
    return 0;
}

int phone_power_render(int w,int h,const char *title,const char *value,
                       const char *detail,int progress,demo_pixel_fn pixel,void *ctx)
{
    return phone_panel(w,h,title,value,detail,progress,0,pixel,ctx);
}
