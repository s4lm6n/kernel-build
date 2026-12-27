// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include "../src/power-state.h"
int main(void)
{
    /* Exact device readings from cold charger insertion and plugged Restart. */
    assert(phone_beryllium_cable_boot(4,0x20,0,1,2,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0x21,0,1,2,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0xa0,0,1,2,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0x20,1,1,2,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0x20,0,0,2,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0x20,0,1,3,5,0x20,0));
    assert(!phone_beryllium_cable_boot(4,0x20,0,1,2,5,0x20,1));
    assert(!phone_beryllium_cable_boot(4,0x20,0,1,-1,-1,-1,-1));
    puts("PASS: Beryllium cable insertion 0x20/0x20 and plugged Restart 0x21/0x20 differentiated");
    struct phone_release_guard release={0};
    assert(!phone_release_ready(&release,1,0,100)); /* held */
    assert(!phone_release_ready(&release,0,0,200)); /* physical release */
    assert(!phone_release_ready(&release,0,1,210)); /* delayed Enter */
    assert(!phone_release_ready(&release,0,0,220));
    assert(!phone_release_ready(&release,0,0,519));
    assert(phone_release_ready(&release,0,0,520));
    assert(!phone_release_ready(&release,1,0,530)); /* bounced/held again */
    assert(!phone_release_ready(&release,0,0,540));
    assert(!phone_release_ready(&release,0,1,800)); /* repeated event */
    assert(!phone_release_ready(&release,0,0,810));
    assert(phone_release_ready(&release,0,0,1110));
    release=(struct phone_release_guard){0};
    assert(!phone_release_ready(&release,-1,0,0)); /* error: quiet fallback */
    assert(phone_release_ready(&release,-1,0,300));
    puts("PASS: charge handoff waits for release and drains delayed/repeated Enter");
    int ma;
    assert(!phone_current_ma(0xfc00,2,&ma) && ma==499);
    assert(!phone_current_ma(0x0400,2,&ma) && ma==-499);
    assert(!phone_current_ma(0x00fc,1,&ma) && ma==499);
    assert(phone_current_ma(-1,2,&ma)<0);
    assert(phone_cable_boot_secondary(4,0x20,0,1,0x10,0));
    assert(!phone_cable_boot_secondary(4,0x20,0,1,-1,-1));
    assert(!phone_cable_boot_secondary(4,0x20,0,1,0x80,0));
    assert(!phone_cable_boot_secondary(4,0x20,1,1,0x10,0));
    assert(!phone_cable_boot_secondary(4,0x20,0,1,0x10,1));
    assert(!phone_cable_boot_secondary(4,0x20,0,0,0x10,0));
    assert(phone_rtc_valid(36891047,1761142325,36890000));
    assert(!phone_rtc_valid(100,1761142325,36890000)); /* reset */
    assert(!phone_rtc_valid(0xffffffffU,1761142325,0)); /* overflow */
    puts("PASS: secondary PON confirmation, signed current and RTC reset/overflow guard");
    int n=0;
    assert(phone_cable_boot(4,16,0,1));
    assert(!phone_cable_boot(4,16,1,1) && !phone_cable_boot(4,128,0,1));
    assert(!phone_cable_boot(4,144,0,1) && !phone_cable_boot(4,16,-1,1));
    assert(!phone_cable_boot(4,16,0,-1) && !phone_cable_boot(4,16,0,0));
    assert(!phone_unplugged(0,0,&n) && !phone_unplugged(1,0,&n));
    assert(!phone_unplugged(1,-1,&n) && n==0);
    assert(!phone_unplugged(1,0,&n) && !phone_unplugged(1,0,&n));
    assert(phone_unplugged(1,0,&n));
    assert(phone_phase(1,2,0)==3 && phone_phase(1,5,0)==4);
    assert(phone_phase(1,7,0)==5 && phone_phase(1,2,32)==2);
    assert(phone_phase(0,2,0)==0 && phone_phase(1,-1,0)==1);
    assert(phone_mv(32768,2)==3999 && phone_mv(128,1)==3999);
    assert(phone_step(25,-1)==25 && phone_step(100,1)==100 && phone_step(50,1)==55);
    puts("PASS: cable boot, warm reset, disconnect, SMB2 state, voltage and brightness");
    struct phone_wake s={0};
    assert(!phone_wake_touch(&s,1,0)); /* held before sleeping */
    assert(!phone_wake_touch(&s,0,10));
    assert(!phone_wake_touch(&s,1,100));
    assert(!phone_wake_touch(&s,0,150));
    assert(!phone_wake_touch(&s,1,250));
    assert(phone_wake_touch(&s,0,270));
    assert(!phone_wake_touch(&s,0,280)); /* no duplicate */
    assert(!phone_wake_touch(&s,1,300));
    assert(!phone_wake_touch(&s,0,320));
    assert(!phone_wake_touch(&s,-1,330)); /* invalid resets */
    assert(!phone_wake_touch(&s,1,410));
    assert(!phone_wake_touch(&s,0,450));
    puts("PASS: double-tap wake ignores held and invalid contacts");
    /* 2026-12-23 13:42:52 UTC -> 19:12:52 IST. */
    assert(phone_local_epoch(1798033372U,1)==1798053172U);
    assert(phone_local_epoch(1798033372U,0)==1798033372U);
    /* IST crosses into the next calendar day at 18:30 UTC. */
    assert(phone_local_epoch(1798050600U,1)%86400U==0U);
    puts("PASS: Kolkata UTC+05:30 display shift, UTC override and midnight rollover");
}
