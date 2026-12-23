#!/usr/bin/env python3
"""Enable the pinned Beryllium PM8998 GPIO Volume Up key and its pull-up."""
import sys
from pathlib import Path

root = Path(sys.argv[1])

def edit(path, replacements):
    path = root / path
    text = path.read_text()
    for old, new in replacements:
        if text.count(old) != 1:
            raise SystemExit(f"Unexpected source in {path}: {old[:80]}")
        text = text.replace(old, new, 1)
    path.write_text(text)

# The phone defconfig already has the PMIC and key-remap drivers. GPIO keys
# (unlike RESIN/power) additionally require the generic GPIO button driver.
edit("board/qualcomm/qcom-phone.config", [
    ("CONFIG_BUTTON_REMAP_PHONE_KEYS=y", "CONFIG_BUTTON_REMAP_PHONE_KEYS=y\nCONFIG_BUTTON_GPIO=y"),
])

# The existing phone schematic description specifies active-low PM8998 GPIO6
# with bias-pull-up. Carry that pull through the GPIO descriptor, since this
# old U-Boot PMIC pinctrl only understands output-high/low.
edit("dts/upstream/src/arm64/qcom/sdm845-xiaomi-beryllium-common.dtsi", [
    ("gpios = <&pm8998_gpios 6 GPIO_ACTIVE_LOW>;",
     "gpios = <&pm8998_gpios 6 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;"),
])

# Preserve the existing no-pull behavior for ordinary GPIOs. Only explicitly
# requested pull flags change the input bias; the hardware read-only quirk
# continues to take precedence. PMIC_GPIO_PULL_UP_30 is 0 in the binding.
edit("drivers/gpio/qcom_pmic_gpio.c", [
    ('{ .compatible = "qcom,pm8994-gpio" },', '{ .compatible = "qcom,pm8998-gpio" },\n\t{ .compatible = "qcom,pm8994-gpio" },'),
    ("#define REG_DIG_PULL_NO_PU     0x5",
     "#define REG_DIG_PULL_UP_30     0x0\n#define REG_DIG_PULL_DOWN      0x4\n#define REG_DIG_PULL_NO_PU     0x5"),
    ("bool input, int value)\n{\n\tstruct qcom_pmic_gpio_data *plat = dev_get_plat(dev);\n\tuint32_t gpio_base",
     "bool input, int value, unsigned int pull)\n{\n\tstruct qcom_pmic_gpio_data *plat = dev_get_plat(dev);\n\tuint32_t gpio_base"),
    ("\t_qcom_gpio_set_direction(dev, offset, input, value);\n\n\t/* Set the right pull (no pull) */",
     "\tret = _qcom_gpio_set_direction(dev, offset, input, value);\n\tif (ret < 0)\n\t\treturn ret;\n\n\t/* Set the requested input pull, or retain default no-pull behavior. */"),
    ("gpio_base + REG_DIG_PULL_CTL,\n\t\t\t     REG_DIG_PULL_NO_PU);",
     "gpio_base + REG_DIG_PULL_CTL,\n\t\t\t     pull);"),
    ("return qcom_gpio_set_direction(dev, offset, true, 0);",
     "return qcom_gpio_set_direction(dev, offset, true, 0, REG_DIG_PULL_NO_PU);"),
    ("return qcom_gpio_set_direction(dev, offset, false, value);",
     "return qcom_gpio_set_direction(dev, offset, false, value, REG_DIG_PULL_NO_PU);"),
    ("static int qcom_gpio_get_function", """/* GPIO uclass passes logical pull flags after translating the DT cell. */
static int qcom_gpio_set_flags(struct udevice *dev, unsigned int offset, ulong flags)
{
	unsigned int pull = REG_DIG_PULL_NO_PU;

	if (flags & GPIOD_MASK_PULL) {
		if (!(flags & GPIOD_IS_IN) || (flags & GPIOD_IS_OUT))
			return -EINVAL;
		if (flags & GPIOD_PULL_UP)
			pull = REG_DIG_PULL_UP_30;
		else
			pull = REG_DIG_PULL_DOWN;
	}

	if (flags & GPIOD_IS_OUT)
		return qcom_gpio_direction_output(dev, offset,
						  !!(flags & GPIOD_IS_OUT_ACTIVE));
	if (flags & GPIOD_IS_IN)
		return qcom_gpio_set_direction(dev, offset, true, 0, pull);

	return 0;
}

static int qcom_gpio_get_function"""),
    (".xlate\t\t\t= qcom_gpio_xlate,",
     ".xlate\t\t\t= qcom_gpio_xlate,\n\t.set_flags\t\t= qcom_gpio_set_flags,"),
])
