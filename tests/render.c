/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "../src/demo.h"
enum { W = 1080, H = 2246 };
static uint32_t fb[W * H];
static unsigned char drawn[W * H];
static int invalid;
static void pixel(void *ctx, int x, int y, unsigned int rgb)
{
    (void)ctx;
    if (x < 0 || x >= W || y < 0 || y >= H) {
        invalid = 1;
        return;
    }
    fb[y * W + x] = rgb;
    drawn[y * W + x] = 1;
}
int main(int argc, char **argv)
{
    if (argc != 2 || boot_demo_render(W, H, pixel, NULL) ||
        boot_demo_render(W, H, pixel, NULL) || invalid)
        return 1;
    for (int i = 0; i < W * H; i++)
        if (!drawn[i]) return 2;
    if (fb[0] != 0x10141e || fb[(H * 2 / 9 + 50) * W + W / 4] != 0x334e79 ||
        fb[(H * 4 / 11 + 50) * W + W / 4] != 0x265c4e)
        return 3;
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 4;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        fputc(fb[i] >> 16, f);
        fputc(fb[i] >> 8, f);
        fputc(fb[i], f);
    }
    if (fclose(f)) return 5;
    puts("PASS: LVGL rendered full framebuffer twice; bounds and palette verified");
    return 0;
}
