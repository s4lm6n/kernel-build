# Poco F1 EBBG U-Boot LVGL proof of concept

Experimental native U-Boot command, not a complete boot manager. It shows a static, rounded-card demo for five seconds and returns to U-Boot. The cards do not initiate boot actions. No touch input, persistent settings, or autoboot changes. A separate `LVGL display test` menu entry is appended to the upstream phone menu; the command is also available at the shell as `lvgl_demo`. The existing menu entries stay intact.

## Source and build
- QcomLT U-Boot: [pinned 6fc40f2499b1a517487933d7d81a482f6dce7751](https://git.codelinaro.org/clo/qcomlt/u-boot/-/commit/6fc40f2499b1a517487933d7d81a482f6dce7751).
- [Pocketblue release configuration](https://github.com/pocketblue/u-boot-builder/blob/main/.github/workflows/release.yml) and [image packaging](https://github.com/pocketblue/u-boot-builder/blob/main/build.sh): `qcom_defconfig phone.config`, EBBG DTB, gzip of u-boot-nodtb.bin followed by DTB, legacy Android boot image, 4096-byte pages, kernel offset 0x8000.
- LVGL v8.3.11 at 74d0a816a440eea53e030c4f1af842a94f7ce3d3, MIT licensed; fetched during build. The renderer is compiled freestanding with ARM64's U-Boot global-data register x18 reserved. No Linux userspace runs on the phone.
- The command probes U-Boot's existing video device, checks the framebuffer, stride, depth and rotation (only unrotated RGB565 and XRGB/XBGR8888 supported), translates LVGL's RGB values, then synchronizes the video device. U-Boot's existing simple-framebuffer driver provides the display. No new panel driver.
- CI runs on native ARM64 Ubuntu, checks exact upstream commit hashes, renders a host-side 1080x2246 preview twice and verifies coverage, pixel bounds and palette before linking U-Boot and packaging the image.
- The legacy header is packed with a dependency-free Python helper and checked for payload, SHA-1, offsets and alignment (Ubuntu mkbootimg has a missing gki module).

## Testing
Actions artifact includes experimental Android boot image, DTB, render preview PPM, test log, configuration, symbol listing and SHA256SUMS. The render test is a software test, not confirmation that hardware display or boot works. Do not flash this image as a replacement for a known-good bootloader; this repository does not flash devices. Hardware validation and a recoverable temporary boot procedure must be agreed separately. The host OS is not modified.
