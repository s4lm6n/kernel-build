#!/usr/bin/env python3
"""Enable Beryllium EBBG FT8719 I2C, and default to the existing LVGL menu."""
from pathlib import Path
import sys
root = Path(sys.argv[1])

env = root / "board/qualcomm/qcom-phone.env"
text = env.read_text()
old = "bootdelay=0\n"
assert text.count(old) == 1
text = text.replace(old, "bootdelay=-2\n")
old = "bootcmd=bootefi bootmgr; pause; run menucmd\n"
assert text.count(old) == 1
# Preserve bootmenu_0 exactly; only change the default entry into the menu.
text = text.replace(old, "bootcmd=run menucmd\n")
old = "bootmenu_4=Drop to shell=setenv bootretry -1"
assert text.count(old) == 1
text = text.replace(old, "bootmenu_4=Drop to shell=lvgl_shell")
# Keep native upstream entries, plus our touch and display diagnostics.
text = text.replace("bootmenu_10=Power off=poweroff",
                    "bootmenu_10=Power off=poweroff\nbootmenu_11=Touchscreen test=lvgl_touch_test\nbootmenu_12=LVGL display test=lvgl_demo")
# Default graphical menu only; retain the physical keys for navigation.
text = text.replace("button_cmd_0_name=Volume Down\nbutton_cmd_0=run menucmd\n", "")
env.write_text(text)

# The GENI I2C14 probe returned -ENXIO on the actual Poco F1. Use the
# native U-Boot GPIO bitbang driver instead, on the same dedicated touch pins.
# The original hardware I2C14 is disabled to avoid two masters on those pins.
config = root / "board/qualcomm/qcom-phone.config"
text = config.read_text()
assert "CONFIG_DM_I2C_GPIO=y" not in text
config.write_text(text + "\nCONFIG_DM_I2C_GPIO=y\n")

dts = root / "dts/upstream/src/arm64/qcom/sdm845-xiaomi-beryllium-ebbg.dts"
text = dts.read_text()
# Remove the native FT8719 node; same pins are owned by the GPIO I2C bus.
start = text.index("&i2c14 {")
end = text.index("\n};", start) + len("\n};")
assert "touchscreen@38" in text[start:end]
text = text[:start] + text[end:]
text += """
/ {
	aliases {
		i2c14 = &lvgl_touch_i2c;
	};

	lvgl_touch_i2c: touch-i2c {
		compatible = "i2c-gpio";
		lvgl,touch-bus;
		#address-cells = <1>;
		#size-cells = <0>;
		/* Driver emulates open drain by driving low or releasing to input. */
		sda-gpios = <&tlmm 33 GPIO_ACTIVE_HIGH>;
		scl-gpios = <&tlmm 34 GPIO_ACTIVE_HIGH>;
		clock-frequency = <50000>;
		pinctrl-names = "default";
		pinctrl-0 = <&lvgl_touch_bus_pins>;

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
};

&i2c14 {
	status = "disabled";
};

&tlmm {
	lvgl_touch_bus_pins: lvgl-touch-bus-state {
		pins = "gpio33", "gpio34";
		function = "gpio";
		bias-pull-up;
		drive-strength = <2>;
	};

	lvgl_ts_reset: lvgl-ts-reset-state {
		pins = "gpio32";
		function = "gpio";
	};
};
"""
dts.write_text(text)

# Upstream msm_gpio_get_value already masks the input bit.
assert "& BIT(GPIO_IN)" in (root / "drivers/gpio/msm_gpio.c").read_text()

# Harden the pinned i2c-gpio driver against clock stretching forever or
# interpreting a GPIO read error as data. A single timeout aborts the transfer,
# and the lines are released (never actively driven high by our configuration).
driver = root / "drivers/i2c/i2c-gpio.c"
text = driver.read_text()

def change(old, new):
    global text
    assert text.count(old) == 1, old
    text = text.replace(old, new)

change("int udelay;", "int udelay;\n\tint error;")
change("return dm_gpio_get_value(sda);", """int ret;

	if (bus->error)
		return 1;
	ret = dm_gpio_get_value(sda);
	if (ret < 0) {
		bus->error = ret;
		return 1;
	}
	return ret;""")
change("dm_gpio_clrset_flags(sda, GPIOD_MASK_DIR, flags);", """if (!bus->error)
		bus->error = dm_gpio_clrset_flags(sda, GPIOD_MASK_DIR, flags);""")
a = text.index("int count = 0;", text.index("static void i2c_gpio_scl_set("))
b = text.index("\n}", a)
text = text[:a] + """int count, value;

	if (bus->error)
		return;
	bus->error = dm_gpio_clrset_flags(scl, GPIOD_MASK_DIR,
					 bit ? GPIOD_IS_IN : GPIOD_IS_OUT);
	if (bus->error || !bit)
		return;

	/* Bound a stuck SCL to 2 ms, once per transaction. */
	for (count = 0; count < 2000; count++) {
		value = dm_gpio_get_value(scl);
		if (value > 0)
			return;
		if (value < 0) {
			bus->error = value;
			return;
		}
		udelay(1);
	}
	bus->error = -ETIMEDOUT;""" + text[b:]
change("dm_gpio_clrset_flags(scl, GPIOD_MASK_DIR, flags);", """if (!bus->error)
		bus->error = dm_gpio_clrset_flags(scl, GPIOD_MASK_DIR, flags);""")
change("while (len-- > 0) {\n\t\tif (i2c_gpio_write_byte", "while (len-- > 0 && !bus->error) {\n\t\tif (i2c_gpio_write_byte")
change("while (len-- > 0)\n\t\t*buffer++", "while (len-- > 0 && !bus->error)\n\t\t*buffer++")
change("static int i2c_gpio_xfer(", """static int i2c_gpio_finish(struct i2c_gpio_bus *bus, int ret)
{
	if (ret && !bus->error)
		i2c_gpio_send_stop(bus, bus->udelay);
	if (ret || bus->error) {
		if (bus->error)
			ret = bus->error;
		dm_gpio_clrset_flags(&bus->gpios[PIN_SDA], GPIOD_MASK_DIR, GPIOD_IS_IN);
		dm_gpio_clrset_flags(&bus->gpios[PIN_SCL], GPIOD_MASK_DIR, GPIOD_IS_IN);
	}
	return ret;
}

static int i2c_gpio_xfer(""")
change("for (; nmsgs > 0; nmsgs--, msg++) {", "bus->error = 0;\n\tfor (; nmsgs > 0; nmsgs--, msg++) {")
change("if (ret)\n\t\t\treturn -EREMOTEIO;\n\t}\n\n\treturn 0;", "if (ret || bus->error)\n\t\t\treturn i2c_gpio_finish(bus, -EREMOTEIO);\n\t}\n\n\treturn 0;")
change("i2c_gpio_send_start(bus, delay);\n\tret = i2c_gpio_write_byte", "bus->error = 0;\n\ti2c_gpio_send_start(bus, delay);\n\tret = i2c_gpio_write_byte")
change("return ret;\n}\n\nstatic int i2c_gpio_set_bus_speed", "return i2c_gpio_finish(bus, ret);\n}\n\nstatic int i2c_gpio_set_bus_speed")
change("bus->udelay = 1000000 / (speed_hz << 2);\n\n\ti2c_gpio_send_reset(bus, bus->udelay);\n\n\treturn 0;", """if (!speed_hz || speed_hz > 250000)
		return -EINVAL;
	bus->udelay = 1000000 / (speed_hz << 2);
	bus->error = 0;
	/* The FT8719 may still be held in reset at bus probe. The first
	 * register read will validate the bus after dedicated reset release.
	 */
	return 0;""")
# Keep upstream bus recovery on speed setup, except FT8719 where reset happens
# later. Avoid unused function and leave generic buses' normal reset semantics.
change("return 0;\n}\n\nstatic int i2c_gpio_drv_probe", """if (!dev_read_bool(dev, "lvgl,touch-bus"))
		i2c_gpio_send_reset(bus, bus->udelay);
	return i2c_gpio_finish(bus, 0);
}

static int i2c_gpio_drv_probe""")
# A stuck-low SDA falsely ACKs every address and produces ID 00. Check
# idle state before every new transaction, and detect unexpected low SDA
# while the master transmits a released/high bit. The repeated START remains
# internal to write_data, so its preceding ACK is not mistaken for bus busy.
change("udelay(2 * delay);\n}\n\nstatic int i2c_gpio_read_bit", """udelay(2 * delay);
	if (bit && bus->get_sda && !bus->error && !bus->get_sda(bus))
		bus->error = -EBUSY;
}

static int i2c_gpio_read_bit""")
change("static int i2c_gpio_xfer(", """static int i2c_gpio_check_idle(struct i2c_gpio_bus *bus)
{
	bus->set_sda(bus, 1);
	bus->set_scl(bus, 1);
	udelay(bus->udelay);
	if (bus->error)
		return bus->error;
	if (bus->get_sda && !bus->get_sda(bus)) {
		/* Recovery clocks with SDA released; never drive either line high. */
		i2c_gpio_send_reset(bus, bus->udelay);
		if (!bus->error && !bus->get_sda(bus))
			bus->error = -EBUSY;
	}
	return bus->error;
}

static int i2c_gpio_xfer(""")
# Recovery pulses must be able to release a slave holding SDA low: bypass
# arbitration test during recovery pulses, restore it before next transfer.
change("i2c_gpio_send_reset(bus, bus->udelay);\n\t\tif (!bus->error", """int (*get_sda)(struct i2c_gpio_bus *) = bus->get_sda;

		bus->get_sda = NULL;
		i2c_gpio_send_reset(bus, bus->udelay);
		bus->get_sda = get_sda;
		if (!bus->error""")
change("bus->error = 0;\n\tfor (; nmsgs", "bus->error = 0;\n\tif (dev_read_bool(dev, \"lvgl,touch-bus\") && i2c_gpio_check_idle(bus))\n\t\treturn i2c_gpio_finish(bus, bus->error);\n\tfor (; nmsgs")
# Arbitration on a released bit applies only to real transfers. Generic
# buses may rely on legacy recovery behavior; scope this check to touch.
change("int error;", "int error;\n\tbool check_sda;")
change("if (bit && bus->get_sda", "if (bus->check_sda && bit && bus->get_sda")
change("bus->udelay = dev_read_u32_default(dev,", "bus->check_sda = dev_read_bool(dev, \"lvgl,touch-bus\");\n\tbus->udelay = dev_read_u32_default(dev,")
driver.write_text(text)
