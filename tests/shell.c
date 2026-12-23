/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../src/demo.h"
#include "../src/shell.h"
#include "../src/touch.h"
enum { W=1080,H=2246 };
static uint32_t fb[W*H];
static unsigned char drawn[W*H];
static int bad;
static unsigned writes;
static void pixel(void *ctx,int x,int y,unsigned int rgb)
{
    (void)ctx;
    if(x<0||x>=W||y<0||y>=H){bad=1;return;}
    writes++;
    fb[y*W+x]=rgb;drawn[y*W+x]=1;
}
static struct shell_state state;
static void feed(const char *s){while(*s)shell_feed(&state,*s++);}
static struct shell_key key(int code)
{
    for(int i=0;i<shell_key_count(&state);i++){
        struct shell_key k=shell_key_at(&state,i);
        if(k.code==code)return k;
    }
    assert(0);return (struct shell_key){0};
}
static int tap(int code)
{
    struct shell_key k=key(code);
    int x=k.rect.x+k.rect.w/2,y=k.rect.y+k.rect.h/2;
    assert(shell_touch(&state,TOUCH_PRESS,x,y)==0);
    return shell_touch(&state,TOUCH_RELEASE,0,0);
}
static void layout_check(void)
{
    for(int i=0;i<shell_key_count(&state);i++){
        struct ui_rect a=shell_key_at(&state,i).rect;
        assert(a.w>0&&a.h>0&&a.x>=0&&a.y>=0&&a.x+a.w<=W&&a.y+a.h<=H);
        for(int j=i+1;j<shell_key_count(&state);j++){
            struct ui_rect b=shell_key_at(&state,j).rect;
            assert(a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y);
        }
    }
}
int main(int argc,char **argv)
{
    assert(argc==3);
    shell_init(&state,W,H);
    layout_check();
    char out[4];
    assert(shell_touch(&state,TOUCH_RELEASE,0,0)==0);
    assert(tap('q')=='q'&&shell_key_bytes(&state,'q',out)==1&&out[0]=='q');
    assert(tap(SK_CTRL)==SK_CTRL&&shell_key_bytes(&state,SK_CTRL,out)==0);
    assert(tap('c')=='c'&&shell_key_bytes(&state,'c',out)==1&&out[0]==3);
    assert(shell_key_bytes(&state,SK_UP,out)==3&&!memcmp(out,"\033[A",3));
    assert(shell_key_bytes(&state,SK_TAB,out)==1&&out[0]=='\t');
    assert(shell_key_bytes(&state,SK_ENTER,out)==1&&out[0]=='\r');
    assert(shell_key_bytes(&state,SK_SHIFT,out)==0&&tap('Q')=='Q');
    assert(shell_key_bytes(&state,'Q',out)==1&&out[0]=='Q'&&!state.shift);
    assert(shell_key_bytes(&state,SK_SYMBOL,out)==0);
    layout_check();
    assert(tap(';')==';'&&shell_key_bytes(&state,';',out)==1&&out[0]==';');
    assert(shell_key_bytes(&state,SK_SYMBOL,out)==0);
    struct ui_rect back=shell_back_rect(&state);
    assert(shell_touch(&state,TOUCH_PRESS,back.x+4,back.y+4)==0);
    assert(shell_touch(&state,TOUCH_RELEASE,0,0)==SK_BACK);
    feed("=> abc\bZ\r\n");
    assert(!memcmp(state.cells[0],"=> abZ",6)&&state.row==1);
    for(int i=0;i<300;i++)feed("line\n");
    assert(state.last==127&&state.row==127);
    shell_init(&state,W,H);
    char info[512];
    int len=shell_fetch_format(info,sizeof(info),"U-Boot 2027.01-rc5",5632,W,H,"FT8719 active","73% USB");
    assert(len>0&&len<(int)sizeof(info));
    assert(strstr(info,"Memory    : 5632 MiB")&&strstr(info,"Display   : 1080 x 2246")&&strstr(info,"Battery   : 73% USB"));
    feed(info);
    feed("=> ");
    strcpy(state.battery,"73% USB");
    assert(shell_render(&state,pixel,NULL)==0&&!bad);
    for(int i=0;i<W*H;i++)assert(drawn[i]);
    writes=0;
    shell_render_text(&state,pixel,NULL);
    assert(writes==0);
    feed("x");
    shell_render_text(&state,pixel,NULL);
    assert(writes>0&&writes<10000&&!bad);
    puts("PASS: antialiased monospace terminal and changed-cell redraw");
    FILE *f=fopen(argv[1],"wb");assert(f);
    fprintf(f,"P6\n%d %d\n255\n",W,H);
    for(int i=0;i<W*H;i++){fputc(fb[i]>>16,f);fputc(fb[i]>>8,f);fputc(fb[i],f);}
    assert(!fclose(f));
    shell_init_mode(&state,W,H,SHELL_FASTBOOT,"Fastboot");
    assert(shell_key_count(&state)==0);
    back=shell_back_rect(&state);
    assert(back.y>shell_terminal_rect(&state).y+shell_terminal_rect(&state).h);
    int x=back.x+back.w/2,y=back.y+back.h/2;
    /* Ignore a held finger from the previous screen. Two distinct taps are needed. */
    assert(shell_touch(&state,TOUCH_PRESS,x,y)==0);
    assert(shell_touch(&state,TOUCH_RELEASE,0,0)==0);
    assert(shell_touch(&state,TOUCH_PRESS,x,y)==0);
    assert(shell_touch(&state,TOUCH_RELEASE,0,0)==SK_BACK);
    assert(!shell_back_action(&state)&&state.confirm_exit);
    assert(shell_touch(&state,TOUCH_PRESS,x,y)==0);
    assert(shell_touch(&state,TOUCH_RELEASE,0,0)==SK_BACK);
    assert(shell_back_action(&state)&&!state.confirm_exit);
    feed("Fastboot\nUSB gadget ready\n");
    strcpy(state.battery,"73% USB");
    assert(shell_render(&state,pixel,NULL)==0&&!bad);
    f=fopen(argv[2],"wb");assert(f);
    fprintf(f,"P6\n%d %d\n255\n",W,H);
    for(int i=0;i<W*H;i++){fputc(fb[i]>>16,f);fputc(fb[i]>>8,f);fputc(fb[i],f);}
    assert(!fclose(f));
    shell_init_mode(&state,W,H,SHELL_UMS,"USB storage");
    assert(!shell_back_action(&state)&&shell_back_action(&state));
    shell_init_mode(&state,W,H,SHELL_INFO,"Board info");
    assert(shell_back_action(&state)&&shell_key_count(&state)==0);
    shell_init_mode(&state,W,H,SHELL_SERIAL,"Serial console");
    assert(shell_key_count(&state)>0&&shell_back_action(&state));
    puts("PASS: managed modes, held-touch rejection, USB exit confirmation and serial keyboard");
    puts("PASS: shell keyboard layout, touch keys, Ctrl/Shift/Tab/arrows, symbols, return, terminal editing, scrollback and framebuffer");
    return 0;
}
