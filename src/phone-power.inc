// SPDX-License-Identifier: GPL-2.0+
/* Included after FT8719 init in lvgl-demo.c, shares its tested framebuffer. */
#include <rtc.h>
#include <vsprintf.h>
#include <button.h>
#include "lvgl-power-state.h"

static struct udevice *phone_pmic(int sid)
{
    struct udevice *dev;
    char path[64];
    snprintf(path,sizeof(path),"/soc@0/spmi@c440000/pmic@%d",sid);
    ofnode node=ofnode_path(path);
    if (!ofnode_valid(node) || uclass_get_device_by_ofnode(UCLASS_PMIC,node,&dev))
        return NULL;
    return dev;
}
static bool phone_enabled(const char *name)
{
    const char *v=env_get(name);
    return v && !strcmp(v,"yes");
}
static int phone_usb_present(void)
{
    struct udevice *pmic=phone_pmic(2);
    int v=pmic?pmic_reg_read(pmic,0x1310):-ENODEV;
    return v<0?v:!!(v&BIT(4));
}
static int phone_soc(void)
{
    struct udevice *pmic=phone_pmic(2);
    if(!pmic)return -1;
    int a=pmic_reg_read(pmic,0x4009),b=pmic_reg_read(pmic,0x400a);
    return battery_percent(a,b);
}
static int phone_rtc_sample(struct udevice *pmic,u32 *value)
{
    u32 v=0;
    for(int i=0;i<4;i++){
        int b=pmic_reg_read(pmic,0x6048+i);
        if(b<0)return b;
        v|=(u32)b<<(i*8);
    }
    *value=v;
    return 0;
}
static void phone_clock(char *buf,size_t len,bool date)
{
    struct udevice *pmic=phone_pmic(0);
    u32 a,b;
    struct rtc_time tm;
    /* Raw PM8941-compatible seconds; no RTC/offset writes. Reject unset clock. */
    if(!pmic || phone_rtc_sample(pmic,&a) || phone_rtc_sample(pmic,&b) ||
       (a!=b && b!=a+1) || b<1577836800U || b>4102444799U){
        snprintf(buf,len,"RTC --");return;
    }
    rtc_to_tm(b,&tm);
    if(date)snprintf(buf,len,"%04d-%02d-%02d %02d:%02d UTC*",tm.tm_year,tm.tm_mon,tm.tm_mday,tm.tm_hour,tm.tm_min);
    else snprintf(buf,len,"%02d:%02d UTC*",tm.tm_hour,tm.tm_min);
}
static void phone_status(char *buf,size_t len)
{
    char battery[24],clock[24];
    battery_read(battery,sizeof(battery));
    phone_clock(clock,sizeof(clock),false);
    snprintf(buf,len,"%s %s",battery,clock);
}
static void phone_blank(struct udevice *dev,struct video_priv *priv)
{
    memset(priv->fb,0,priv->line_length*priv->ysize);
    video_damage(dev,0,0,priv->xsize,priv->ysize);
    video_sync(dev,true);
}
/* Hardware WLED on/off is opt-in until verified. Only the already-enabled
 * module bit is modified; never touch current, voltage, charger or LAB rails. */
static int phone_wled_off(void)
{
    if(!phone_enabled("lvgl_wled"))return 0;
    struct udevice *p=phone_pmic(3);
    int v=p?pmic_reg_read(p,0xd846):-ENODEV;
    if(v<0 || !(v&BIT(7)))return 0;
    if(pmic_reg_write(p,0xd846,v&~BIT(7))) {
        /* A timed-out write may still take effect; attempt restore on wake. */
        return 1;
    }
    return 1;
}
static void phone_wled_restore(int changed)
{
    if(!changed)return;
    struct udevice *p=phone_pmic(3);
    int v=p?pmic_reg_read(p,0xd846):-ENODEV;
    if(v>=0 && !(v&BIT(7))) {
        if(pmic_reg_write(p,0xd846,v|BIT(7)))
            puts("WLED restore failed; reboot using hardware power key\n");
    }
}
static void phone_wait_wake(struct udevice *dev,struct video_priv *priv,struct udevice *touch)
{
    struct phone_wake state={0};
    int usb=phone_usb_present();
    ulong last_usb=get_timer(0);
    phone_blank(dev,priv);
    int changed=phone_wled_off();
    for(;;){
        schedule();
        if(tstc()){getchar();break;}
        if(touch){
            int x,y,s=ft8719_read(touch,&x,&y);
            if(phone_wake_touch(&state,s,get_timer(0)))break;
        }
        if(get_timer(last_usb)>=500){
            int now=phone_usb_present();
            last_usb=get_timer(0);
            if(now>=0 && usb>=0 && now!=usb)break;
        }
        mdelay(30);
    }
    phone_wled_restore(changed);
}
static void phone_splash(struct udevice *dev,struct video_priv *priv)
{
    static bool shown;
    if(shown)return;
    shown=true;
    if(env_get("lvgl_splash") && !strcmp(env_get("lvgl_splash"),"off"))return;
    for(int n=35;n<=100;n+=65){
        if(phone_power_render(priv->xsize,priv->ysize,"Poco F1","U-Boot","Starting boot manager",n,fb_pixel,priv))break;
        sync_framebuffer(dev);
        mdelay(180);
    }
}
static int do_phone_sleep(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    struct udevice *dev,*touch;
    struct video_priv *priv;
    char hint[64];
    if(get_framebuffer(&dev,&priv))return CMD_RET_FAILURE;
    touch=ft8719_open(hint,sizeof(hint));
    phone_wait_wake(dev,priv,touch);
    shell_back_pending=1;
    return 0;
}
U_BOOT_CMD(lvgl_sleep,1,0,do_phone_sleep,"Blank screen; key or double tap wakes","");
static int do_phone_brightness(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    /* Software brightness, not WLED current/voltage programming. */
    unsigned int n=phone_dim;
    if(argc==2)n=simple_strtoul(argv[1],NULL,10);
    else n=n==100?25:n+25;
    if(n<25 || n>100)return CMD_RET_USAGE;
    phone_dim=n;
    printf("Software brightness: %u%%\n",n);
    shell_back_pending=1;
    return 0;
}
U_BOOT_CMD(lvgl_brightness,2,0,do_phone_brightness,"Software display brightness","[25..100]");
static int do_phone_charge(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    struct udevice *dev,*touch;
    struct video_priv *priv;
    char hint[64],value[24],clock[40],detail[96];
    int initial=phone_usb_present(),old_soc=-2,old_usb=-2;
    struct udevice *power=NULL;
    bool power_armed=false, power_down=false;
    ulong power_start=0;
    ulong last=get_timer(0),idle=last;
    bool automatic=argc==2&&!strcmp(argv[1],"auto");
    if(automatic && (!phone_enabled("lvgl_charge_auto") || initial!=1))return 0;
    if(get_framebuffer(&dev,&priv))return CMD_RET_FAILURE;
    touch=ft8719_open(hint,sizeof(hint));
    bool redraw=true;
    button_get_by_label("Power Button",&power);
    for(;;){
        schedule();
        if(tstc()){
            int ch=getchar();
            if(ch==3 || ch==27 || (!power&&(ch==13 || ch==10)))break;
            idle=get_timer(0); /* volume keys keep monitor active */
        }
        if(power){
            int state=button_get_state(power);
            if(state==BUTTON_OFF){
                if(power_down && get_timer(power_start)>=1200)break;
                power_armed=true;power_down=false;
            }else if(state==BUTTON_ON && power_armed && !power_down){
                power_start=get_timer(0);power_down=true;idle=power_start;
            }
            if(power_down)idle=get_timer(0);
        }
        if(touch){
            int x,y;
            if(ft8719_read(touch,&x,&y)==TOUCH_PRESS)idle=get_timer(0);
        }
        if(redraw || get_timer(last)>=2000){
            int soc=phone_soc(),usb=phone_usb_present();
            phone_clock(clock,sizeof(clock),true);
            if(initial==1 && old_usb==0 && usb==0 && phone_enabled("lvgl_charge_poweroff")){
                run_command("poweroff",0);
                break; /* never loop on a failed poweroff */
            }
            old_usb=usb;old_soc=soc;
            if(soc>=0)snprintf(value,sizeof(value),"%d%%",soc);
            else snprintf(value,sizeof(value),"--%%");
            snprintf(detail,sizeof(detail),"%s | %s",usb==1?"USB present":usb==0?"USB disconnected":"USB unknown",clock);
            if(phone_power_render(priv->xsize,priv->ysize,"Charging monitor",value,detail,old_soc,fb_pixel,priv) || sync_framebuffer(dev))break;
            last=get_timer(0);redraw=false;
        }
        if(get_timer(idle)>=30000){
            phone_wait_wake(dev,priv,touch);
            idle=get_timer(0);redraw=true;
        }
        mdelay(30);
    }
    if(!automatic)shell_back_pending=1;
    return 0;
}
U_BOOT_CMD(lvgl_charge,2,0,do_phone_charge,"Read-only charging monitor (hold power then release to return)","[auto]");
static int do_phone_usbboot(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    /* Only the separate immutable host-mode DT build can enumerate host. */
    ofnode node=ofnode_path("/soc@0/usb@a6f8800/usb@a600000");
    const char *mode=ofnode_valid(node)?ofnode_read_string(node,"dr_mode"):NULL;
    shell_back_pending=1;
    if(!mode || strcmp(mode,"host")){
        puts("USB host needs the separate host-mode image and compatible externally powered OTG hub.\n");
        return CMD_RET_FAILURE;
    }
    int ret=run_command("usb start",0);
    if(!ret)ret=run_command("bootflow scan -lb usb",0);
    run_command("usb stop",0);
    shell_back_pending=1;
    return ret?CMD_RET_FAILURE:0;
}
U_BOOT_CMD(lvgl_usbboot,1,0,do_phone_usbboot,"Boot USB storage in host-mode test image","");
