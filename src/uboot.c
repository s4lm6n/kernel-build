// SPDX-License-Identifier: GPL-2.0+
#include <command.h>
#include <console.h>
#include <dm.h>
#include <linux/delay.h>
#include <linux/types.h>
#include <stdio.h>
#include <video.h>
#include "lvgl-demo.h"

static void fb_pixel(void *ctx, int x, int y, unsigned int rgb)
{
    struct video_priv *priv = ctx;
    unsigned char *p = (unsigned char *)priv->fb + y * priv->line_length;
    unsigned int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    if (priv->bpix == VIDEO_BPP16)
        ((u16 *)p)[x] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    else if (priv->format == VIDEO_X8B8G8R8)
        ((u32 *)p)[x] = (b << 16) | (g << 8) | r;
    else
        ((u32 *)p)[x] = rgb;
}

static int do_lvgl_demo(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
    struct udevice *dev;
    struct video_priv *priv;
    unsigned int bytes;
    int ret;

    ret = uclass_first_device_err(UCLASS_VIDEO, &dev);
    if (ret)
        return CMD_RET_FAILURE;
    priv = dev_get_uclass_priv(dev);
    if (!priv->fb || priv->rot || (priv->bpix != VIDEO_BPP16 &&
        (priv->bpix != VIDEO_BPP32 ||
         (priv->format != VIDEO_X8B8G8R8 && priv->format != VIDEO_X8R8G8B8)))) {
        printf("LVGL: unsupported framebuffer format or rotation\n");
        return CMD_RET_FAILURE;
    }
    bytes = VNBYTES(priv->bpix);
    if (priv->line_length < priv->xsize * bytes ||
        priv->line_length % bytes || (ulong)priv->fb % bytes ||
        priv->fb_size <= 0 ||
        (u64)priv->line_length * priv->ysize > priv->fb_size)
        return CMD_RET_FAILURE;
    ret = boot_demo_render(priv->xsize, priv->ysize, fb_pixel, priv);
    if (ret)
        return CMD_RET_FAILURE;
    ret = video_sync_copy_all(dev);
    if (!ret)
        ret = video_sync(dev, true);
    if (ret)
        return CMD_RET_FAILURE;
    for (int i = 0; i < 50; i++) {
        if (ctrlc())
            break;
        mdelay(100);
    }
    video_clear(dev);
    return CMD_RET_SUCCESS;
}

U_BOOT_CMD(lvgl_demo, 1, 0, do_lvgl_demo, "Show LVGL display test for five seconds", "");
