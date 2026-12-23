// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <assert.h>
#include "../src/demo.h"
enum { W=1080,H=2246 };
static unsigned int fb[W*H];
static void pixel(void *ctx,int x,int y,unsigned int rgb)
{
    assert(x>=0 && x<W && y>=0 && y<H);
    fb[y*W+x]=rgb;
}
int main(int argc,char **argv){
    assert(argc==3);
    for(int i=0;i<2;i++){
        assert(!phone_power_render(W,H,i?"Charging monitor":"Poco F1",
            i?"57%":"U-Boot",i?"USB present | RTC --":"Starting boot manager",
            i?57:100,pixel,NULL));
        assert(fb[0]==0x000000);
        FILE *f=fopen(argv[i+1],"wb");assert(f);
        fprintf(f,"P6\n%d %d\n255\n",W,H);
        for(int j=0;j<W*H;j++){fputc(fb[j]>>16,f);fputc(fb[j]>>8,f);fputc(fb[j],f);}
        assert(!fclose(f));
    }
    puts("PASS: splash and charging monitor LVGL framebuffer rendering");
}
