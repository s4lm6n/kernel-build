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
}
