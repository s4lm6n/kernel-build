# Poco F1 EBBG — upstream U-Boot LVGL (experimental)

This branch ports the working QcomLT-based UI from `u-boot-lvgl` onto official
[U-Boot v2027.01-rc5](https://github.com/u-boot/u-boot/commit/904d52b8cc8ae5e7983fc2a328a1fde200702c93).
The ARM64 workflow fetches that exact commit, not the moving main branch.

- Default graphical menu, all upstream entries (including Power off), touch test,
  display test, native graphical shell and Text menu fallback. Eight compact rows
  show all 15 default cards; extra EFI entries can paginate. Upstream's native
  text-menu shortcut numbering remains intact; visual labels omit the prefix.
- The known-good FT8719 GPIO I2C bus on GPIO33/34, reset GPIO32 and bounded
  transfer recovery are retained. The official native I2C14 node is disabled in
  this U-Boot DT only. No Linux DT or device is modified.
- PM8998 GPIO support and explicit input pull-up are restored for Volume Up.
- Framebuffer damage tracking and console mux registration checks are updated to
  the upstream APIs. Serial/text fallback is retained.
- Upstream's UMS action exposes SCSI device 0, rather than the old 0,3,4 list.
  Verify storage behavior on physical hardware before relying on it.

## UI refresh and battery
The terminal uses a generated 4-bit antialiased DejaVu Sans Mono glyph atlas
(26 px at native EBBG resolution), with fixed-width columns and clean line
spacing. Terminal output redraws changed cells only; menu selection updates
the two changed cards without recreating the LVGL display. Video damage
tracking limits cache flushes; hardware frame rate is not guaranteed.
The displayed PMI8998 battery percentage is the raw matched MSOC shadow
register estimate (0–255 mapped to 0–100). The USB flag means cable presence,
not proof that charging current is flowing. Read failures show Battery --.
A battery read runs at entry and every five seconds, with bounded SPMI observer polling. Set `lvgl_battery=off` in the U-Boot environment to disable telemetry. No charger or fuel-gauge
configuration registers are written; autonomous charging behavior is unchanged.
The hardware reading must be compared with Mobian on a real phone.
The generated font uses Debian's DejaVu package; its license is in the artifact.

## Managed mode exits
Fastboot and UMS use the existing native commands with a graphical log and
Back to menu button. Tap twice to confirm exit after host transfers finish
(UMS: safely eject first). The UI supplies Ctrl-C to the native command,
rather than tearing a gadget down from the touchscreen event. Touch failure
does not automatically abort USB transfers. Native hardware/serial keyed
abort behavior remains available. UMS still exports scsi 0 only.
The USB serial console uses the ordinary touch shell and temporarily adds
usbacm to the live console mux, with non-blocking connect and TX in managed
mode. Back or exit restores the original console lists and stops a newly
opened ACM gadget. Diagnostic entries hold a scrollable log with Back.
Display test returns after five seconds. Shell startup and the native `fetch` command show an efifetch-inspired
aligned text summary with reported RAM, firmware, display, touch and battery,
without a logo. Upstream `ufetch -n` is also enabled for the native extended report. No EFI application or artwork is required. Actual gadget teardown and
re-entry need hardware testing; no USB host or charger changes.

## EFI variables

[Tauchgang issue #5](https://gitlab.nura.eco/tauchgang/u-boot/-/work_items/5)
reports read-only/non-persistent EFI variables under Linux. Official source
contains the same `EFI_RT_VOLATILE_STORE` option as the working QcomLT tree,
but the official qcom defconfig does not set it. This build explicitly enables
`EFI_VARIABLE_FILE_STORE` and `EFI_RT_VOLATILE_STORE`; CI checks final config
and runtime symbol. Runtime writes use RAM and the OS must sync changes to the
EFI file store for persistence. Authenticated variables are not supported by
this backend. This is configuration parity, not hardware proof that BootNext
or persistence works. Verify writable efivarfs and BootNext on the phone only
after a successful temporary boot. Do not flash experimental images.

## Build and tests

Run the branch's ARM64 GitHub Actions workflow; the artifact includes the
Android boot image, DTB, final config, test logs, render previews, symbol map
and checksums. The old QcomLT branch and main are not changed. CI tests rendering,
input encoding, touch decoding, selected-item mapping, final DT and EFI config;
real panel, key, touch, shell, EFI and storage behavior remain device tests.

## Historical QcomLT implementation notes

The following describes the original working branch, not current upstream
configuration or current hardware validation.

# Poco F1 EBBG U-Boot LVGL boot menu

Stage 3: native graphical frontend with default menu startup and experimental FT8719 touch input for the pinned QcomLT U-Boot boot menu. Stage 1 display rendering and return to the text menu were confirmed on the Poco F1 EBBG panel by the user.

## Menu and controls

- The normal boot command now immediately runs `menucmd` (`bootdelay=-2`, `bootcmd=run menucmd`), so the LVGL menu appears without any button press. The original Boot card still executes `bootefi bootmgr; pause`. Existing custom/saved environments can override new defaults. The existing U-Boot menu generator supplies all titles and their real actions, including `bootmenu_0` onward (upstream's contiguous numbering rule), Exit, and the original Stage 1 display test.
- Volume Up/Down (or terminal arrows) move selection; Power (or Enter) selects. The native U-Boot button-keyboard and bootmenu key parser are reused. Seven cards per page; moving selection past a page boundary reveals the next page. With FT8719 active, tap a card to select on release and swipe up/down to change pages. Keyboard input remains available.
- The additional **Text menu** entry opens the same entries in the upstream ANSI menu. An unsupported display or rendering error automatically falls back to ANSI. To force text mode from a shell for this session: `setenv bootmenu_ui text; bootmenu -1`. To restore graphical mode: `setenv bootmenu_ui lvgl; bootmenu -1`.
- Existing action dispatch, UEFI BootNext handling, Exit behavior and commands remain in upstream bootmenu.c. The optional explicit `bootmenu -e -1` uses upstream EFI BootOrder discovery (if enabled in the source configuration). Explicit immediate and timed bootmenu invocations retain the original implementation; default boot command now opens an untimed graphical menu. No persistent environment writes are made by the UI.
- `lvgl_demo` remains available as a separate five-second display test.

## Default menu and FT8719 touch (Stage 3)

The user confirmed FT8719 and working Volume Up. [Beryllium EBBG Linux DT](https://github.com/s4lm6n/linux-sdm845/blob/sdm845-magi/arch/arm64/boot/dts/qcom/sdm845-xiaomi-beryllium-ebbg.dts) identifies I2C14 (0x38), reset GPIO32, interrupt GPIO31 and native coordinates 1080x2246. The EBBG U-Boot DT now enables that I2C controller with the touch node. Touch reads normal FT8719 single-finger reports by polling, maps raw coordinates to the framebuffer, activates a card on release and uses vertical swipes for pagination. Multi-touch, malformed packets, held-on-entry touches and drags are ignored. The original Stage 3 implementation did not reset the controller; see Stage 3.1 below. I2C transaction abort is bounded; read failures disable touch and preserve physical key navigation. Use `setenv lvgl_touch off; bootmenu -1` to disable polling for the session if necessary. Existing text fallback is unchanged. On-screen shell keyboard is not part of this build.

## Touch retry (Stage 3.1)

The pinned SDM845 pinctrl driver omitted QUP14. Add mux function 2 only for GPIO31–34 (confirmed against Linux SDM845 PINGROUP definitions). The FT8719 setup now binds a generic I2C child, skips GENI's unsupported zero-length detection transfer, configures the bus pins, asserts the dedicated active-low touch reset GPIO32 for 10 ms, waits 300 ms after release, and checks the ID register. The shared LAB/IBB and 1.8 V rails are still inherited from the previous bootloader; no regulator changes. The footer gives the chip ID or the failed initialization stage/errno. The existing Touchscreen test card now runs `lvgl_touch_test` rather than the upstream Synaptics-only test, and prints real coordinates for ten seconds without dispatching a boot action. Real touch operation is not validated by CI.

## Touch retry (Stage 3.2)

On actual hardware the GENI bus probe failed with -ENXIO (-6). The pinned controller driver can return it for an invalid firmware protocol, FIFO interface disabled, or invalid TX FIFO depth; exact subcause is not yet confirmed. Bypass the controller using U-Boot's native open-drain GPIO I2C driver at 50 kHz on the same two touch-bus pins. GPIO33 is assumed SDA and GPIO34 SCL based on SDM845 QUP pin order. The hardware I2C14 node is disabled and the alias now points to the dedicated software bus. Only drive low or release to input, use TLMM pull-ups, retain FT8719 GPIO32 reset, and avoid touching shared panel power. Abort on GPIO errors or clock-stretch timeout. CI verifies both pin assignments, disabled GENI controller, linked GPIO I2C driver, and existing rendering, decoding and image tests; actual electrical communication remains to be tested.

## Touch retry (Stage 3.3)

Hardware reached register reads but previously failed the strict A3 chip-ID guard (`bad ID -22`). The Linux generic EDT/FocalTech driver expressly notes that identification registers are unreliable across firmwares, and uses A6 and A8 instead. Read and display A3, A6 and A8; do not reject an otherwise valid touch report just because A3 is zero or FF. Verify the dedicated reset pin's logical readback in both states and wait 500 ms after deassertion. GPIO I2C now checks idle state and released TX bits (touch bus only), performs bounded bus recovery, and rejects stuck-low SDA rather than falsely acknowledging every register. The diagnostic test shows raw report bytes when decoded state changes. Actual electrical communication and touches still need hardware testing.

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
CI renders the Stage 1 demo twice and the Stage 2 menu at every selection position, including both pages, bounds, highlighted card colors, navigation boundary behavior and a 100-entry stress case, plus synthetic FT8719 report/gesture tests. It then links the ARM64 U-Boot image and verifies its wrapper. Artifact includes the experimental image, DTB, PPM previews, logs, symbols, config and SHA256SUMS. UI rendering tests are not physical-button, real boot-action, or hardware validation. Stage 2 must be tested with a recoverable temporary boot procedure; do not permanently flash an unverified bootloader. No host or device is modified by CI.

## Stage 4: compact Material-inspired menu and touch shell

The user confirmed the EBBG FT8719 GPIO I2C transport on hardware (A3=87, firmware=06, vendor=00). Stage 4 preserves the verified touch initialization and report decoder. It replaces the oversized menu cards with a two-column grid of up to 14 entries per page, familiar LVGL symbol icons and abbreviated labels for stock entries. Unrecognized entries retain their real title and a generic icon. All actions still come from the native bootmenu, with volume selection, power/Enter, taps and swipe pagination for additional entries.

The default **Drop to shell** entry calls the new `lvgl_shell` command. It renders a terminal plus QWERTY touch keyboard, including numbers, symbols, Shift, Ctrl, Alt (escape prefix), Esc, Tab, arrows, Backspace, Space and Enter. Keys are queued as ordinary U-Boot console input bytes; native `cli_readline_into_buffer` provides editing/history/completion and `run_command` executes the entered command. Empty Enter does not repeat commands. There is a bounded 128-line terminal buffer; vertical drags in the terminal scroll it. The display interprets ordinary ASCII, CR/LF/backspace and a limited set of ANSI cursor/erase controls, not a complete terminal emulator. The back arrow cancels the prompt (or requests Ctrl-C of a running command) and returns to the existing bootmenu. The exact command `exit` also leaves the graphical shell. Commands which do not honor Ctrl-C may not return until they finish.

The graphical shell registers an ephemeral console endpoint for the session and temporarily multiplexes it alongside the physical/serial/USB console inputs and serial outputs. It replaces vidconsole only while active, restoring the actual prior mux lists on exit. It does not save environment changes. If touch/video/console attachment fails, the original native text shell behavior remains available. Saved custom bootmenu environment entries may still contain the old shell command; use `lvgl_shell` directly if needed. Host CI validates shell geometry, key encoding, history/navigation escape sequences, terminal buffer bounds and raster previews; device-level command execution and touch-key latency require physical testing.
