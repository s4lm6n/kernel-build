#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(realpath -m "${1:-$root/work}")
out=$(realpath -m "${2:-$root/output}")
uboot_ref=904d52b8cc8ae5e7983fc2a328a1fde200702c93
lvgl_ref=74d0a816a440eea53e030c4f1af842a94f7ce3d3
dt=qcom/sdm845-xiaomi-beryllium-ebbg
mkdir -p "$work" "$out"
[[ $(uname -m) == aarch64 ]] || { echo 'Run on a native ARM64 Linux build machine'; exit 1; }
fetch() {
    local url=$1 ref=$2 dir=$3
    git init -q "$dir"
    git -C "$dir" fetch --depth=1 "$url" "$ref"
    git -C "$dir" checkout --detach FETCH_HEAD
    [[ $(git -C "$dir" rev-parse HEAD) == "$ref" ]]
}
fetch https://github.com/u-boot/u-boot.git "$uboot_ref" "$work/u-boot"
fetch https://github.com/lvgl/lvgl.git "$lvgl_ref" "$work/lvgl"
boot="$work/u-boot"
lvgl="$work/lvgl"
bash "$root/scripts/compile-lvgl.sh" "$lvgl" "$work/lvgl-objects"
gcc -no-pie -o "$work/render-test" "$root/tests/render.c" "$work/lvgl-objects/lvgl-demo-lib.o"
timeout 30 "$work/render-test" "$out/lvgl-demo.ppm" | tee "$out/render-test.log"
gcc -no-pie -o "$work/menu-test" "$root/tests/menu.c" "$work/lvgl-objects/lvgl-demo-lib.o"
timeout 60 "$work/menu-test" "$out/lvgl-menu-page1.ppm" "$out/lvgl-menu-page2.ppm" | tee "$out/menu-test.log"
gcc -no-pie -o "$work/touch-test" "$root/tests/touch.c" "$work/lvgl-objects/lvgl-demo-lib.o"
"$work/touch-test" | tee "$out/touch-test.log"
gcc -no-pie -o "$work/shell-test" "$root/tests/shell.c" "$work/lvgl-objects/lvgl-demo-lib.o"
timeout 60 "$work/shell-test" "$out/lvgl-shell.ppm" "$out/lvgl-fastboot.ppm" | tee "$out/shell-test.log"
gcc -Wall -Wextra -Werror "$root/tests/power.c" -o "$work/power-test"
"$work/power-test" | tee "$out/power-state-test.log"
gcc -no-pie -o "$work/power-render" "$root/tests/power-render.c" "$work/lvgl-objects/lvgl-demo-lib.o"
timeout 60 "$work/power-render" "$out/splash.ppm" "$out/charging.ppm" "$out/brightness.ppm" | tee "$out/power-render-test.log"
python3 - "$out" <<'PY' | tee "$out/noir-palette-test.log"
from pathlib import Path
import sys
root = Path(sys.argv[1])
names = ("lvgl-demo.ppm", "lvgl-menu-page1.ppm", "lvgl-menu-page2.ppm",
         "lvgl-shell.ppm", "lvgl-fastboot.ppm", "splash.ppm", "charging.ppm", "brightness.ppm")
for name in names:
    magic, dims, maxval, pixels = (root / name).read_bytes().split(b"\n", 3)
    assert magic == b"P6" and dims == b"1080 2246" and maxval == b"255", name
    assert len(pixels) == 1080 * 2246 * 3, name
    assert pixels[0::3] == pixels[1::3] == pixels[2::3], name
print("PASS: AMOLED Noir grayscale rendering across eight test screens")
PY

cp "$root/src/phone-power.inc" "$boot/cmd/lvgl-phone-power.inc"
cp "$root/src/power-state.h" "$boot/cmd/lvgl-power-state.h"
cp "$root/src/uboot.c" "$boot/cmd/lvgl-demo.c"
cp "$root/src/touch.h" "$boot/cmd/lvgl-touch.h"
cp "$root/src/demo.h" "$boot/cmd/lvgl-demo.h"
cp "$root/src/shell.h" "$boot/cmd/lvgl-shell.h"
cp "$root/src/uboot-menu.h" "$boot/cmd/lvgl-uboot-menu.h"
python3 "$root/scripts/integrate-menu.py" "$boot"
python3 "$root/scripts/enable-volume-up.py" "$boot"
python3 "$root/scripts/enable-touch.py" "$boot"
python3 "$root/scripts/enable-battery.py" "$boot"
python3 "$root/scripts/enable-modes.py" "$boot"
python3 "$root/scripts/enable-efi-touch.py" "$boot"
python3 "$root/scripts/enable-phone-power.py" "$boot"
cp "$work/lvgl-objects/lvgl-demo-lib.o" "$boot/cmd/lvgl-demo-lib.o"
grep -qxF 'obj-y += lvgl-demo.o lvgl-demo-lib.o' "$boot/cmd/Makefile" ||
    printf '\nobj-y += lvgl-demo.o lvgl-demo-lib.o\n' >> "$boot/cmd/Makefile"
# Preserve QcomLT runtime EFI variable writes (RAM store; persistence requires OS sync).
printf '\nCONFIG_FS_FAT=y\nCONFIG_FAT_WRITE=y\nCONFIG_EFI_VARIABLE_FILE_STORE=y\nCONFIG_EFI_RT_VOLATILE_STORE=y\nCONFIG_VIDEO_DAMAGE=y\nCONFIG_CMD_UFETCH=y\nCONFIG_USB_KEYBOARD=y\nCONFIG_USB_STORAGE=y\n' >> "$boot/board/qualcomm/qcom-phone.config"
cd "$boot"
make qcom_defconfig qcom-phone.config
for option in BUTTON_GPIO BUTTON_QCOM_PMIC BUTTON_REMAP_PHONE_KEYS BUTTON_KEYBOARD QCOM_PMIC_GPIO CMD_BUTTON DM_I2C_GPIO CONSOLE_MUX CMDLINE_EDITING AUTO_COMPLETE EFI_VARIABLE_FILE_STORE EFI_RT_VOLATILE_STORE VIDEO_DAMAGE CMD_UFETCH USB_KEYBOARD USB_STORAGE; do
    grep -qx "CONFIG_${option}=y" .config
done
make -j"$(nproc)" DEVICE_TREE="$dt"
# Validate command registration and target blob before wrapping.
nm u-boot > "$out/symbols.txt"
grep -q 'do_lvgl_demo' "$out/symbols.txt"
grep -q 'efi_set_variable_runtime' "$out/symbols.txt"
grep -qx 'CONFIG_EFI_RT_VOLATILE_STORE=y' .config
grep -qx 'CONFIG_EFI_VARIABLE_FILE_STORE=y' .config
echo "PASS: EFI runtime variable writes in RAM enabled; persistence requires OS sync" | tee "$out/efi-runtime-test.log"
grep -q 'boot_demo_render' "$out/symbols.txt"
grep -q 'lvgl_bootmenu_select' "$out/symbols.txt"
grep -q 'do_lvgl_shell' "$out/symbols.txt"
grep -q 'do_lvgl_mode' "$out/symbols.txt"
grep -q 'do_lvgl_fetch' "$out/symbols.txt"
grep -q 'do_ufetch' "$out/symbols.txt"
grep -q 'lvgl_efi_touch_register' "$out/symbols.txt"
grep -q 'phone_abs_get' "$out/symbols.txt"
grep -q 'lvgl_serial_active' "$out/symbols.txt"
grep -q 'shell_stdio_tstc' "$out/symbols.txt"
grep -q 'boot_menu_live' "$out/symbols.txt"
grep -q 'battery_percent' "$out/symbols.txt"
test -s "dts/upstream/src/arm64/$dt.dtb"
touch_node=/touch-i2c/touchscreen@38
dtb="dts/upstream/src/arm64/$dt.dtb"
[[ $(fdtget -t s "$dtb" /aliases i2c14) == /touch-i2c ]]
[[ $(fdtget -t s "$dtb" /soc@0/geniqup@ac0000/i2c@a98000 status) == disabled ]]
[[ $(fdtget -t s "$dtb" /touch-i2c compatible) == i2c-gpio ]]
read -r phandle pin flags <<< "$(fdtget -t u "$dtb" /touch-i2c sda-gpios)"
[[ "$pin" == 33 && "$flags" == 0 ]]
read -r phandle pin flags <<< "$(fdtget -t u "$dtb" /touch-i2c scl-gpios)"
[[ "$pin" == 34 && "$flags" == 0 ]]
grep -q i2c_gpio_xfer "$out/symbols.txt"
[[ $(fdtget -t s "dts/upstream/src/arm64/$dt.dtb" "$touch_node" compatible) == "focaltech,ft8719 i2c-chip" ]]
[[ $(fdtget -t x "dts/upstream/src/arm64/$dt.dtb" "$touch_node" reg) == 38 ]]
for symbol in do_phone_sleep do_phone_charge do_phone_usbboot do_phone_brightness do_phone_rtc phone_power_render; do
    grep -q "$symbol" "$out/symbols.txt"
done
grep -qx 'bootcmd=run menucmd' board/qualcomm/qcom-phone.env
grep -qx 'bootdelay=-2' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_1=Enable serial console gadget=lvgl_mode serial' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_2=Enable USB mass storage=lvgl_mode ums' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_3=Enable fastboot mode=lvgl_mode fastboot' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_10=Power off=poweroff' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_11=Touchscreen test=lvgl_mode touch' board/qualcomm/qcom-phone.env
grep -qx 'bootmenu_12=LVGL display test=lvgl_mode display' board/qualcomm/qcom-phone.env
read -r phandle pin flags <<< "$(fdtget -t u "dts/upstream/src/arm64/$dt.dtb" "$touch_node" reset-gpios)"
[[ "$pin" == 32 && "$flags" == 1 ]]
grep -q 'do_lvgl_touch_test' "$out/symbols.txt"
grep -q 'ft8719_decode' "$out/symbols.txt"
echo "PASS: default LVGL boot command and compiled FT8719 GPIO I2C device tree" | tee "$out/touch-config.log"
# Verify the compiled DT, not only the source, carries GPIO6 + active-low/pull-up.
read -r phandle pin flags <<< "$(fdtget -t u "dts/upstream/src/arm64/$dt.dtb" /gpio-keys/key-vol-up gpios)"
[[ "$pin" == 6 && "$flags" == 17 ]]
[[ $(fdtget -t u "dts/upstream/src/arm64/$dt.dtb" /gpio-keys/key-vol-up linux,code) == 115 ]]
grep -q 'button_gpio_get_state' "$out/symbols.txt"
grep -q 'qcom_gpio_set_flags' "$out/symbols.txt"
echo "PASS: Volume Up GPIO binding, pull-up flag, keycode and linked drivers" | tee "$out/volume-up-test.log"
gzip -n -c u-boot-nodtb.bin > "$work/u-boot-nodtb.bin.gz"
cat "$work/u-boot-nodtb.bin.gz" "dts/upstream/src/arm64/$dt.dtb" > "$work/u-boot-dtb"
image="$out/u-boot-xiaomi-beryllium-ebbg-lvgl-phone-power-EXPERIMENTAL.img"
python3 "$root/scripts/pack_boot.py" "$work/u-boot-dtb" "$image" | tee "$out/image-test.log"
# Alternate host-only DT, no new VBUS sourcing or charger writes.
usbnode=/soc@0/usb@a6f8800/usb@a600000
[[ $(fdtget -t s "$dtb" "$usbnode" dr_mode) == peripheral ]]
hostdt="$out/beryllium-ebbg-usb-host.dtb"
cp "$dtb" "$hostdt"
fdtput -t s "$hostdt" "$usbnode" dr_mode host
[[ $(fdtget -t s "$hostdt" "$usbnode" dr_mode) == host ]]
cat "$work/u-boot-nodtb.bin.gz" "$hostdt" > "$work/u-boot-host-dtb"
python3 "$root/scripts/pack_boot.py" "$work/u-boot-host-dtb" "$out/u-boot-xiaomi-beryllium-ebbg-lvgl-usb-host-EXPERIMENTAL.img" | tee "$out/host-image-test.log"
echo "PASS: USB host alternate DT; peripheral image remains default" | tee "$out/usb-role-test.log"
cp "$lvgl/LICENCE.txt" "$out/LVGL-LICENCE.txt"
cp /usr/share/doc/fonts-dejavu-core/copyright "$out/DejaVu-font-LICENSE.txt"
cp "dts/upstream/src/arm64/$dt.dtb" "$out/"
cp .config "$out/uboot-config.txt"
printf 'U-Boot: %s\nLVGL: %s\nDevice tree: %s\n' "$uboot_ref" "$lvgl_ref" "$dt" > "$out/build-info.txt"
(cd "$out"; sha256sum ./*.img ./*.dtb ./*.ppm > SHA256SUMS)
