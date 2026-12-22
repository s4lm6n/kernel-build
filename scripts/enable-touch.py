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
env.write_text(text)

dts = root / "dts/upstream/src/arm64/qcom/sdm845-xiaomi-beryllium-ebbg.dts"
text = dts.read_text()
assert "touchscreen@38" not in text
text += """
/* FT8719 wiring from the Beryllium EBBG Linux device tree.
 * In U-Boot the previous bootloader owns the display/touch rails.
 */
&qupv3_id_1 {
	status = "okay";
};

&i2c14 {
	status = "okay";
	clock-frequency = <100000>;

	touchscreen@38 {
		compatible = "focaltech,ft8719";
		reg = <0x38>;
		interrupts-extended = <&tlmm 31 IRQ_TYPE_EDGE_RISING>;
		reset-gpios = <&tlmm 32 GPIO_ACTIVE_LOW>;
		iovcc-supply = <&vreg_l14a_1p8>;
		vcc-supply = <&lab>;
		touchscreen-size-x = <1080>;
		touchscreen-size-y = <2246>;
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
i2c.write_text(text.replace(old, new))
