// SPDX-License-Identifier: GPL-2.0+
#ifndef __LVGL_UBOOT_MENU_H
#define __LVGL_UBOOT_MENU_H
struct bootmenu_data;
int lvgl_bootmenu_select(struct bootmenu_data *menu, const char *const *titles);
int lvgl_shell_take_back(void);
#endif
