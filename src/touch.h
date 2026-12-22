/* SPDX-License-Identifier: MIT */
#ifndef BOOT_TOUCH_H
#define BOOT_TOUCH_H
#define FT8719_REPORT_SIZE 63
#define TOUCH_INVALID (-1)
#define TOUCH_RELEASE 0
#define TOUCH_PRESS 1
struct boot_touch_state {
    int armed, tracking, start_x, start_y, last_x, last_y;
};
enum boot_touch_action { TOUCH_NONE, TOUCH_SELECT, TOUCH_PAGE };
/* FT8719 standard 10-contact report; accept only a single, valid finger. */
int ft8719_decode(const unsigned char report[FT8719_REPORT_SIZE], int *x, int *y);
enum boot_touch_action boot_touch_update(struct boot_touch_state *state,
    int width, int height, int count, int selected, int sample, int x, int y,
    int *result);
#endif
