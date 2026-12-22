#!/usr/bin/env python3
"""Enable Beryllium EBBG FT8719 I2C, and default to the existing LVGL menu."""
from pathlib import Path
import sys
root = Path(sys.argv[1])

env = root / "board/qualcomm/qcom-phone.env"
text = env.read_text()
old = "bootdelay=1\n"
assert text.count(old) == 1
text = text.replace(old, "bootdelay=-2\n")
old = "bootcmd=bootefi bootmgr; pause\n"
assert text.count(old) == 1
# Preserve bootmenu_0 exactly; only change the default entry into the menu.
text = text.replace(old, "bootcmd=run menucmd\n")
old = "bootmenu_4=Touchscreen test=run ts"
assert text.count(old) == 1
# Upstream test targets a different Synaptics controller, not EBBG.
text = text.replace(old, "bootmenu_4=Touchscreen test=lvgl_touch_test")
env.write_text(text)

dts = root / "dts/upstream/src/arm64/qcom/sdm845-xiaomi-beryllium-ebbg.dts"
text = dts.read_text()
assert "touchscreen@38" not in text
text += """
/* FT8719 wiring from the Beryllium EBBG Linux device tree.
 * The previous bootloader owns the shared display/touch rails.
 */
&qupv3_id_1 {
	status = "okay";
};

&i2c14 {
	status = "okay";
	clock-frequency = <100000>;

	touchscreen@38 {
		compatible = "focaltech,ft8719", "i2c-chip";
		reg = <0x38>;
		interrupts-extended = <&tlmm 31 IRQ_TYPE_EDGE_RISING>;
		reset-gpios = <&tlmm 32 GPIO_ACTIVE_LOW>;
		pinctrl-names = "default";
		pinctrl-0 = <&lvgl_ts_reset>;
		iovcc-supply = <&vreg_l14a_1p8>;
		vcc-supply = <&lab>;
		touchscreen-size-x = <1080>;
		touchscreen-size-y = <2246>;
	};
};

&tlmm {
	lvgl_ts_reset: lvgl-ts-reset-state {
		pins = "gpio32";
		function = "gpio";
	};
};
"""
dts.write_text(text)

# The upstream GENI driver has bounded read/write waits but an unbounded abort.
# Make an unavailable touch controller incapable of trapping the menu there.
i2c = root / "drivers/i2c/geni_i2c.c"
text = i2c.read_text()
old = """			u32 status;

			writel(M_GENI_CMD_ABORT, geni->base + SE_GENI_M_CMD_CTRL_REG);

			/* Wait until Abort has finished */
			do {
				status = readl(geni->base + SE_GENI_M_IRQ_STATUS);
			} while ((status & M_CMD_ABORT_EN) == 0);"""
new = """			u32 status;
			ulong start = get_timer(0);

			writel(M_GENI_CMD_ABORT, geni->base + SE_GENI_M_CMD_CTRL_REG);
			/* A non-responsive I2C device must not trap the boot menu. */
			do {
				status = readl(geni->base + SE_GENI_M_IRQ_STATUS);
				if (get_timer(start) >= I2C_TIMEOUT_MS)
					return -ETIMEDOUT;
				udelay(1);
			} while ((status & M_CMD_ABORT_EN) == 0);"""
assert text.count(old) == 1
text = text.replace(old, new)
# Never report success if the controller signalled DONE before reading all bytes.
old = "if (status & M_CMD_DONE_EN)\n\t\t\treturn 0;"
assert text.count(old) == 2
text = text.replace(old, "if (status & M_CMD_DONE_EN)\n\t\t\treturn cur_xfer == msg->len ? 0 : -EIO;")
i2c.write_text(text)

# Linux SDM845 pinctrl PINGROUP(31..34): qup11 = mux 1, qup14 = mux 2.
# U-Boot's pinned SDM845 pinctrl previously only supported qup9 and gpio.
pin = root / "drivers/pinctrl/qcom/pinctrl-sdm845.c"
text = pin.read_text().replace("#include <dm.h>", "#include <dm.h>\n#include <linux/errno.h>")
old = '\t{"gpio", 0},'
assert text.count(old) == 1
text = text.replace(old, old + '\n\t{"qup14", 2},')
old = 'return msm_pinctrl_functions[selector].val;'
assert text.count(old) == 1
text = text.replace(old, 'if (msm_pinctrl_functions[selector].val == 2 && (pin < 31 || pin > 34))\n\t\treturn -EINVAL;\n\t' + old)
pin.write_text(text)
