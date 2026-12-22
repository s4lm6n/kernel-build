/* SPDX-License-Identifier: MIT */
int boot_lvgl_abs(int value) { return value < 0 ? -value : value; }
long boot_lvgl_labs(long value) { return value < 0 ? -value : value; }
