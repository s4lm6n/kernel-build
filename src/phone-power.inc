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
/* Dedicated, versioned, boot-service-only EFI variable. Never change RTCInfo.
 * Anchor rejects a reset/backward raw counter; no periodic storage writes. */
static const efi_guid_t phone_rtc_guid =
    EFI_GUID(0x50dd33b6,0xa2bf,0x47a3,0x91,0x2f,0x82,0x40,0x57,0x26,0xa6,0x18);
struct phone_rtc_record { u32 magic,offset,anchor; };
#define PHONE_RTC_MAGIC 0x31544352U
static int phone_rtc_saved(u32 raw,u32 *secs)
{
    struct phone_rtc_record r;
    efi_uintn_t n=sizeof(r);
    if(efi_obj_list_initialized!=EFI_SUCCESS ||
       efi_get_variable_int(u"LvglRtcOffset",&phone_rtc_guid,NULL,&n,&r,NULL)!=EFI_SUCCESS ||
       n!=sizeof(r) || r.magic!=PHONE_RTC_MAGIC ||
       !phone_rtc_valid(raw,r.offset,r.anchor))return -ENOENT;
    *secs=raw+r.offset;
    return 0;
}
static int phone_rtc_parse(const char *v,u32 *offset)
{
    if(!v || !*v)return -EINVAL;
    u64 n=0;
    for(;*v;v++){
        if(*v<'0' || *v>'9')return -EINVAL;
        n=n*10+*v-'0';
        if(n>0xffffffffULL)return -EINVAL;
    }
    *offset=n;
    return 0;
}
static int phone_rtc_save(u32 raw,const char *v)
{
    struct phone_rtc_record r={.magic=PHONE_RTC_MAGIC,.anchor=raw};
    if(phone_rtc_parse(v,&r.offset) || !phone_rtc_valid(raw,r.offset,raw)){
        puts("RTC offset invalid; set lvgl_rtc_offset to the verified decimal UTC offset\n");
        return CMD_RET_FAILURE;
    }
    if(efi_init_obj_list()!=EFI_SUCCESS)return CMD_RET_FAILURE;
    efi_status_t ret=efi_set_variable_int(u"LvglRtcOffset",&phone_rtc_guid,
        EFI_VARIABLE_NON_VOLATILE|EFI_VARIABLE_BOOTSERVICE_ACCESS,sizeof(r),&r,true);
    if(ret!=EFI_SUCCESS || efi_var_to_storage()!=EFI_SUCCESS){
        puts("RTC offset persistence failed; check writable EFI system partition\n");
        return CMD_RET_FAILURE;
    }
    puts("RTC offset saved to EFI variable store; verify after reboot\n");
    return 0;
}
static int phone_rtc_resolve(u32 raw,u32 *secs,const char **source)
{
    const char *override=env_get("lvgl_rtc_offset");
    u32 offset;
    if(!phone_rtc_parse(override,&offset) && phone_rtc_valid(raw,offset,0)){
        *secs=raw+offset;*source="manual offset";return 0;
    }
    /* Only trigger EFI setup when the raw counter is not a plausible
     * Unix date; otherwise use an already-initialized store if available. */
    int rtcinfo=phone_rtc_efi_offset(&offset,!phone_rtc_plausible(raw));
    if(!phone_rtc_saved(raw,secs)){*source="saved offset";return 0;}
    if(!rtcinfo && phone_rtc_plausible(raw+offset)){
        *secs=raw+offset;*source="RTCInfo";return 0;
    }
    if(phone_rtc_plausible(raw)){*secs=raw;*source="raw RTC";return 0;}
    return -ENODATA;
}

static void phone_clock(char *buf,size_t len,bool date)
{
    u32 raw,secs;
    const char *source;
    struct rtc_time tm;
    if(phone_rtc_raw(&raw) || phone_rtc_resolve(raw,&secs,&source)){
        snprintf(buf,len,date?"RTC --":"--:-- IST");return;
    }
    bool raw_source=!strcmp(source,"raw RTC");
    rtc_to_tm(phone_local_epoch(secs,1),&tm);
    const char *zone=raw_source?"IST*":"IST";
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
    if(argc==2 && !strcmp(argv[1],"save"))return phone_rtc_save(raw,env_get("lvgl_rtc_offset"));
    if(argc!=1)return CMD_RET_USAGE;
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
U_BOOT_CMD(lvgl_rtc,2,0,do_phone_rtc,"Show RTC or explicitly persist verified offset","[save]");
static int phone_current(int *ma);
static int phone_charge_phase(int usb);
static void phone_status(char *buf,size_t len)
{
    char clock[24],pct[8],current[16]="-- mA";
    int soc=phone_soc(),ma,usb=phone_usb_present();
    int phase=phone_charge_phase(usb);
    if(soc>=0)snprintf(pct,sizeof(pct),"%d%%",soc);
    else strcpy(pct,"--%");
    if(!phone_current(&ma))snprintf(current,sizeof(current),"%+d mA",ma);
    phone_clock(clock,sizeof(clock),false);
    snprintf(buf,len,"%s%s|%s|%s",pct,phase==3?" CHG":phase==4?" FULL":usb==1?" USB":"",clock,current);
}
static void phone_blank(struct udevice *dev,struct video_priv *priv)
{
    memset(priv->fb,0,priv->line_length*priv->ysize);
    video_damage(dev,0,0,priv->xsize,priv->ysize);
    video_sync(dev,true);
}
/* Hardware WLED on/off defaults on; lvgl_wled=off disables it. Only the already-enabled
 * module bit is modified; never touch current, voltage, charger or LAB rails. */
static int phone_wled_off(void)
{
    const char *mode=env_get("lvgl_wled");
    if(mode && !strcmp(mode,"off"))return 0;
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
    int v;
    for(int i=0;p && i<3;i++){
        v=pmic_reg_read(p,0xd846);
        if(v>=0 && (v&BIT(7)))return;
        if(v>=0)pmic_reg_write(p,0xd846,v|BIT(7));
        mdelay(10);
    }
    if(p && (v=pmic_reg_read(p,0xd846))>=0 && (v&BIT(7)))return;
    puts("WLED restore failed; reboot using hardware power key\n");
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
    if(argc==2){
        char *end;
        ulong n=simple_strtoul(argv[1],&end,10);
        if(*end || n<25 || n>100)return CMD_RET_USAGE;
        phone_dim=n;
        printf("Software brightness: %u%%\n",phone_dim);
        return 0;
    }
    if(shell_active){
        printf("Brightness %u%%. Use lvgl_brightness 25..100\n",phone_dim);
        return 0;
    }
    struct udevice *dev,*touch;
    struct video_priv *priv;
    struct cli_ch_state cch;
    char hint[64],value[16];
    int shown=-1,armed=0,slot=-1;
    ulong start=get_timer(0),idle=start;
    shell_back_pending=1;
    if(get_framebuffer(&dev,&priv))return CMD_RET_FAILURE;
    touch=ft8719_open(hint,sizeof(hint));
    cli_ch_init(&cch);
    for(;;){
        schedule();
        if(shown!=(int)phone_dim){
            snprintf(value,sizeof(value),"%u%%",phone_dim);
            if(phone_panel(priv->xsize,priv->ysize,"Brightness",value,
               "Volume adjusts   |   Power returns",phone_dim,1,fb_pixel,priv) ||
               sync_framebuffer(dev))return CMD_RET_FAILURE;
            shown=phone_dim;
        }
        int ch=cli_ch_process(&cch,0),action=-1;
        if(!ch)ch=cli_ch_process(&cch,tstc()?getchar():-ETIMEDOUT);
        enum bootmenu_key key=bootmenu_conv_key(ch);
        if(touch){
            int x=0,y=0,s=ft8719_read(touch,&x,&y);
            if(s==TOUCH_RELEASE){
                action=slot;slot=-1;armed=1;
            }else if(s==TOUCH_PRESS){
                idle=get_timer(0);
                if(armed){
                    armed=0;
                    for(int i=0;i<3;i++)
                        if(ui_contains(phone_control(priv->xsize,priv->ysize,i),x,y))slot=i;
                }else if(slot>=0 && !ui_contains(phone_control(priv->xsize,priv->ysize,slot),x,y))
                    slot=-1;
            }else{armed=0;slot=-1;}
        }
        if(get_timer(start)>350){
            if(key==BKEY_SELECT || key==BKEY_QUIT || ch==3)break;
            if(key==BKEY_UP || key==BKEY_DOWN)action=key==BKEY_UP;
        }
        if(action==2)break;
        if(action>=0){
            phone_dim=phone_step(phone_dim,action?1:-1);
            idle=get_timer(0);
        }
        if(get_timer(idle)>=10000 && (!env_get("lvgl_sleep") || strcmp(env_get("lvgl_sleep"),"off"))){
            phone_wait_wake(dev,priv,touch);
            shown=-1;armed=0;slot=-1;start=idle=get_timer(0);
        }
        mdelay(25);
    }
    return 0;
}
U_BOOT_CMD(lvgl_brightness,2,0,do_phone_brightness,"Software display brightness","[25..100]");

static int phone_reg(int sid,int addr)
{
    struct udevice *p=phone_pmic(sid);
    return p?pmic_reg_read(p,addr):-ENODEV;
}
/* Only active after leaving the charging screen. Consume its queued
 * console events before preboot hands off to the normal boot menu. */
static struct phone_release_guard charge_release;
static bool charge_handoff;
static bool phone_charge_filter(int pending)
{
    if(!charge_handoff)return false;
    if(phone_release_ready(&charge_release,phone_reg(0,0x810),pending,get_timer(0)))
        charge_handoff=false;
    return true; /* even the sample which completes the guard is discarded */
}
static void phone_charge_drain(void)
{
    charge_release=(struct phone_release_guard){0};
    charge_handoff=true;
    ulong start=get_timer(0);
    while(charge_handoff && get_timer(start)<2000){
        schedule();
        int pending=tstc();
        if(pending)getchar();
        phone_charge_filter(pending);
        mdelay(10);
    }
    /* If a key is still held, the LVGL menu continues guarding console
     * input while keeping touchscreen navigation available. */
}
static int phone_pair(int addr)
{
    int lo=phone_reg(2,addr),hi=phone_reg(2,addr+1);
    return lo<0 || hi<0?-1:lo+(hi<<8);
}
static int phone_current(int *ma)
{
    int major=phone_reg(2,0x103);
    for(int i=0;i<3;i++){
        int v=phone_pair(0x41a2);
        if(v>=0 && v==phone_pair(0x41a8))return phone_current_ma(v,major,ma);
    }
    return -EIO;
}
static int phone_charge_phase(int usb)
{
    return phone_phase(usb,phone_reg(2,0x1006),phone_reg(2,0x1007));
}
/* PMI8998 FG Gen3. Reject torn shadow samples and invalid measurements. */
static int phone_measure(char *out,size_t len,int usb)
{
    int phase=phone_charge_phase(usb);
    int raw=phone_pair(0x4150),mv=-1;
    char temp[20]="-- C",volt[20]="-- mV",current[20]="-- mA";
    int ma;
    if(!phone_current(&ma))snprintf(current,sizeof(current),"%+d mA",ma);
    if(raw>=0 && raw==phone_pair(0x4150)){
        int q=(raw&2047)-1092;
        if(q>=-160 && q<=500){
            int n=q<0?-q:q;
            snprintf(temp,sizeof(temp),"%s%d.%02d C",q<0?"-":"",n/4,n%4*25);
        }
    }
    for(int i=0;i<3;i++){
        int v=phone_pair(0x41a0);
        if(v>=0 && v==phone_pair(0x41a6)){
            mv=phone_mv(v,phone_reg(2,0x103));break;
        }
    }
    if(mv>=0)snprintf(volt,sizeof(volt),"%d mV",mv);
    snprintf(out,len,"%s | %s | %s",volt,temp,current);
    return phase;
}
static const char *const phone_states[]={"Disconnected","Status unknown","Charger fault",
    "Charging","Charge terminated","Not charging"};
/* Some firmware routes USB insertion through PON1. Decode the actual
 * secondary peripheral on PMI8998 rather than relabeling primary bit 5. */
static void phone_secondary_pon(int *reason,int *warm,int *sid_out,int *sub_out)
{
    *reason=*warm=*sid_out=*sub_out=-1;
    for(int sid=2;sid<=3;sid++){
        int type=phone_reg(sid,0x804),sub=phone_reg(sid,0x805);
        if(type!=1 || (sub!=4 && sub!=5 && sub!=1 && sub!=2))continue;
        bool gen2=sub==4 || sub==5;
        int r=phone_reg(sid,gen2?0x8c0:0x808);
        int w=phone_reg(sid,gen2?0x8c2:0x80a);
        if(!gen2){
            int w2=phone_reg(sid,0x80b);
            if(w2<0)w=-1;
            else if(w>=0)w|=w2&0x10;
        }
        if(r<0 || w<0)continue;
        *reason=r;*warm=w;*sid_out=sid;*sub_out=sub;
        if(r==0x10 && w==0)return;
    }
}
static int do_phone_charge(struct cmd_tbl *cmdtp,int flag,int argc,char *const argv[])
{
    struct udevice *dev,*touch;
    struct video_priv *priv;
    char hint[64],value[24],clock[40],detail[180],metrics[80];
    int usb=phone_usb_present(),sub=phone_reg(0,0x805);
    int reason=phone_reg(0,0x8c0),warm=phone_reg(0,0x8c2);
    int second,second_warm,second_sid,second_sub;
    phone_secondary_pon(&second,&second_warm,&second_sid,&second_sub);
    bool automatic=argc==2&&!strcmp(argv[1],"auto");
    const char *mode=env_get("lvgl_charge_auto");
    if(argc==2 && !strcmp(argv[1],"info")){
        int phase=phone_measure(metrics,sizeof(metrics),usb);
        printf("PON subtype=%x reason=%x warm=%x USB=%d\n",sub,reason,warm,usb);
        printf("Secondary SID=%d subtype=%x reason=%x warm=%x\n",second_sid,second_sub,second,second_warm);
        int rt=phone_reg(0,0x810);
        bool matched=phone_cable_boot_secondary(sub,reason,warm,usb,second,second_warm) ||
            phone_beryllium_cable_boot(sub,reason,warm,usb,second_sid,second_sub,second,second_warm);
        printf("Cable signature=%s, Power=%s, auto=%s\n",matched?"match":"no match",
               rt<0?"unknown":rt&1?"pressed":"released",mode?mode:"default");
        printf("%s | %s\n",phone_states[phase],metrics);
        return 0;
    }
    if(argc==2 && !automatic)return CMD_RET_USAGE;
    int rt_initial=phone_reg(0,0x810);
    bool cable=phone_cable_boot_secondary(sub,reason,warm,usb,second,second_warm) ||
        phone_beryllium_cable_boot(sub,reason,warm,usb,second_sid,second_sub,second,second_warm);
    /* Optional device calibration only, never infer USB from PON1 alone by default. */
    if(mode && !strcmp(mode,"pon1") && sub==4 && reason==0x20 && warm==0 &&
       usb==1 && second_warm<=0 && (second<0 || second==0 || second==0x10))cable=true;
    if(automatic && usb==1 && reason==0x20 && !cable)
        puts("LVGL: PON1 ambiguous; use lvgl_charge info to compare cold and warm boots\n");
    if(automatic && (rt_initial<0 || (mode && !strcmp(mode,"off")) ||
       !cable || (rt_initial&1)!=0))return 0;
    if(shell_active)return CMD_RET_USAGE;
    if(!automatic)shell_back_pending=1;
    if(get_framebuffer(&dev,&priv))return CMD_RET_FAILURE;
    touch=ft8719_open(hint,sizeof(hint));
    struct phone_wake wake={0};
    bool blank=false,armed=false,held=false,redraw=true,return_to_menu=false;
    int misses=0,frame=0,wled_changed=0;
    ulong last=get_timer(0),idle=last,pressed=0,poll=last;
    for(;;){
        schedule();
        int ch=tstc()?getchar():0;
        int rt=phone_reg(0,0x810);
        if(ch==3 || (rt<0 && (ch==13 || ch==10))){return_to_menu=true;break;}
        bool activity=ch!=0;
        if(rt>=0 && !(rt&1)){
            if(held && get_timer(pressed)>=1200){return_to_menu=true;break;}
            held=false;armed=true;
        }else if(rt>=0 && armed){
            if(!held)pressed=get_timer(0);
            held=true;activity=true;
        }else if(rt<0){held=false;armed=false;}
        if(touch){
            int x,y,s=ft8719_read(touch,&x,&y);
            if(blank)activity|=phone_wake_touch(&wake,s,get_timer(0));
            else if(s==TOUCH_PRESS)activity=true;
        }
        if(activity){
            idle=get_timer(0);
            if(blank){blank=false;redraw=true;}
        }
        if(get_timer(poll)>=500){
            poll=get_timer(0);
            usb=phone_usb_present();
            if(phone_unplugged(automatic,usb,&misses)){
                if(phone_usb_present()==0){
                    run_command("poweroff",0);
                    break;
                }
                misses=0;
            }
        }
        if(!blank && get_timer(idle)>=10000 && (!env_get("lvgl_sleep") || strcmp(env_get("lvgl_sleep"),"off"))){
            phone_blank(dev,priv);wled_changed=phone_wled_off();blank=true;phone_wake_reset(&wake);
        }
        if(!blank && (redraw || get_timer(last)>=800)){
            int soc=phone_soc(),phase=phone_measure(metrics,sizeof(metrics),usb);
            phone_clock(clock,sizeof(clock),true);
            if(soc>=0)snprintf(value,sizeof(value),"%d%%",soc);
            else strcpy(value,"--%");
            snprintf(detail,sizeof(detail),"%s\n%s\nHold Power to return",metrics,clock);
            const char *title=phone_states[phase];
            if(phase==3){
                static const char *const pulse[]={"Charging.","Charging..","Charging..."};
                title=pulse[frame++%3];
            }
            if(phone_power_render(priv->xsize,priv->ysize,title,value,detail,soc,fb_pixel,priv) ||
               sync_framebuffer(dev))break;
            if(wled_changed){phone_wled_restore(wled_changed);wled_changed=0;}
            last=get_timer(0);redraw=false;
        }
        mdelay(30);
    }
    phone_wled_restore(wled_changed);
    if(return_to_menu)phone_charge_drain();
    return 0;
}
U_BOOT_CMD(lvgl_charge,2,0,do_phone_charge,"Read-only charging monitor","[auto|info]");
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
