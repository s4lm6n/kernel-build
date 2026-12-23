/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/touch.h"
#include "../src/demo.h"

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
    #define SAMPLE(status, x, y, selection) boot_touch_update(&s, 1080, 2246, 2 * BOOT_MENU_PAGE, selection, status, x, y, &target)
    assert(SAMPLE(TOUCH_PRESS, 300, 400, 0) == TOUCH_NONE); /* held on entry */
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 300, 400, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_SELECT && target == 0);
    assert(SAMPLE(TOUCH_PRESS, 300, 1600, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 300, 600, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_PAGE && target == BOOT_MENU_PAGE);
    assert(SAMPLE(TOUCH_PRESS, 300, 500, BOOT_MENU_PAGE) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 300, 1600, BOOT_MENU_PAGE) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, BOOT_MENU_PAGE) == TOUCH_PAGE && target == 0);
    assert(SAMPLE(TOUCH_PRESS, 300, 400, BOOT_MENU_PAGE) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_INVALID, 0, 0, BOOT_MENU_PAGE) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, BOOT_MENU_PAGE) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 10, 400, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_PRESS, 800, 400, 0) == TOUCH_NONE);
    assert(SAMPLE(TOUCH_RELEASE, 0, 0, 0) == TOUCH_SELECT && target == 1);
    puts("PASS: FT8719 reports, tap, swipe, invalid contacts, held-touch and outside-card rejection");
    return 0;
}
