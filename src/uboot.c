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
#include <asm/global_data.h>
#include <version.h>
DECLARE_GLOBAL_DATA_PTR;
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
    int pct=-1,usb=-1,phase=-1;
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
        if(usb>=0 && (usb&BIT(4))){
            int a=pmic_reg_read(pmic,0x1006),b=pmic_reg_read(pmic,0x1007);
            if(a>=0 && b>=0 && !(b&0x70))phase=a&7;
        }
    }
    if(pct>=0)
        snprintf(text,len,"%d%% %s",pct,phase>=0&&phase<=4?"CHG":phase==5?"FULL":usb>=0&&(usb&BIT(4))?"USB":"");
    else
        snprintf(text,len,"Battery -- %s",phase>=0&&phase<=4?"CHG":phase==5?"FULL":usb>=0&&(usb&BIT(4))?"USB":"");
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
int lvgl_serial_active(void)
{
    return shell_active && shell_screen.mode==SHELL_SERIAL;
}

static struct udevice *shell_video, *shell_chip;
static struct video_priv *shell_fb;
static struct stdio_dev *shell_stdio;
static int shell_pending_pos, shell_pending_len;
static char shell_pending[4];
static int shell_full_dirty, shell_rendering, shell_leave;
static ulong shell_confirm_at;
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
    if (ret && shell_screen.mode!=SHELL_FASTBOOT && shell_screen.mode!=SHELL_UMS) {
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
            /* Don't abort a USB host transfer just because touch failed.
             * Physical/serial input and native gadget cleanup remain available. */
            if(shell_screen.mode!=SHELL_FASTBOOT && shell_screen.mode!=SHELL_UMS)
                shell_request_leave();
        } else {
            int code=shell_touch(&shell_screen,sample,
                x*shell_fb->xsize/1080,y*shell_fb->ysize/2246);
            if (code == SK_BACK) {
                if(shell_back_action(&shell_screen))
                    shell_request_leave();
                else {
                    shell_confirm_at=get_timer(0);
                    shell_full_dirty=1;
                }
            } else if (code && shell_has_keyboard(&shell_screen)) {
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
    if(shell_screen.confirm_exit && get_timer(shell_confirm_at)>=8000) {
        shell_screen.confirm_exit=0;
        shell_full_dirty=1;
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
        if (shell_screen.mode==SHELL_SERIAL && shell_list_append(next[f],"usbacm"))
            return -ENOSPC;
    }
    for (int f=0;f<MAX_FILES;f++){
        /* iomux_doenv may update the list even on partial success. */
        shell_attached[f]=1;
        if (iomux_doenv(f,next[f])) return -EIO;
        if (iomux_match_device(console_devices[f],cd_count[f],shell_stdio)<0)
            return -EIO;
        if (shell_screen.mode==SHELL_SERIAL) {
            struct stdio_dev *acm=stdio_get_by_name("usbacm");
            if(!acm || iomux_match_device(console_devices[f],cd_count[f],acm)<0)
                return -EIO;
        }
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
/* Native efifetch-inspired text summary: no logo or EFI app needed. */
static int do_lvgl_fetch(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    char out[512],battery[48];
    struct udevice *video;
    struct video_priv *fb;
    int w=0,h=0;
    const char *touch="Not checked";
    if(shell_active) {
        w=shell_fb->xsize;h=shell_fb->ysize;
        touch=shell_chip?"FT8719 active":"Unavailable";
        snprintf(battery,sizeof(battery),"%s",shell_screen.battery);
    } else {
        if(!get_framebuffer(&video,&fb)) {w=fb->xsize;h=fb->ysize;}
        battery_read(battery,sizeof(battery));
    }
    shell_fetch_format(out,sizeof(out),U_BOOT_VERSION,
                       (unsigned)(gd->ram_size >> 20),w,h,touch,battery);
    puts(out);
    return CMD_RET_SUCCESS;
}
U_BOOT_CMD(fetch,1,1,do_lvgl_fetch,"Show board and firmware summary","");

/* All blocking USB operations keep native commands and cleanup paths.
 * The touchscreen endpoint only supplies a confirmed Ctrl-C/keypress. */
static int shell_session(enum shell_mode mode,const char *title,const char *command)
{
    char hint[64];
    char line[CONFIG_SYS_CBSIZE+1];
    int ret=CMD_RET_SUCCESS, prev_ctrlc;
    if (shell_active) return CMD_RET_FAILURE;
    if (get_framebuffer(&shell_video,&shell_fb)) goto text_fallback;
    if (env_get("bootmenu_ui") && !strcmp(env_get("bootmenu_ui"),"text"))
        goto text_fallback;
    shell_chip=ft8719_open(hint,sizeof(hint));
    if (!shell_chip && (mode==SHELL_NORMAL || mode==SHELL_SERIAL))
        goto text_fallback;
    if (!shell_stdio) {
        struct stdio_dev d={0};
        strcpy(d.name,SHELL_DEV);
        d.flags=DEV_FLAGS_INPUT|DEV_FLAGS_OUTPUT;
        d.tstc=shell_stdio_tstc;d.getc=shell_stdio_getc;
        d.putc=shell_stdio_putc;d.puts=shell_stdio_puts;
        if (stdio_register_dev(&d,&shell_stdio)) goto text_fallback;
    }
    shell_init_mode(&shell_screen,shell_fb->xsize,shell_fb->ysize,mode,title);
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
    prev_ctrlc=disable_ctrlc(0);
    clear_ctrlc();
    if(mode==SHELL_NORMAL || mode==SHELL_SERIAL)
        do_lvgl_fetch(NULL,0,0,NULL);
    else printf("%s\n",title);
    shell_refresh(1);
    if(command) {
        ret=run_command(command,0);
        /* USB modes return once the native gadget command has cleaned up.
         * Diagnostics keep the log on screen until a key or Back. */
        if(mode==SHELL_INFO && !shell_leave) {
            printf("\n%s\n",ret?"Command failed.":"Done.");
            shell_refresh(1);
            while(!shell_leave) {
                if(tstc()) { getchar(); break; }
                schedule();
                mdelay(10);
            }
        }
    } else while (!shell_leave) {
        line[0]=0;
        int n=cli_readline_into_buffer("=> ",line,0);
        if (shell_leave || n==-2) break;
        if (n<0) {puts("^C\n");continue;}
        if (!n) continue;
        if (!strcmp(line,"exit")) break;
        run_command(line,0);
        shell_full_dirty=1;
        shell_screen.scroll=0;
        for (int f=0;f<MAX_FILES;f++)
            if (iomux_match_device(console_devices[f],cd_count[f],shell_stdio)<0)
                shell_leave=1;
        shell_refresh(1);
    }
    shell_active=0;
    shell_pending_pos=shell_pending_len=0;
    shell_detach_console();
    clear_ctrlc();
    disable_ctrlc(prev_ctrlc);
    bootretry_init_cmd_timeout();
    bootretry_reset_cmd_timeout();
    video_clear(shell_video);
    shell_back_pending=1;
    return ret;
text_fallback:
    puts("LVGL session unavailable; using native console\n");
    if(command) {
        prev_ctrlc=disable_ctrlc(0);
        ret=run_command(command,0);
        clear_ctrlc();
        disable_ctrlc(prev_ctrlc);
        if(mode==SHELL_INFO)run_command("pause",0);
        shell_back_pending=1;
        return ret;
    }
    /* Leave the ordinary shell fallback unchanged, but don't strand the
     * user in an untracked USB serial gadget if LVGL attach failed. */
    if(mode==SHELL_SERIAL) {
        puts("Graphical serial console unavailable. Use run serial_gadget for native USB console.\n");
        shell_back_pending=1;
        return CMD_RET_FAILURE;
    }
    env_set("bootretry","-1");
    bootretry_dont_retry();
    return CMD_RET_SUCCESS;
}

static int do_lvgl_shell(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    return shell_session(SHELL_NORMAL,"U-Boot Shell",NULL);
}
U_BOOT_CMD(lvgl_shell,1,0,do_lvgl_shell,"Open U-Boot touch terminal","");

static int do_lvgl_mode(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    static const struct {
        const char *name,*title,*command;
        enum shell_mode mode;
    } modes[]={
        {"serial","Serial console",NULL,SHELL_SERIAL},
        {"fastboot","Fastboot","run fastboot",SHELL_FASTBOOT},
        {"ums","USB storage","ums 0 scsi 0",SHELL_UMS},
        {"clocks","Clocks","clk dump",SHELL_INFO},
        {"env","Environment","printenv",SHELL_INFO},
        {"board","Board info","bdinfo",SHELL_INFO},
        {"args","Boot args","fdt addr $fdt_addr_r; fdt print /chosen bootargs",SHELL_INFO},
        {"touch","Touch test","lvgl_touch_test",SHELL_INFO},
    };
    if(argc!=2)return CMD_RET_USAGE;
    if(!strcmp(argv[1],"display")) {
        int ret=run_command("lvgl_demo",0);
        shell_back_pending=1;
        return ret;
    }
    for(unsigned i=0;i<sizeof(modes)/sizeof(modes[0]);i++)
        if(!strcmp(argv[1],modes[i].name))
            return shell_session(modes[i].mode,modes[i].title,modes[i].command);
    return CMD_RET_USAGE;
}
U_BOOT_CMD(lvgl_mode,2,0,do_lvgl_mode,"Open a managed boot-manager mode",
           "serial|fastboot|ums|clocks|env|board|args|touch|display");
