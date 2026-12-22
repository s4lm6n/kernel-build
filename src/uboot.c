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
#include <asm/gpio.h>
#include <dm/pinctrl.h>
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

/* Reset only the FT8719, never toggle the shared LAB panel rail. */
static int ft8719_read(struct udevice *chip, int *x, int *y)
{
    unsigned char report[FT8719_REPORT_SIZE];
    memset(report, 0xff, sizeof(report));
    int ret = dm_i2c_read(chip, 0, report, sizeof(report));
    if (ret)
        return ret < TOUCH_INVALID ? ret : -EIO;
    return ft8719_decode(report, x, y);
}

static struct udevice *ft8719_open(char *hint, size_t len)
{
    struct udevice *bus, *chip;
    struct gpio_desc reset;
    const char *stage = "GPIO bus";
    int x, y, ret;
    u8 id = 0xff, fw = 0xff, vendor = 0xff;
    const char *off = env_get("lvgl_touch");
    if (off && !strcmp(off, "off")) {
        snprintf(hint, len, "Touch: disabled");
        return NULL;
    }
    ret = uclass_get_device_by_seq(UCLASS_I2C, 14, &bus);
    if (ret)
        goto fail;
    stage = "pins";
    ret = pinctrl_select_state(bus, "default");
    if (ret)
        goto fail;
    /* Bind without a probe transfer: the touch controller may still be in reset. */
    stage = "chip";
    ret = i2c_get_chip(bus, 0x38, 1, &chip);
    if (ret)
        goto fail;
    stage = "reset";
    if (!dev_has_ofnode(chip)) {
        ret = -ENODEV;
        goto fail;
    }
    ret = pinctrl_select_state(chip, "default");
    if (ret)
        goto fail;
    ret = gpio_request_by_name(chip, "reset-gpios", 0, &reset,
                               GPIOD_IS_OUT | GPIOD_IS_OUT_ACTIVE);
    if (ret)
        goto fail;
    mdelay(10);
    ret = dm_gpio_get_value(&reset);
    if (ret != 1) {
        /* Deassert even if pin readback fails. */
        dm_gpio_set_value(&reset, 0);
        dm_gpio_free(chip, &reset);
        stage = "reset low";
        ret = ret < 0 ? ret : -EIO;
        goto fail;
    }
    ret = dm_gpio_set_value(&reset, 0);
    if (!ret) {
        int value = dm_gpio_get_value(&reset);
        if (value != 0) {
            stage = "reset high";
            ret = value < 0 ? value : -EIO;
        }
    }
    dm_gpio_free(chip, &reset);
    if (ret)
        goto fail;
    mdelay(500);
    stage = "ID read";
    ret = dm_i2c_read(chip, 0xa3, &id, 1);
    if (ret)
        goto fail;
    /* Linux edt-ft5x06 does not require A3 to be populated. Some generic
     * firmwares return zero or FF in identification registers. Read the
     * two registers that Linux actually uses, but never treat zero ID
     * alone as proof of a dead controller. Idle/arbitration checks in
     * GPIO I2C rule out a stuck-low line falsely ACKing every address.
     */
    stage = "FW read";
    ret = dm_i2c_read(chip, 0xa6, &fw, 1);
    if (ret)
        goto fail;
    stage = "vendor read";
    ret = dm_i2c_read(chip, 0xa8, &vendor, 1);
    if (ret)
        goto fail;
    printf("FT8719: ID=%02x FW=%02x vendor=%02x\n", id, fw, vendor);
    stage = "report";
    ret = ft8719_read(chip, &x, &y);
    if (ret < TOUCH_INVALID)
        goto fail;
    if (ret == TOUCH_INVALID) {
        snprintf(hint, len, "Touch: invalid report ID=%02x FW=%02x V=%02x", id, fw, vendor);
        return NULL;
    }
    /* Menu actions still require a valid single contact and release. */
    snprintf(hint, len, "Touch: ID=%02x FW=%02x V=%02x", id, fw, vendor);
    return chip;
fail:
    printf("FT8719: %s failed (%d)\n", stage, ret);
    snprintf(hint, len, "Touch: %s error %d", stage, ret);
    return NULL;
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
    char touch_hint[64];

    if (get_framebuffer(&dev, &priv))
        return -1;
    touch = ft8719_open(touch_hint, sizeof(touch_hint));
    cli_ch_init(&cch);
    for (;;) {
        if (boot_menu_render(priv->xsize, priv->ysize, titles, count,
                             selected, touch_hint, fb_pixel, priv) ||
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
                if (sample < TOUCH_INVALID) {
                    touch = NULL; /* hardware keys remain responsive */
                    snprintf(touch_hint, sizeof(touch_hint), "Touch: polling error %d", sample);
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

/* Read-only touch report test; no boot action is dispatched. */
static int do_lvgl_touch_test(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
    char hint[64];
    struct udevice *chip = ft8719_open(hint, sizeof(hint));
    printf("%s\n", hint);
    if (!chip) {
        mdelay(3000);
        return CMD_RET_FAILURE;
    }
    printf("Tap anywhere for 10 seconds; Ctrl-C exits.\n");
    ulong start = get_timer(0);
    int old = -2, old_x = -1, old_y = -1;
    while (get_timer(start) < 10000 && !ctrlc()) {
        int x = 0, y = 0, sample;
        unsigned char report[FT8719_REPORT_SIZE];
        int rc = dm_i2c_read(chip, 0, report, sizeof(report));
        sample = rc ? (rc < TOUCH_INVALID ? rc : -EIO) :
                      ft8719_decode(report, &x, &y);
        if (sample < TOUCH_INVALID) {
            printf("FT8719: polling error %d\n", sample);
            mdelay(2000);
            return CMD_RET_FAILURE;
        }
        if (sample != old || (sample == TOUCH_PRESS && (x != old_x || y != old_y))) {
            printf("Raw: %02x %02x %02x %02x %02x %02x %02x\n",
                   report[0], report[1], report[2], report[3], report[4], report[5], report[6]);
            if (sample == TOUCH_PRESS)
                printf("FT8719: x=%d y=%d\n", x, y);
            else
                printf("FT8719: %s\n", sample == TOUCH_RELEASE ? "release" : "invalid");
            old = sample;
            old_x = x;
            old_y = y;
        }
        schedule();
        mdelay(50);
    }
    mdelay(1000);
    return CMD_RET_SUCCESS;
}

U_BOOT_CMD(lvgl_touch_test, 1, 0, do_lvgl_touch_test,
           "Test FT8719 coordinates for ten seconds", "");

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
