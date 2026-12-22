/* SPDX-License-Identifier: MIT */
#include "touch.h"
#include "demo.h"

int ft8719_decode(const unsigned char report[FT8719_REPORT_SIZE], int *x, int *y)
{
    if (report[0] & 0x70) return TOUCH_INVALID; /* non-normal firmware mode */
    unsigned int count = report[2] & 15;
    if (!count) return TOUCH_RELEASE;
    if (count != 1) return TOUCH_INVALID;
    unsigned int event = report[3] >> 6;
    unsigned int id = report[5] >> 4;
    if (event == 1) return TOUCH_RELEASE;
    if (event == 3 || id >= 10) return TOUCH_INVALID;
    *x = ((report[3] & 15) << 8) | report[4];
    *y = ((report[5] & 15) << 8) | report[6];
    if (*x >= 1080 || *y >= 2246) return TOUCH_INVALID;
    return TOUCH_PRESS;
}

static int hit(int width, int height, int count, int selected, int x, int y)
{
    int margin = width / 14;
    int top = height * 15 / 100;
    int step = height * 73 / 100 / BOOT_MENU_ROWS;
    int card_h = step - height / 100;
    if (x < margin || x >= width - margin || y < top || !step)
        return -1;
    int row = (y - top) / step;
    if (row >= BOOT_MENU_ROWS || (y - top) % step >= card_h) return -1;
    int target = selected / BOOT_MENU_ROWS * BOOT_MENU_ROWS + row;
    return target < count ? target : -1;
}

enum boot_touch_action boot_touch_update(struct boot_touch_state *s,
    int width, int height, int count, int selected, int sample, int x, int y,
    int *result)
{
    if (sample == TOUCH_INVALID || (sample == TOUCH_PRESS &&
        (x < 0 || x >= width || y < 0 || y >= height))) {
        s->armed = s->tracking = 0;
        return TOUCH_NONE;
    }
    if (sample == TOUCH_PRESS) {
        if (!s->armed) return TOUCH_NONE;
        if (!s->tracking) {
            s->tracking = 1;
            s->start_x = x;
            s->start_y = y;
        }
        s->last_x = x;
        s->last_y = y;
        return TOUCH_NONE;
    }
    if (sample != TOUCH_RELEASE) return TOUCH_NONE;
    s->armed = 1;
    if (!s->tracking) return TOUCH_NONE;
    s->tracking = 0;
    int dy = s->last_y - s->start_y;
    int dx = s->last_x - s->start_x;
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    if (ady >= height / 9 && ady > adx) {
        int target = (selected / BOOT_MENU_ROWS + (dy < 0 ? 1 : -1)) * BOOT_MENU_ROWS;
        if (target >= 0 && target < count) {
            *result = target;
            return TOUCH_PAGE;
        }
        return TOUCH_NONE;
    }
    /* Require release on the same card and reject drags. */
    if (adx > width / 16 || ady > height / 24) return TOUCH_NONE;
    int first = hit(width, height, count, selected, s->start_x, s->start_y);
    int last = hit(width, height, count, selected, s->last_x, s->last_y);
    if (first >= 0 && first == last) {
        *result = first;
        return TOUCH_SELECT;
    }
    return TOUCH_NONE;
}
