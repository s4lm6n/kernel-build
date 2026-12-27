#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(sys.argv[1])
p=root/'cmd/lvgl-demo.c'
s=p.read_text()
def replace(old,new):
    global s
    assert s.count(old)==1,old
    s=s.replace(old,new,1)
replace('static int shell_active, shell_back_pending;', 'static int shell_active, shell_back_pending;\nstatic unsigned int phone_dim=100;')
replace('unsigned int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;', 'unsigned int r = ((rgb >> 16) & 255)*phone_dim/100, g = ((rgb >> 8) & 255)*phone_dim/100, b = (rgb & 255)*phone_dim/100;')
replace('/* Negative return requests the original ANSI menu.', '#include "lvgl-phone-power.inc"\n\n/* Negative return requests the original ANSI menu.')
replace('ulong last_battery=get_timer(0);','ulong last_battery=get_timer(0),last_activity=get_timer(0);')
replace('touch = ft8719_open(touch_hint, sizeof(touch_hint));\n    battery_read(battery,sizeof(battery));','phone_splash(dev,priv);\n    touch = ft8719_open(touch_hint, sizeof(touch_hint));\n    phone_status(battery,sizeof(battery));')
replace('battery_read(next_battery,sizeof(next_battery));','phone_status(next_battery,sizeof(next_battery));')
replace('get_timer(last_battery)>=5000','get_timer(last_battery)>=1000')
replace('key=bootmenu_conv_key(ch);','''key=bootmenu_conv_key(ch);
            if(phone_charge_filter(ch!=0)) {
                cli_ch_init(&cch);
                key=BKEY_NONE;
            }
            if(key!=BKEY_NONE)last_activity=get_timer(0);
            if(get_timer(last_activity)>=10000 &&
               (!env_get("lvgl_sleep") || strcmp(env_get("lvgl_sleep"),"off"))) {
                boot_menu_end();
                phone_wait_wake(dev,priv,touch);
                last_activity=get_timer(0);
                memset(&touch_state,0,sizeof(touch_state));
                break;
            }''')
replace('int sample = ft8719_read(touch, &x, &y);','int sample = ft8719_read(touch, &x, &y);\n                if(sample==TOUCH_PRESS)last_activity=get_timer(0);')
p.write_text(s)
p=root/'board/qualcomm/qcom-phone.env'
s=p.read_text()
assert s.count('preboot=scsi scan')==1
s=s.replace('preboot=scsi scan','preboot=scsi scan; lvgl_charge auto')
s+='\nbootmenu_13=Screen sleep=lvgl_sleep\nbootmenu_14=Charging monitor=lvgl_charge\nbootmenu_15=Brightness=lvgl_brightness\nbootmenu_16=USB boot=lvgl_usbboot\n'
p.write_text(s)
p=root/'drivers/spmi/spmi-msm.c'
s=p.read_text()
old='''reg = 0;
	while (!reg) {
		reg = readl(priv->spmi_chnls + ch_offset +
			    SPMI_REG_STATUS);
	}'''
assert s.count(old)==1
s=s.replace(old,'''if (readl_poll_timeout(priv->spmi_chnls + ch_offset + SPMI_REG_STATUS,
			       reg, reg != 0, 10000))
		return -ETIMEDOUT;''')
p.write_text(s)
