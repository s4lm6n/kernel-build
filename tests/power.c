// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include "../src/power-state.h"
int main(void)
{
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
