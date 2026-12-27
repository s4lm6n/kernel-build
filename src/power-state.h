// SPDX-License-Identifier: MIT
#ifndef PHONE_POWER_STATE_H
#define PHONE_POWER_STATE_H
struct phone_wake {
    unsigned long first;
    int taps, held, armed;
};
static inline void phone_wake_reset(struct phone_wake *s)
{
    *s = (struct phone_wake){0};
}
/* Require a release before a double tap; invalid reports never wake. */
static inline int phone_wake_touch(struct phone_wake *s, int sample, unsigned long now)
{
    if (sample < 0) { phone_wake_reset(s); return 0; }
    if (!sample) {
        if (s->held && s->armed) {
            if (s->taps && now - s->first >= 50 && now - s->first <= 450) {
                phone_wake_reset(s);
                return 1;
            }
            s->first = now;
            s->taps = 1;
        }
        s->held = 0;
        s->armed = 1;
    } else if (s->armed) {
        s->held = 1;
    }
    return 0;
}
/* A PMIC release can enqueue Enter after tstc() initially reported empty.
 * Require a quiet interval after the last byte or pressed sample. */
struct phone_release_guard {
    unsigned long quiet_since;
    int quiet;
};
static inline int phone_release_ready(struct phone_release_guard *s,
                                      int rt, int pending, unsigned long now)
{
    if (pending || (rt >= 0 && (rt & 1))) {
        s->quiet=0;
        return 0;
    }
    if (!s->quiet) {
        s->quiet=1;
        s->quiet_since=now;
    }
    return now-s->quiet_since>=300;
}
/* Asia/Kolkata is UTC+05:30 (no daylight saving for supported RTC dates).
 * The resolved UTC epoch is never modified or written to the RTC. */
static inline unsigned int phone_local_epoch(unsigned int utc, int ist)
{
    return utc + (ist ? 19800U : 0U);
}
/* PM8998 Gen2 primary PON. Reject mixed triggers and read errors. */
static inline int phone_cable_boot(int subtype,int reason,int warm,int usb)
{
    return subtype==4 && reason==0x10 && warm==0 && usb==1;
}
/* PON1 is a secondary-PMIC trigger, not USB on its own. */
static inline int phone_cable_boot_secondary(int subtype,int reason,int warm,int usb,
                                             int secondary,int sec_warm)
{
    return phone_cable_boot(subtype,reason,warm,usb) ||
        (subtype==4 && reason==0x20 && warm==0 && usb==1 &&
         secondary==0x10 && sec_warm==0);
}
/* Beryllium EBBG device measurements:
 * cable insertion: primary 0x20, PMI8998 SID2 subtype 5 reason 0x20.
 * plugged Restart: primary 0x21, secondary 0x20.
 * Require exact signature; never mask away hard-reset/key/mixed triggers.
 */
static inline int phone_beryllium_cable_boot(int subtype,int reason,int warm,int usb,
                                            int sid,int sec_sub,int sec_reason,int sec_warm)
{
    return subtype==4 && reason==0x20 && warm==0 && usb==1 &&
           sid==2 && sec_sub==5 && sec_reason==0x20 && sec_warm==0;
}
static inline int phone_current_ma(int raw,int major,int *ma)
{
    if(raw<0 || raw>65535 || major<0)return -1;
    if(major<2)raw=(raw>>8)|((raw&255)<<8);
    if(raw&32768)raw-=65536;
    *ma=-(int)((long long)raw*488281/1000000);
    return 0;
}
static inline int phone_rtc_valid(unsigned int raw,unsigned int offset,
                                  unsigned int anchor)
{
    unsigned long long unix_sec=(unsigned long long)raw+offset;
    return raw>=anchor && unix_sec>=1577836800ULL && unix_sec<=4102444799ULL;
}
static inline int phone_unplugged(int automatic,int usb,int *count)
{
    *count=automatic && usb==0 ? *count+1 : 0;
    return *count>=3;
}
static inline int phone_step(int current_value,int direction)
{
    int n=current_value+direction*5;
    return n<25?25:n>100?100:n;
}
static inline int phone_phase(int usb,int status,int error)
{
    if(usb==0)return 0;
    if(usb!=1 || status<0 || error<0)return 1;
    if(error & 0x70)return 2;
    if((status&7)<=4)return 3;
    return (status&7)==5?4:5;
}
static inline int phone_mv(int raw,int major)
{
    if(raw<0 || major<0)return -1;
    if(major<2)raw=(raw>>8)|((raw&255)<<8);
    int mv=(unsigned long long)raw*122070/1000000;
    return mv>=2000 && mv<=5000?mv:-1;
}
#endif
