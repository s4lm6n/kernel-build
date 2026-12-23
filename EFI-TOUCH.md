# Experimental UEFI touch bridge

This branch keeps the native LVGL boot manager, FT8719 touch and hardware keys. Launch an EFI app from the graphical Shell or Serial console via `bootefi ${loadaddr}` after loading the file. During the command, the app owns the display and can poll the EFI Absolute Pointer protocol (1080 by 2246). A release is required before the first touch to avoid accidental selection. The native shell redraws after the app returns. Set `efi_touch=off` in the in-memory U-Boot environment to omit the bridge on first registration. No persistent environment change is needed.

This is an experimental build; physical device touch, application exit and repeated launch still require testing. The existing stable upstream branch is unchanged. Normal boot menu boot is not intercepted.
