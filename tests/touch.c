/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/touch.h"

int main(void)
{
    unsigned char p[FT8719_REPORT_SIZE] = {0};
    int x = -1, y = -1, target = -1;
    assert(ft8719_decode(p, &x, &y) == TOUCH_RELEASE);
    p[2] = 1; p[3] = 0x81; p[4] = 0x2c; p[5] = 0x02; p[6] = 0x58;
    assert(ft8719_decode(p, &x, &y) == TOUCH_PRESS && x == 300 && y == 600);
    p[2] = 2;
    assert(ft8719_decode(p, &x, &y) == TOUCH_INVALID);
    p[2] = 1; p[3] = 0x41;
    assert(ft8719_decode(p, &x, &y) == TOUCH_RELEASE);
    p[3] = 0x8f;
    assert(ft8719_decode(p, &x, &y) == TOUCH_INVALID);
    memset(p, 0xff, sizeof(p));
    assert(ft8719_decode(p, &x, &y) == TOUCH_INVALID);
    struct boot_touch_state s = {0};
    #define SAMPLE(status, x, y, selection) boot_touch_update(&s, 1080, 2246, 14, selection, status, x, y, &target)
    assert(SAMPLE(TOUCH_PRESS, 500, 400, 0) == TOUCH_NONE); /* held on entry */
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 500, 400, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_SELECT && target == 0);
    assert(SAMPLE(TOUCH_PRESS, 500, 1600, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 500, 600, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_PAGE && target == 7);
    assert(SAMPLE(TOUCH_PRESS, 500, 500, 7) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 500, 1600, 7) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 7) == TOUCH_PAGE && target == 0);
    assert(SAMPLE(TOUCH_PRESS, 500, 400, 7) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_INVALID, 0, 0, 7) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 7) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 10, 400, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_NONE);
    puts("PASS: FT8719 reports, tap, swipe, invalid contacts, held-touch and outside-card rejection");
    return 0;
}
