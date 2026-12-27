/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../src/demo.h"
enum { W = 1080, H = 2246 };
static uint32_t fb[W * H];
static unsigned char drawn[W * H];
static int invalid;
static unsigned writes;
static void pixel(void *ctx, int x, int y, unsigned int rgb)
{
    (void)ctx;
    if (x < 0 || x >= W || y < 0 || y >= H) {
        invalid = 1;
        return;
    }
    writes++;
    fb[y * W + x] = rgb;
    drawn[y * W + x] = 1;
}
static int render(const char *const *titles, int count, int selected)
{
    memset(drawn, 0, sizeof(drawn));
    if (boot_menu_render(W, H, titles, count, selected, "Touch: 87 | Tap / Swipe", pixel, NULL) || invalid)
        return 1;
    for (int i = 0; i < W * H; i++)
        if (!drawn[i]) return 2;
    struct ui_rect r = boot_menu_rect(W,H,selected%BOOT_MENU_PAGE);
    if(fb[(r.y+r.h/5)*W+r.x+r.w/2]!=0xffffff)return 3;
    int other=(selected%BOOT_MENU_PAGE)==0?1:0;
    if (selected/BOOT_MENU_PAGE*BOOT_MENU_PAGE+other<count) {
        r=boot_menu_rect(W,H,other);
        if(fb[(r.y+r.h/5)*W+r.x+r.w/2]!=0x181818)return 4;
    }
    return 0;
}
static int save(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        fputc(fb[i] >> 16, f);
        fputc(fb[i] >> 8, f);
        fputc(fb[i], f);
    }
    return fclose(f) != 0;
}
int main(int argc, char **argv)
{
    const char *titles[] = {
        "Boot", "Enable serial console gadget", "Enable USB mass storage",
        "Enable fastboot mode", "Drop to shell", "Reset device", "Dump clocks",
        "Dump environment", "Board info", "Dump bootargs", "Power off",
        "Touchscreen test", "LVGL display test", "Exit", "Text menu"
    };
    int count = sizeof(titles) / sizeof(titles[0]);
    if (argc != 3) return 1;
    if (boot_menu_move(count, 0, -1) != 0 ||
        boot_menu_move(count, count - 1, 1) != count - 1 ||
        boot_menu_move(count, 6, 1) != 7 ||
        boot_menu_move(count, 7, -1) != 6 ||
        boot_menu_move(count, count, -1) != -1 ||
        boot_menu_render(W, H, titles, count, count, NULL, pixel, NULL) != -1)
        return 2;
    for (int i = 0; i < count; i++) {
        int ret = render(titles, count, i);
        if (ret) {
            fprintf(stderr, "selection %d: %d\n", i, ret);
            return 3;
        }
        if (i == 0 && save(argv[1])) return 4;
        if (i == count - 1 && save(argv[2])) return 5;
    }
    const char *many[100];
    for (int i = 0; i < 100; i++) many[i] = "Dynamic entry";
    if (render(many, 100, 99) || render(many, 100, 0)) return 6;
    if(battery_percent(0,0)!=0 || battery_percent(255,255)!=100 ||
       battery_percent(128,128)!=50 || battery_percent(127,128)!=-1 ||
       battery_percent(-1,-1)!=-1)return 7;
    if(boot_menu_live(W,H,titles,count,0,"Touch: ready","73% CHG|19:12 IST|+500 mA",pixel,NULL))return 8;
    /* top 6% clear of notch, actual time glyphs centered, icon at right */
    int center=0,right=0;
    for(int y=0;y<H*6/100;y++)
        for(int x=0;x<W;x++)if(fb[y*W+x])return 15;
    for(int y=H*6/100;y<H*10/100;y++)
        for(int x=0;x<W;x++)if(fb[y*W+x]){
            if(x>W*40/100 && x<W*60/100)center++;
            if(x>W*75/100)right++;
        }
    if(!center||!right)return 16;
    if(save(argv[1]))return 9;
    writes=0;
    if(boot_menu_live(W,H,titles,count,1,"Touch: ready","73% CHG|19:12 IST|+500 mA",pixel,NULL))return 10;
    if(!writes||writes>=W*H/2||invalid)return 11;
    struct ui_rect active=boot_menu_rect(W,H,1);
    if(fb[(active.y+active.h/5)*W+active.x+active.w/2]!=0xffffff)return 12;
    writes=0;
    if(boot_menu_live(W,H,titles,count,1,"Touch: ready","72%|19:13 IST|-120 mA",pixel,NULL))return 13;
    if(!writes||writes>=W*H/2||invalid)return 14;
    boot_menu_end();
    puts("PASS: battery scaling, same-page selection partial redraw and live battery updates");
    puts("PASS: all 15 upstream menu positions, compact grid, boundary navigation, 100 entries and highlight");
    return 0;
}
