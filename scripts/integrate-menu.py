#!/usr/bin/env python3
"""Hook the LVGL selector into the pinned native bootmenu, not its actions."""
from pathlib import Path
import sys

path = Path(sys.argv[1]) / "cmd/bootmenu.c"
s = path.read_text()
if '#include "lvgl-uboot-menu.h"' in s:
    raise SystemExit("already patched; use a clean upstream checkout")

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise SystemExit("unexpected pinned bootmenu source: " + old[:80])
    s = s.replace(old, new, 1)

replace("#include <linux/string.h>", '#include <linux/string.h>\n#include "lvgl-uboot-menu.h"')
replace("struct menu *menu;\n\tstruct bootmenu_entry *iter;", "struct menu *menu = NULL;\n\tstruct bootmenu_entry *iter;")
replace("\tmenu = menu_create(NULL, bootmenu->delay, 1, menu_display_statusline,", '''\t/*
\t * Keep the original generator and action dispatch (including UEFI).
\t * Only untimed menus use LVGL; immediate/timed boots remain unchanged.
\t * Text menu or an unsupported framebuffer falls back here.
\t */
\tif (delay < 0 && (!env_get("bootmenu_ui") ||
\t                  !strcmp(env_get("bootmenu_ui"), "lvgl"))) {
\t\tconst char *titles[MAX_COUNT + 1];
\t\tint n = 0, selected;

\t\tfor (iter = bootmenu->first; iter && n < MAX_COUNT; iter = iter->next)
\t\t\ttitles[n++] = (iter->type != BOOTMENU_TYPE_UEFI_BOOT_OPTION &&
			              strlen(iter->title) >= 3 && iter->title[2] == ' ')
			             ? iter->title + 3 : iter->title;
\t\tif (!iter && n == bootmenu->count && n > 0) {
\t\t\ttitles[n] = "Text menu";
\t\t\tselected = lvgl_bootmenu_select(bootmenu, titles);
\t\t\tif (selected >= 0 && selected < n) {
\t\t\t\titer = bootmenu->first;
\t\t\t\twhile (selected--)
\t\t\t\t\titer = iter->next;
\t\t\t\tchoice = iter;
\t\t\t\tinit = 1;
\t\t\t\tgoto selected_entry;
\t\t\t}
\t\t}
\t}

\tmenu = menu_create(NULL, bootmenu->delay, 1, menu_display_statusline,''')
replace("\tif (menu_get_choice(menu, &choice) == 1) {", '''\tif (menu_get_choice(menu, &choice) != 1)
\t\tchoice = NULL;
selected_entry:
\tif (choice) {''')
replace("\tmenu_destroy(menu);\n\tbootmenu_destroy(bootmenu);", "\tif (menu)\n\t\tmenu_destroy(menu);\n\tbootmenu_destroy(bootmenu);")
replace("bootmenu, 2, 1, do_bootmenu,", "bootmenu, 3, 1, do_bootmenu,")
replace("\tbootmenu_show(uefi, delay);\n\treturn 0;", """\tlvgl_shell_take_back();
\tdo {
\t\tbootmenu_show(uefi, delay);
\t\tdelay = -1;
\t} while (lvgl_shell_take_back());
\treturn 0;""")
path.write_text(s)
