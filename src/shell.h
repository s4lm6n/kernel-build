/* SPDX-License-Identifier: MIT */
#ifndef BOOT_LVGL_SHELL_H
#define BOOT_LVGL_SHELL_H
/* Include demo.h first. State and layout are shared by CI and firmware. */
#define SHELL_LINES 128
#define SHELL_COLS 96
enum shell_code { SK_ESC=128, SK_TAB, SK_CTRL, SK_ALT, SK_UP, SK_DOWN,
    SK_LEFT, SK_RIGHT, SK_SHIFT, SK_BS, SK_SYMBOL, SK_ENTER, SK_BACK };
enum shell_mode { SHELL_NORMAL, SHELL_SERIAL, SHELL_FASTBOOT, SHELL_UMS, SHELL_INFO };
struct shell_key { struct ui_rect rect; int code; char label[12]; };
struct shell_state {
    int w,h, cols, visible, cell, line, row, col, last, scroll;
    int esc, param, dirty, shift, ctrl, alt, symbols;
    enum shell_mode mode;
    int confirm_exit;
    char title[40];
    int armed, tracking, start_x,start_y,last_x,last_y;
    char cells[SHELL_LINES][SHELL_COLS];
    char battery[48];
    int render_valid, render_cursor_row, render_cursor_col;
    char rendered[SHELL_LINES][SHELL_COLS];
};
void shell_init(struct shell_state *s, int w, int h);
void shell_init_mode(struct shell_state *s,int w,int h,enum shell_mode mode,const char *title);
int shell_has_keyboard(const struct shell_state *s);
int shell_back_action(struct shell_state *s);
int shell_fetch_format(char *out,unsigned len,const char *version,unsigned ram_mib,
                       int width,int height,const char *touch,const char *battery);
void shell_feed(struct shell_state *s, char c);
struct ui_rect shell_terminal_rect(const struct shell_state *s);
struct ui_rect shell_back_rect(const struct shell_state *s);
int shell_key_count(const struct shell_state *s);
struct shell_key shell_key_at(const struct shell_state *s, int index);
int shell_touch(struct shell_state *s, int sample, int x, int y);
int shell_key_bytes(struct shell_state *s, int code, char out[4]);
int shell_render(struct shell_state *s, demo_pixel_fn pixel, void *ctx);
void shell_render_text(struct shell_state *s, demo_pixel_fn pixel, void *ctx);
#endif
