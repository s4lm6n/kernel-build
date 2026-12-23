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
#include <power/pmic.h>
#include <dm/ofnode.h>
#include <asm/gpio.h>
#include <dm/pinctrl.h>
#include <time.h>
#include <u-boot/schedule.h>
#include <linux/errno.h>
#include <linux/string.h>
#include "lvgl-touch.h"
#include "lvgl-demo.h"
#include "lvgl-uboot-menu.h"

static int shell_active, shell_back_pending;
static int damage_x0=4096,damage_y0=4096,damage_x1,damage_y1;

static void battery_read(char *text,size_t len)
{
    /* Xiaomi Beryllium: PMI8998 USID2. Only read the fuel-gauge MSOC shadow
     * registers and USB presence interrupt state. Never write PMIC registers.
     * Charging regulation remains entirely with existing firmware/hardware. */
    struct udevice *pmic;
    ofnode node=ofnode_path("/soc@0/spmi@c440000/pmic@2");
    int pct=-1,usb=-1;
    const char *off=env_get("lvgl_battery");
    if(off&&!strcmp(off,"off")) { text[0]=0; return; }
    if(ofnode_valid(node) && !uclass_get_device_by_ofnode(UCLASS_PMIC,node,&pmic)) {
        for(int i=0;i<3;i++) {
            int a=pmic_reg_read(pmic,0x4009);
            int b=pmic_reg_read(pmic,0x400a);
            pct=battery_percent(a,b);
            if(pct>=0 || a<0 || b<0)break;
        }
        usb=pmic_reg_read(pmic,0x1310);
    }
    if(pct>=0)
        snprintf(text,len,"%d%% %s",pct,usb>=0&&(usb&BIT(4))?"USB":"");
    else
        snprintf(text,len,"Battery -- %s",usb>=0&&(usb&BIT(4))?"USB":"");
}

static void fb_pixel(void *ctx, int x, int y, unsigned int rgb)
{
    struct video_priv *priv = ctx;
    if(x<damage_x0)damage_x0=x;
    if(y<damage_y0)damage_y0=y;
    if(x+1>damage_x1)damage_x1=x+1;
    if(y+1>damage_y1)damage_y1=y+1;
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
    if(damage_x1<=damage_x0 || damage_y1<=damage_y0)return 0;
    video_damage(dev,damage_x0,damage_y0,damage_x1-damage_x0,damage_y1-damage_y0);
    damage_x0=damage_y0=4096;damage_x1=damage_y1=0;
    return video_sync(dev, true);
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
    char touch_hint[64], battery[48];
    ulong last_battery=get_timer(0);

    if (shell_active || get_framebuffer(&dev, &priv))
        return -1;
    touch = ft8719_open(touch_hint, sizeof(touch_hint));
    battery_read(battery,sizeof(battery));
    cli_ch_init(&cch);
    for (;;) {
        if (boot_menu_live(priv->xsize, priv->ysize, titles, count,
                             selected, touch_hint, battery, fb_pixel, priv) ||
            sync_framebuffer(dev))
            break;
        for (;;) {
            enum bootmenu_key key;
            int next;
            schedule();
            int ch=cli_ch_process(&cch,0);
            if(!ch)ch=cli_ch_process(&cch,tstc()?getchar():-ETIMEDOUT);
            key=bootmenu_conv_key(ch);
            if(key==BKEY_NONE && get_timer(last_battery)>=5000) {
                char next_battery[48];
                last_battery=get_timer(0);
                battery_read(next_battery,sizeof(next_battery));
                if(strcmp(battery,next_battery)) {
                    strcpy(battery,next_battery);
                    break;
                }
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
    boot_menu_end();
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
    ret = sync_framebuffer(dev);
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

/* Real U-Boot stdio endpoint. The existing native CLI reads the queued
 * keyboard bytes; output goes to the graphical terminal and existing serial
 * channels. No command is executed merely by touching a character key. */
#include <stdio_dev.h>
#include <iomux.h>
#include <bootretry.h>
#include "lvgl-shell.h"

#define SHELL_DEV "lvgl-shell"
#define CONSOLE_LIST_SIZE 256
static struct shell_state shell_screen;
static struct udevice *shell_video, *shell_chip;
static struct video_priv *shell_fb;
static struct stdio_dev *shell_stdio;
static int shell_pending_pos, shell_pending_len;
static char shell_pending[4];
static int shell_full_dirty, shell_rendering, shell_leave;
static ulong shell_last_poll, shell_last_draw, shell_last_battery;
static char shell_old_console[MAX_FILES][CONSOLE_LIST_SIZE];
static int shell_attached[MAX_FILES];

static void shell_refresh(int force)
{
    if (!shell_active || shell_rendering ||
        (!shell_full_dirty && !shell_screen.dirty))
        return;
    if (!force && get_timer(shell_last_draw) < 33)
        return;
    shell_rendering = 1;
    int ret = 0;
    if (shell_full_dirty)
        ret = shell_render(&shell_screen, fb_pixel, shell_fb);
    else
        shell_render_text(&shell_screen, fb_pixel, shell_fb);
    if (!ret)
        ret = sync_framebuffer(shell_video);
    shell_full_dirty = 0;
    shell_last_draw = get_timer(0);
    shell_rendering = 0;
    if (ret) {
        shell_leave = 1;
        shell_pending[0] = 3;
        shell_pending_len = 1;
        shell_pending_pos = 0;
    }
}

static void shell_stdio_putc(struct stdio_dev *dev, const char c)
{
    if (!shell_active || shell_rendering) return;
    shell_feed(&shell_screen, c);
    if (c == '\n') shell_refresh(0);
}
static void shell_stdio_puts(struct stdio_dev *dev, const char *s)
{
    if (!shell_active || shell_rendering) return;
    while (*s) shell_feed(&shell_screen, *s++);
    shell_refresh(0);
}
static void shell_request_leave(void)
{
    shell_leave = 1;
    shell_pending[0] = 3; /* cancel the native line or interrupt active command */
    shell_pending_pos = 0;
    shell_pending_len = 1;
}
static int shell_stdio_tstc(struct stdio_dev *dev)
{
    if (!shell_active) return 0;
    if (shell_pending_pos < shell_pending_len) return 1;
    if (shell_chip && !shell_leave && get_timer(shell_last_poll) >= 30) {
        int x=0,y=0;
        shell_last_poll = get_timer(0);
        int sample=ft8719_read(shell_chip,&x,&y);
        if (sample < TOUCH_INVALID) {
            shell_chip = NULL;
            shell_request_leave(); /* don't trap the user if touch fails */
        } else {
            int code=shell_touch(&shell_screen,sample,
                x*shell_fb->xsize/1080,y*shell_fb->ysize/2246);
            if (code == SK_BACK)
                shell_request_leave();
            else if (code) {
                int modifiers=shell_screen.ctrl | (shell_screen.alt<<1) |
                     (shell_screen.shift<<2) | (shell_screen.symbols<<3);
                shell_pending_len=shell_key_bytes(&shell_screen,code,shell_pending);
                shell_pending_pos=0;
                int next=shell_screen.ctrl | (shell_screen.alt<<1) |
                     (shell_screen.shift<<2) | (shell_screen.symbols<<3);
                if (modifiers != next) shell_full_dirty=1;
            }
        }
    }
    if(get_timer(shell_last_battery)>=5000) {
        char status[48];
        shell_last_battery=get_timer(0);
        battery_read(status,sizeof(status));
        if(strcmp(status,shell_screen.battery)) {
            strcpy(shell_screen.battery,status);
            shell_full_dirty=1;
        }
    }
    shell_refresh(0);
    return shell_pending_pos < shell_pending_len;
}
static int shell_stdio_getc(struct stdio_dev *dev)
{
    return shell_pending_pos < shell_pending_len ?
        (unsigned char)shell_pending[shell_pending_pos++] : 0;
}
static int shell_list_append(char *buf, const char *name)
{
    size_t len = strlen(buf), n = strlen(name);
    if (len+n+2 > CONSOLE_LIST_SIZE) return -ENOSPC;
    if (len) strcat(buf,",");
    strcat(buf,name);
    return 0;
}
/* Capture the actual mux lists instead of modifying the environment. Keep
 * hardware/USB inputs and serial output; replace only vidconsole on screen. */
static int shell_attach_console(void)
{
    char next[MAX_FILES][CONSOLE_LIST_SIZE] = {{0}};
    memset(shell_old_console,0,sizeof(shell_old_console));
    memset(shell_attached,0,sizeof(shell_attached));
    for (int f=0;f<MAX_FILES;f++){
        struct stdio_dev *dev;
        int i;
        if (shell_list_append(next[f],SHELL_DEV)) return -ENOSPC;
        for_each_console_dev(i,f,dev) {
            if (shell_list_append(shell_old_console[f],dev->name)) return -ENOSPC;
            if (f!=stdin && !strncmp(dev->name,"vidconsole",10)) continue;
            if (!strcmp(dev->name,SHELL_DEV)) continue;
            if (shell_list_append(next[f],dev->name)) return -ENOSPC;
        }
        if (!shell_old_console[f][0]) return -ENODEV;
    }
    for (int f=0;f<MAX_FILES;f++){
        /* iomux_doenv may update the list even on partial success. */
        shell_attached[f]=1;
        if (iomux_doenv(f,next[f])) return -EIO;
        if (iomux_match_device(console_devices[f],cd_count[f],shell_stdio)<0)
            return -EIO;
    }
    return 0;
}
static void shell_detach_console(void)
{
    for (int f=0;f<MAX_FILES;f++)
        if (shell_attached[f]) {
            /* Original console list is known to work; use serial if it
             * cannot be restored after an explicit console-changing command. */
            if (iomux_doenv(f,shell_old_console[f]))
                iomux_doenv(f,f==stdin?"serial,button-kbd":"serial,vidconsole");
            shell_attached[f]=0;
        }
}
int lvgl_shell_take_back(void)
{
    int ret=shell_back_pending;
    shell_back_pending=0;
    return ret;
}
static int do_lvgl_shell(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    char hint[64];
    char line[CONFIG_SYS_CBSIZE+1];
    if (shell_active) return CMD_RET_FAILURE;
    if (get_framebuffer(&shell_video,&shell_fb)) goto text_fallback;
    if (env_get("bootmenu_ui") && !strcmp(env_get("bootmenu_ui"),"text"))
        goto text_fallback;
    shell_chip=ft8719_open(hint,sizeof(hint));
    if (!shell_chip) goto text_fallback;
    if (!shell_stdio) {
        struct stdio_dev d={0};
        strcpy(d.name,SHELL_DEV);
        d.flags=DEV_FLAGS_INPUT|DEV_FLAGS_OUTPUT;
        d.tstc=shell_stdio_tstc;d.getc=shell_stdio_getc;
        d.putc=shell_stdio_putc;d.puts=shell_stdio_puts;
        if (stdio_register_dev(&d,&shell_stdio)) goto text_fallback;
    }
    shell_init(&shell_screen,shell_fb->xsize,shell_fb->ysize);
    battery_read(shell_screen.battery,sizeof(shell_screen.battery));
    shell_last_battery=get_timer(0);
    shell_pending_pos=shell_pending_len=0;
    shell_leave=shell_rendering=0;
    shell_full_dirty=1;
    shell_last_poll=shell_last_draw=0;
    shell_active=1;
    if (shell_attach_console()) {
        shell_active=0;
        shell_detach_console();
        goto text_fallback;
    }
    bootretry_dont_retry();
    puts("U-Boot Shell\n");
    shell_refresh(1);
    while (!shell_leave) {
        line[0]=0;
        int n=cli_readline_into_buffer("=> ",line,0);
        if (shell_leave || n==-2) break;
        if (n<0) {puts("^C\n");continue;}
        if (!n) continue; /* do not implicitly rerun destructive commands */
        if (!strcmp(line,"exit")) break;
        /* Uses U-Boot's real command parser, including env/EFI commands.
         * After return redraw in case the command used the framebuffer. */
        run_command(line,0);
        shell_full_dirty=1;
        shell_screen.scroll=0;
        /* If a command explicitly changed console routing, exit rather
         * than leaving an inaccessible touch shell at the next prompt. */
        for (int f=0;f<MAX_FILES;f++)
            if (iomux_match_device(console_devices[f],cd_count[f],shell_stdio)<0)
                shell_leave=1;
        shell_refresh(1);
    }
    shell_active=0;
    shell_pending_pos=shell_pending_len=0;
    shell_detach_console();
    bootretry_init_cmd_timeout();
    bootretry_reset_cmd_timeout();
    video_clear(shell_video);
    shell_back_pending=1;
    return CMD_RET_SUCCESS;
text_fallback:
    puts("LVGL shell unavailable; using native text console\n");
    env_set("bootretry","-1"); /* original Drop to shell behavior */
    bootretry_dont_retry();
    return CMD_RET_SUCCESS;
}
U_BOOT_CMD(lvgl_shell,1,0,do_lvgl_shell,"Open U-Boot touch terminal","");
