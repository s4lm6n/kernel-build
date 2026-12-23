#!/usr/bin/env python3
"""Attach managed LVGL screens to the native phone menu and ACM gadget."""
from pathlib import Path
import sys
root = Path(sys.argv[1])
p = root / "board/qualcomm/qcom-phone.env"
s = p.read_text()
entries = {
    1: "Enable serial console gadget=lvgl_mode serial",
    2: "Enable USB mass storage=lvgl_mode ums",
    3: "Enable fastboot mode=lvgl_mode fastboot",
    6: "Dump clocks=lvgl_mode clocks",
    7: "Dump environment=lvgl_mode env",
    8: "Board info=lvgl_mode board",
    9: "Dump bootargs=lvgl_mode args",
    11: "Touchscreen test=lvgl_mode touch",
    12: "LVGL display test=lvgl_mode display",
}
for n, entry in entries.items():
    prefix = f"bootmenu_{n}="
    lines = s.splitlines()
    matches = [i for i, line in enumerate(lines) if line.startswith(prefix)]
    assert len(matches) == 1, prefix
    lines[matches[0]] = prefix + entry
    s = "\n".join(lines) + "\n"
p.write_text(s)

# Native ACM startup waits for a host. In a managed graphical session only,
# let the USB gadget enumerate asynchronously, keeping touchscreen input live.
# Bound transmit work so a stalled host cannot trap the graphical console.
p = root / "drivers/usb/gadget/f_acm.c"
s = p.read_text()
def replace(old, new):
    global s
    assert s.count(old) == 1, old
    s = s.replace(old, new, 1)
replace("#include <watchdog.h>", "#include <watchdog.h>\n\n#ifndef CONFIG_XPL_BUILD\nextern int lvgl_serial_active(void);\n#endif")
replace("\tbool connected;\n\tbool tx_on;", "\tbool connected;\n\tbool tx_on;\n\tbool lvgl_managed;")
replace("\t\tif (!f_acm->tx_on)\n\t\t\tcontinue;", "\t\tif (!f_acm->tx_on) {\n\t\t\tif (f_acm->lvgl_managed)\n\t\t\t\tbreak;\n\t\t\tcontinue;\n\t\t}")
replace("\t\tf_acm->tx_on = false;\n\n\t\t/* Do not reset", "\t\tf_acm->tx_on = false;\n\t\tif (f_acm->lvgl_managed)\n\t\t\tbreak;\n\t\t/* Do not reset")
replace("\tdm_usb_gadget_handle_interrupts(f_acm->udc);\n\n\treturn (f_acm->rx_buf.size > 0);", "\tdm_usb_gadget_handle_interrupts(f_acm->udc);\n\tif (f_acm->lvgl_managed && f_acm->connected)\n\t\t__acm_tx(f_acm);\n\n\treturn (f_acm->rx_buf.size > 0);")
replace("\tret = g_dnl_register(\"usb_serial_acm\");\n\tif (ret)\n\t\treturn ret;", "\tret = g_dnl_register(\"usb_serial_acm\");\n\tif (ret) {\n\t\tudc_device_put(udc);\n\t\treturn ret;\n\t}")
replace("\telse\n\t\treturn -ENODEV;\n\n\twhile (!acm_connected(dev))", "\telse {\n\t\tg_dnl_unregister();\n\t\tudc_device_put(udc);\n\t\treturn -ENODEV;\n\t}\n#ifndef CONFIG_XPL_BUILD\n\tif (lvgl_serial_active()) {\n\t\tstdio_to_acm(dev)->lvgl_managed = true;\n\t\treturn 0;\n\t}\n#endif\n\n\twhile (!acm_connected(dev))")
replace("static int acm_stdio_stop(struct stdio_dev *dev)\n{\n\tg_dnl_unregister();\n\tg_dnl_clear_detach();\n\tdev->priv = NULL;", "static int acm_stdio_stop(struct stdio_dev *dev)\n{\n\tstruct f_acm *acm = stdio_to_acm(dev);\n\tstruct udevice *udc = acm && acm->lvgl_managed ? acm->udc : NULL;\n\tg_dnl_unregister();\n\tg_dnl_clear_detach();\n\tdev->priv = NULL;\n\tif (udc)\n\t\tudc_device_put(udc);")
p.write_text(s)
