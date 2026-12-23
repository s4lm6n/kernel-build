"""Build a smaller Poco F1 UEFI tool set without changing upstream Linux builds."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
removed = (
    "guireg_acpi_manager", "guireg_acpi_load", "guireg_add_ramdisk",
    "guireg_mouse_menu", "guireg_benchmark", "guireg_calendar",
    "guireg_regedit",
)
retained = (
    "guireg_uefi_bootmenu", "guireg_uefi_shell", "guireg_bootmgr",
    "guireg_boot_linux", "guireg_abootimg", "guireg_filemgr",
    "guireg_text_edit", "guireg_picture_viewer", "guireg_pointer_test",
    "guireg_screen_test", "guireg_serial_open", "guireg_logviewer",
    "guireg_conftool", "guireg_theme_menu", "guireg_language", "guireg_clipboard",
)

def strip_lines(path, lines):
    p = root / path
    data = p.read_text().splitlines()
    for line in lines:
        assert sum(x.strip() == line for x in data) == 1, (path, line)
        data = [x for x in data if x.strip() != line]
    p.write_text("\n".join(data) + "\n")

# Remove launcher registrations and file-open handlers, not merely icons.
strip_lines("src/gui/activities.c",
    [f"extern struct gui_register {x};" for x in removed] +
    [f"&{x}," for x in removed])
registry = (root / "src/gui/activities.c").read_text()
for app in retained:
    assert f"&{app}," in registry, app
# Keep the underlying EFI keyboard/pointer and terminal drivers used by other apps.
strip_lines("src/gui/SimpleInitGUI.inf", (
    "interface/apps/acpi.c", "interface/apps/ramdisk.c",
    "interface/settings/mouse.c", "interface/apps/benchmark.c",
    "interface/apps/calendar.c", "interface/regedit/regedit.c",
    "interface/regedit/string.c", "interface/regedit/edit_value.c", "HivexLib",
))
strip_lines("SimpleInit.inc", (
    "HivexLib|libs/hivex/HivexLib.inf", "libs/hivex/HivexLib.inf",
))
strip_lines("src/config-uefi.h", ("#define ENABLE_HIVEX        1",))
print("PASS: removed six unused GUI tools, ACPI loader and Hivex from the UEFI build")
print("PASS: retained 16 core boot, file, diagnostics and settings activities")
