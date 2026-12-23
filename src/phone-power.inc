// SPDX-License-Identifier: GPL-2.0+
/* Included after FT8719 init in lvgl-demo.c, shares its tested framebuffer. */
#include <rtc.h>
#include <efi_loader.h>
#include <efi_variable.h>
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
        int byte=pmic_reg_read(pmic,0x6048+i);
        if(byte<0)return byte;
        v|=(u32)byte<<(i*8);
    }
    *value=v;
    return 0;
}
static int phone_rtc_raw(u32 *raw)
{
    struct udevice *pmic=phone_pmic(0);
    if(!pmic)return -ENODEV;
    /* Retry coherent samples when the four byte reads cross a rollover. */
    for(int i=0;i<3;i++){
        u32 a,b;
        int ret=phone_rtc_sample(pmic,&a);
        if(ret)return ret;
        ret=phone_rtc_sample(pmic,&b);
        if(ret)return ret;
        if(a==b || b==a+1U){*raw=b;return 0;}
    }
    return -EAGAIN;
}
static bool phone_rtc_plausible(u32 secs)
{
    return secs>=1577836800U && secs<=4102444799U;
}
static int phone_rtc_efi_offset(u32 *offset,bool init)
{
    static bool tried_init;
    static const efi_guid_t guid =
        EFI_GUID(0x882f8c2b,0x9646,0x435f,0x8d,0xe5,0xf2,0x08,0xff,0x80,0xc1,0xbd);
    u8 info[12];
    efi_uintn_t size=sizeof(info);
    /* The variable store must be initialized before calling its read API.
     * Never reset/reinitialize an existing EFI variable store. */
    if(efi_obj_list_initialized!=EFI_SUCCESS){
        if(!init || tried_init)return -ENOENT;
        tried_init=true;
        if(efi_init_obj_list()!=EFI_SUCCESS)return -ENOENT;
    }
    if(efi_get_variable_int(u"RTCInfo",&guid,NULL,&size,info,NULL)!=EFI_SUCCESS ||
       size!=sizeof(info))return -ENOENT;
    /* Linux rtc-pm8xxx uses a 12-byte structure with a little-endian
     * GPS offset. Its unsigned 32-bit addition is intentional. */
    *offset=((u32)info[0]|((u32)info[1]<<8)|((u32)info[2]<<16)|((u32)info[3]<<24))
        +315964800U;
    return 0;
}
static int phone_rtc_resolve(u32 raw,u32 *secs,const char **source)
{
    const char *override=env_get("lvgl_rtc_offset");
    u32 offset;
    if(override && *override){
        char *end;
        ulong n=simple_strtoul(override,&end,10);
        if(end!=override && !*end && n<=0xffffffffUL &&
           phone_rtc_plausible(raw+(u32)n)){
            *secs=raw+(u32)n;*source="manual offset";return 0;
        }
    }
    /* Only trigger EFI setup when the raw counter is not a plausible
     * Unix date; otherwise use an already-initialized store if available. */
    if(!phone_rtc_efi_offset(&offset,!phone_rtc_plausible(raw)) &&
       phone_rtc_plausible(raw+offset)){
        *secs=raw+offset;*source="RTCInfo";return 0;
    }
    if(phone_rtc_plausible(raw)){*secs=raw;*source="raw RTC";return 0;}
    return -ENODATA;
}
static bool phone_clock_ist(void)
{
    const char *tz=env_get("lvgl_timezone");
    return !tz || strcmp(tz,"UTC");
}
static void phone_clock(char *buf,size_t len,bool date)
{
    u32 raw,secs;
    const char *source;
    struct rtc_time tm;
    if(phone_rtc_raw(&raw) || phone_rtc_resolve(raw,&secs,&source)){
        snprintf(buf,len,"RTC --");return;
    }
    bool ist=phone_clock_ist();
    bool raw_source=!strcmp(source,"raw RTC");
    rtc_to_tm(phone_local_epoch(secs,ist),&tm);
    const char *zone=ist?(raw_source?"IST*":"IST"):(raw_source?"UTC*":"UTC");
    if(date)snprintf(buf,len,"%04d-%02d-%02d %02d:%02d %s",tm.tm_year,tm.tm_mon,tm.tm_mday,tm.tm_hour,tm.tm_min,zone);
    else snprintf(buf,len,"%02d:%02d %s",tm.tm_hour,tm.tm_min,zone);
}
static int do_phone_rtc(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    u32 raw,secs;
    const char *source;
    int ret=phone_rtc_raw(&raw);
    if(ret){printf("RTC: PM8998 read failed (%d)\n",ret);return CMD_RET_FAILURE;}
    printf("RTC raw seconds: %u\n",raw);
    ret=phone_rtc_resolve(raw,&secs,&source);
    if(ret){puts("RTC: no plausible date; RTCInfo absent/invalid or counter unset\n");return CMD_RET_FAILURE;}
    char time[48];
    struct rtc_time tm;
    rtc_to_tm(secs,&tm);
    snprintf(time,sizeof(time),"%04d-%02d-%02d %02d:%02d:%02d",tm.tm_year,tm.tm_mon,tm.tm_mday,tm.tm_hour,tm.tm_min,tm.tm_sec);
    printf("RTC: %s UTC (%s; Unix %u)\n",time,source,secs);
    phone_clock(time,sizeof(time),true);
    printf("Display time: %s\n",time);
    return 0;
}
U_BOOT_CMD(lvgl_rtc,1,0,do_phone_rtc,"Show raw PM8998 RTC, resolved UTC and local display time","");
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
    if(!phone_enabled("lvgl_splash"))return;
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
