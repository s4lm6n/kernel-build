# Poco F1 EBBG U-Boot LVGL boot menu

Stage 2: native graphical frontend for the pinned QcomLT U-Boot boot menu. Stage 1 display rendering and return to the text menu were confirmed on the Poco F1 EBBG panel by the user.

## Menu and controls

- The normal phone menu (power-key entry runs `bootmenu -1`) uses LVGL automatically. The existing U-Boot menu generator supplies all titles and their real actions, including `bootmenu_0` onward (upstream's contiguous numbering rule), Exit, and the original Stage 1 display test.
- Volume Up/Down (or terminal arrows) move selection; Power (or Enter) selects. The native U-Boot button-keyboard and bootmenu key parser are reused. Seven cards per page; moving selection past a page boundary reveals the next page. No touchscreen input is implemented yet.
- The additional **Text menu** entry opens the same entries in the upstream ANSI menu. An unsupported display or rendering error automatically falls back to ANSI. To force text mode from a shell for this session: `setenv bootmenu_ui text; bootmenu -1`. To restore graphical mode: `setenv bootmenu_ui lvgl; bootmenu -1`.
- Existing action dispatch, UEFI BootNext handling, Exit behavior and commands remain in upstream bootmenu.c. The optional explicit `bootmenu -e -1` uses upstream EFI BootOrder discovery (if enabled in the source configuration). Immediate and timed autoboot menus intentionally retain the original implementation. No persistent environment writes are made by the UI.
- `lvgl_demo` remains available as a separate five-second display test.

## Volume Up fix (Stage 2.1)

The Beryllium device tree already defines Volume Up on PM8998 GPIO 6, active-low, while Volume Down and Power use the PON controller. The pinned phone config lacked `BUTTON_GPIO`. Enable it, carry the device tree's required pull-up through GPIO flags, and teach the pinned PMIC GPIO driver to honor explicit input pulls (no-pull behavior elsewhere remains unchanged). The native phone key remap converts Volume Up to Up. CI checks the compiled configuration, DTB GPIO6/flags/keycode and linked drivers. Physical key behavior still needs testing.

From the U-Boot shell, `button list` should include "Volume Up". `button "Volume Up"` reports off when released and on when held; use the serial console if possible.

## Source and build
- QcomLT U-Boot: [pinned 6fc40f2499b1a517487933d7d81a482f6dce7751](https://git.codelinaro.org/clo/qcomlt/u-boot/-/commit/6fc40f2499b1a517487933d7d81a482f6dce7751).
- [Pocketblue release configuration](https://github.com/pocketblue/u-boot-builder/blob/main/.github/workflows/release.yml) and [image packaging](https://github.com/pocketblue/u-boot-builder/blob/main/build.sh): `qcom_defconfig phone.config`, EBBG DTB, gzip of u-boot-nodtb.bin followed by DTB, legacy Android boot image, 4096-byte pages, kernel offset 0x8000.
- LVGL v8.3.11 at 74d0a816a440eea53e030c4f1af842a94f7ce3d3, MIT licensed; fetched during build. Freestanding ARM64 compilation reserves U-Boot's global-data register x18.
- The renderer uses the existing video framebuffer (unrotated RGB565 or XRGB/XBGR8888), validates stride/size and syncs the video device. No new panel driver.
- The legacy header is packed with a dependency-free Python helper and checked for payload, SHA-1, offsets and alignment (Ubuntu mkbootimg had a missing gki module).

## Testing
CI renders the Stage 1 demo twice and the Stage 2 menu at every selection position, including both pages, bounds, highlighted card colors, navigation boundary behavior and a 100-entry stress case. It then links the ARM64 U-Boot image and verifies its wrapper. Artifact includes the experimental image, DTB, PPM previews, logs, symbols, config and SHA256SUMS. UI rendering tests are not physical-button, real boot-action, or hardware validation. Stage 2 must be tested with a recoverable temporary boot procedure; do not permanently flash an unverified bootloader. No host or device is modified by CI.
