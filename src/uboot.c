// SPDX-License-Identifier: GPL-2.0+
#include <command.h>
#include <env.h>
#include <cli.h>
#include <menu.h>
#include <console.h>
#include <dm.h>
#include <linux/delay.h>
#include <linux/types.h>
#include <stdio.h>
#include <video.h>
#include <i2c.h>
#include <time.h>
#include <u-boot/schedule.h>
#include <linux/errno.h>
#include <linux/string.h>
#include "lvgl-touch.h"
#include "lvgl-demo.h"
#include "lvgl-uboot-menu.h"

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

static int get_framebuffer(struct udevice **vid, struct video_priv **fb)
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
    *vid = dev;
    *fb = priv;
    return 0;
}

static int sync_framebuffer(struct udevice *dev)
{
    int ret = video_sync_copy_all(dev);
    return ret ? ret : video_sync(dev, true);
}

/* FT8719 uses I2C14 address 0x38 on this EBBG-only build.  Do not
 * reconfigure display power or toggle reset while the bootloader splash is on.
 */
static int ft8719_read(struct udevice *chip, int *x, int *y)
{
    unsigned char report[FT8719_REPORT_SIZE];
    memset(report, 0xff, sizeof(report));
    int ret = dm_i2c_read(chip, 0, report, sizeof(report));
    if (ret)
        return -EIO;
    return ft8719_decode(report, x, y);
}

static struct udevice *ft8719_open(void)
{
    struct udevice *chip;
    int x, y;
    const char *off = env_get("lvgl_touch");
    if (off && !strcmp(off, "off"))
        return NULL;
    if (i2c_get_chip_for_busnum(14, 0x38, 1, &chip))
        return NULL;
    if (ft8719_read(chip, &x, &y) == -EIO)
        return NULL;
    return chip;
}

/* Negative return requests the original ANSI menu.  count includes Exit. */
int lvgl_bootmenu_select(struct bootmenu_data *menu, const char *const *titles)
{
    struct udevice *dev;
    struct video_priv *priv;
    struct cli_ch_state cch;
    int selected = menu->active;
    int count = menu->count + 1; /* additional Text menu entry */
    int ret = -1;
    struct boot_touch_state touch_state = {0};
    struct udevice *touch;
    ulong last_poll = 0;

    if (get_framebuffer(&dev, &priv))
        return -1;
    touch = ft8719_open();
    cli_ch_init(&cch);
    for (;;) {
        if (boot_menu_render(priv->xsize, priv->ysize, titles, count,
                             selected, touch != NULL, fb_pixel, priv) ||
            sync_framebuffer(dev))
            break;
        for (;;) {
            enum bootmenu_key key;
            int next;
            schedule();
            if (!touch) {
                key = bootmenu_loop(menu, &cch);
            } else {
                int ch = cli_ch_process(&cch, 0);
                if (!ch)
                    ch = cli_ch_process(&cch, tstc() ? getchar() : -ETIMEDOUT);
                key = bootmenu_conv_key(ch);
            }

            if (touch && get_timer(last_poll) >= 30) {
                int x = 0, y = 0, target = -1;
                last_poll = get_timer(0);
                int sample = ft8719_read(touch, &x, &y);
                if (sample == -EIO) {
                    touch = NULL; /* hardware keys remain responsive */
                    memset(&touch_state, 0, sizeof(touch_state));
                    break; /* redraw footer without touch hint */
                }
                enum boot_touch_action action = boot_touch_update(&touch_state,
                    priv->xsize, priv->ysize, count, selected, sample,
                    x * priv->xsize / 1080, y * priv->ysize / 2246, &target);
                if (action == TOUCH_SELECT) {
                    ret = target < menu->count ? target : -1;
                    goto out;
                }
                if (action == TOUCH_PAGE) {
                    selected = target;
                    break;
                }
            }
            if (key == BKEY_SELECT) {
                ret = selected < menu->count ? selected : -1;
                goto out;
            }
            if (key == BKEY_QUIT) {
                ret = menu->count - 1; /* existing Exit/Quit semantics */
                goto out;
            }
            if (key != BKEY_UP && key != BKEY_DOWN) {
                mdelay(10);
                continue;
            }
            memset(&touch_state, 0, sizeof(touch_state));
            next = boot_menu_move(count, selected, key == BKEY_UP ? -1 : 1);
            if (next >= 0 && next != selected) {
                selected = next;
                break;
            }
            mdelay(10);
        }
    }
out:
    video_clear(dev);
    return ret;
}

static int do_lvgl_demo(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
    struct udevice *dev;
    struct video_priv *priv;
    int ret;

    if (get_framebuffer(&dev, &priv))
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
