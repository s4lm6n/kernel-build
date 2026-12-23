/* SPDX-License-Identifier: MIT */
#include <string.h>
#include "lvgl.h"
#include "demo.h"
#include "shell.h"
#include "touch.h"

int shell_fetch_format(char *out,unsigned len,const char *version,unsigned ram_mib,
                       int width,int height,const char *touch,const char *battery)
{
    char display[48];
    if(width>0 && height>0)
        lv_snprintf(display,sizeof(display),"%d x %d",width,height);
    else
        lv_snprintf(display,sizeof(display),"Unavailable");
    return lv_snprintf(out,len,
        "Poco F1 / U-Boot\n"
        "-----------------\n"
        "Device    : Xiaomi Poco F1 (beryllium)\n"
        "SoC       : Qualcomm Snapdragon 845\n"
        "Firmware  : %s\n"
        "Arch      : AArch64\n"
        "Memory    : %u MiB (reported RAM)\n"
        "Display   : %s\n"
        "Touch     : %s\n"
        "Battery   : %s\n\n",
        version,ram_mib,display,touch,battery&&*battery?battery:"Unavailable");
}

int shell_has_keyboard(const struct shell_state *s)
{
    return s->mode==SHELL_NORMAL || s->mode==SHELL_SERIAL;
}

int shell_back_action(struct shell_state *s)
{
    if(s->mode==SHELL_FASTBOOT || s->mode==SHELL_UMS) {
        if(!s->confirm_exit) { s->confirm_exit=1; return 0; }
        s->confirm_exit=0;
    }
    return 1;
}

struct ui_rect shell_terminal_rect(const struct shell_state *s)
{
    int m = s->w / 32;
    return (struct ui_rect){m, s->h * 13 / 100, s->w - 2*m, s->h * (shell_has_keyboard(s)?42:65) / 100};
}
struct ui_rect shell_back_rect(const struct shell_state *s)
{
    if(!shell_has_keyboard(s))
        return (struct ui_rect){s->w/32,s->h*88/100,s->w-2*(s->w/32),s->h*8/100};
    return (struct ui_rect){s->w / 32, s->h / 30, s->w / 7, s->h / 14};
}
void shell_init_mode(struct shell_state *s,int w,int h,enum shell_mode mode,const char *title)
{
    memset(s, 0, sizeof(*s));
    s->w = w; s->h = h; s->mode=mode;
    lv_snprintf(s->title,sizeof(s->title),"%s",title);
    s->cell = w >= 800 ? 16 : 11;
    s->line = w >= 800 ? 34 : 23;
    struct ui_rect r = shell_terminal_rect(s);
    s->cols = (r.w - 24) / s->cell;
    if (s->cols > SHELL_COLS) s->cols = SHELL_COLS;
    s->visible = (r.h - 24) / s->line;
    if (s->visible > SHELL_LINES) s->visible = SHELL_LINES;
    memset(s->cells, ' ', sizeof(s->cells));
    s->dirty = 1;
}

void shell_init(struct shell_state *s,int w,int h)
{
    shell_init_mode(s,w,h,SHELL_NORMAL,"U-Boot Shell");
}

static void next_line(struct shell_state *s)
{
    s->col = 0;
    if (++s->row == SHELL_LINES) {
        memmove(s->cells[0], s->cells[1], sizeof(s->cells) - SHELL_COLS);
        memset(s->cells[SHELL_LINES-1], ' ', SHELL_COLS);
        s->row--;
    }
    if (s->row > s->last) s->last = s->row;
}
void shell_feed(struct shell_state *s, char c)
{
    unsigned char ch = c;
    s->dirty = 1;
    if (s->esc == 1) { s->esc = ch == '[' ? 2 : 0; s->param = 0; return; }
    if (s->esc == 2) {
        if (ch >= '0' && ch <= '9') {
            if (s->param < 1000) s->param = 10*s->param + ch-'0';
            return;
        }
        if (ch == ';' || ch == '?') { s->param = 0; return; }
        int n = s->param ? s->param : 1;
        if (ch == 'K') memset(s->cells[s->row]+s->col, ' ', s->cols-s->col);
        else if (ch == 'J' && s->param == 2) {
            memset(s->cells, ' ', sizeof(s->cells));
            s->row = s->col = s->last = s->scroll = 0;
        } else if (ch == 'H' || ch == 'f') { s->row = s->col = 0; }
        else if (ch == 'A') s->row = n > s->row ? 0 : s->row-n;
        else if (ch == 'B') s->row = s->row+n > s->last ? s->last : s->row+n;
        else if (ch == 'C') s->col = s->col+n >= s->cols ? s->cols-1 : s->col+n;
        else if (ch == 'D') s->col = n > s->col ? 0 : s->col-n;
        s->esc = 0; return;
    }
    if (ch == 27) { s->esc = 1; return; }
    if (ch == '\r') { s->col = 0; return; }
    if (ch == '\n') { next_line(s); return; }
    if (ch == 8 || ch == 127) {
        if (s->col) s->col--;
        else if (s->row) { s->row--; s->col = s->cols-1; }
        return;
    }
    if (ch == '\t') {
        int n = 8 - s->col % 8;
        while (n--) shell_feed(s, ' ');
        return;
    }
    if (ch < 32 || ch > 126) return;
    s->cells[s->row][s->col++] = ch;
    if (s->col == s->cols) next_line(s);
}

static const int utilities[] = {SK_ESC,SK_TAB,SK_CTRL,SK_ALT,SK_UP,SK_DOWN};
static const int numbers[] = {'1','2','3','4','5','6','7','8','9','0'};
static const int alpha1[] = {'q','w','e','r','t','y','u','i','o','p'};
static const int alpha2[] = {'a','s','d','f','g','h','j','k','l'};
static const int alpha3[] = {SK_SHIFT,'z','x','c','v','b','n','m',SK_BS};
static const int sym1[] = {'!','@','#','$','%','^','&','*','(',')'};
static const int sym2[] = {'-','_','=','+','[',']','{','}','/'};
static const int sym3[] = {SK_SHIFT,'\\','|',':',';','"','\'','?',SK_BS};
static const int sym4[] = {'<','>','~','`',SK_SYMBOL, ' ', SK_ENTER};
static const int bottom[] = {SK_SYMBOL,',',' ','.',SK_ENTER};
static const int arrows[] = {SK_LEFT,SK_RIGHT};
struct keyrow { const int *codes; int count; };
static struct keyrow shell_row(const struct shell_state *s, int row)
{
    switch(row) {
    case 0: return (struct keyrow){utilities,6};
    case 1: return (struct keyrow){numbers,10};
    case 2: return (struct keyrow){s->symbols?sym1:alpha1,10};
    case 3: return (struct keyrow){s->symbols?sym2:alpha2,9};
    case 4: return (struct keyrow){s->symbols?sym3:alpha3,9};
    case 5: return (struct keyrow){s->symbols?sym4:bottom,s->symbols?7:5};
    default:return (struct keyrow){arrows,2};
    }
}
static int weight(int code)
{
    if (code == ' ') return 4;
    if (code == SK_ENTER || code == SK_SYMBOL) return 2;
    return 1;
}
static const char *special_label(int code)
{
    switch(code) {
    case SK_ESC:return "Esc"; case SK_TAB:return "Tab"; case SK_CTRL:return "Ctrl";
    case SK_ALT:return "Alt"; case SK_UP:return "Up"; case SK_DOWN:return "Down";
    case SK_LEFT:return "<"; case SK_RIGHT:return ">"; case SK_SHIFT:return "Shift";
    case SK_BS:return "Del"; case SK_SYMBOL:return "#+="; case SK_ENTER:return "Enter";
    case ' ':return "Space"; default:return 0;
    }
}
int shell_key_count(const struct shell_state *s)
{
    if(!shell_has_keyboard(s))return 0;
    int n=0; for(int r=0;r<7;r++) n+=shell_row(s,r).count; return n;
}
struct shell_key shell_key_at(const struct shell_state *s,int index)
{
    struct shell_key k = {0};
    int gap=s->w/95, margin=s->w/32, step=s->h*40/100/7;
    int usable=s->w-2*margin;
    for(int row=0;row<7;row++) {
        struct keyrow r=shell_row(s,row);
        if(index>=r.count) {index-=r.count;continue;}
        if(index<0)return k;
        int total=0, before=0;
        for(int j=0;j<r.count;j++) {int w=weight(r.codes[j]);total+=w;if(j<index)before+=w;}
        k.code=r.codes[index];
        int units = row==3 || row==4 ? 10 : total;
        int span=(usable-gap*(r.count-1))*total/units;
        int base=margin+(usable-span-gap*(r.count-1))/2;
        k.rect=(struct ui_rect){base+span*before/total+index*gap,
            s->h*57/100+row*step,span*(before+weight(k.code))/total-span*before/total,
            step-gap};
        const char *l=special_label(k.code);
        if(l) { if(k.code==SK_SYMBOL && s->symbols) l="ABC"; strcpy(k.label,l); }
        else { if(s->shift && k.code>='a' && k.code<='z') k.code-='a'-'A'; k.label[0]=k.code; }
        return k;
    }
    return k;
}
static int shell_hit(const struct shell_state *s,int x,int y)
{
    if(ui_contains(shell_back_rect(s),x,y)) return SK_BACK;
    for(int i=0;i<shell_key_count(s);i++) {
        struct shell_key k=shell_key_at(s,i);
        if(ui_contains(k.rect,x,y)) return k.code;
    }
    return 0;
}
int shell_touch(struct shell_state *s,int sample,int x,int y)
{
    if(sample==TOUCH_INVALID){s->armed=s->tracking=0;return 0;}
    if(sample==TOUCH_PRESS){
        if(!s->armed)return 0;
        if(!s->tracking){s->tracking=1;s->start_x=x;s->start_y=y;}
        s->last_x=x;s->last_y=y;return 0;
    }
    if(sample!=TOUCH_RELEASE)return 0;
    s->armed=1;if(!s->tracking)return 0;
    s->tracking=0;
    int dy=s->last_y-s->start_y;
    if(ui_contains(shell_terminal_rect(s),s->start_x,s->start_y)){
        int max=s->last+1-s->visible;if(max<0)max=0;
        int n=s->scroll+dy/s->line;
        s->scroll=n<0?0:n>max?max:n;s->dirty=1;return 0;
    }
    if(dy>s->h/40 || dy< -s->h/40)return 0;
    int k=shell_hit(s,s->start_x,s->start_y);
    return k==shell_hit(s,s->last_x,s->last_y)?k:0;
}
int shell_key_bytes(struct shell_state *s,int code,char out[4])
{
    int n=0;
    if(code==SK_SHIFT){s->shift=!s->shift;return 0;}
    if(code==SK_CTRL){s->ctrl=!s->ctrl;return 0;}
    if(code==SK_ALT){s->alt=!s->alt;return 0;}
    if(code==SK_SYMBOL){s->symbols=!s->symbols;s->shift=0;return 0;}
    if(code==SK_BACK || !code)return 0;
    if(code==SK_UP || code==SK_DOWN || code==SK_LEFT || code==SK_RIGHT){
        out[n++]=27;out[n++]='[';out[n++]=code==SK_UP?'A':code==SK_DOWN?'B':code==SK_RIGHT?'C':'D';
    } else {
        if(s->alt)out[n++]=27;
        if(code==SK_ESC)code=27;
        else if(code==SK_TAB)code='\t';
        else if(code==SK_ENTER)code='\r';
        else if(code==SK_BS)code=8;
        else if(s->ctrl && ((code>='a'&&code<='z')||(code>='A'&&code<='Z')))code&=31;
        if(code<128)out[n++]=code;
    }
    s->ctrl=s->alt=s->shift=0;s->scroll=0;s->dirty=1;
    return n;
}
