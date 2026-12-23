# SimpleInit AArch64 UEFI preview

Independent build experiment for Poco F1 / existing U-Boot LVGL. No changes to U-Boot or kernel branches. The pipeline builds the genuine BigfootACA/simple-init application with the EDK II revision from its original CI, and checks that the output is an AArch64 PE32+ EFI application. The preview disables automatic boot, persistent config saves, automatic external driver loading and startup Lua hooks; this is not a general read-only sandbox. Do not use partition or filesystem modification tools for smoke testing.

The artifact contains `SimpleInit.efi`, checksums, build information, and verification logs. This is experimental, not a replacement bootloader. Keep the existing EFI loader and boot order intact. Copy to a separate file on the ESP only when ready to test. From U-Boot shell, use `part list scsi 0` and `fatls scsi 0:12 /` (the partition number is device-specific); then `fatload scsi 0:12 ${loadaddr} /EFI/simple-init/SimpleInit.efi` and `bootefi ${loadaddr}` using the internal DT. Never overwrite the working loader. If graphical input is unavailable, restart the phone without changing boot order.

SimpleInit uses UEFI GOP plus standard UEFI keyboard/pointer protocols. Existing FT8719 LVGL input is internal to U-Boot and not an EFI Absolute Pointer implementation. Physical GUI/keyboard compatibility and actual Poco F1 boot are not yet verified. Build success is not runtime success.

## Freeze diagnostic (build 2)

For the reported synchronous abort (ESR 0x96000007), the preview now skips the broad EDK II ConnectAll device probe, progress-code reporting and optional firmware table dump. It prints startup checkpoints SI 1–8. The exact fault is not yet known.

The artifact also includes an independent tiny `EfiProbe.efi`. Copy it next to SimpleInit on the ESP and try it first. On the confirmed Poco F1 test device, partition 18 decimal is `scsi 0:12` in U-Boot hexadecimal syntax:

```
fatload scsi 0:12 ${loadaddr} /EFI/simple-init/EfiProbe.efi
bootefi ${loadaddr}
```

The probe should print checkpoints, test a small GOP rectangle, and return. If it fails before PROBE 1, capture the U-Boot exception and console output (prefer USB serial if available); the failure may precede SimpleInit. If the probe passes, run the new SimpleInit.efi using the same load/boot command and report the last SI checkpoint. No flashing, boot order modifications or EFI variable writes are needed.

## Slim UEFI tools (build 3)

Remove ACPI Manager and its ACPI file-open handler, Add RAM Disk, Mouse Tools, Registry Editor (and Hivex library), GUI Benchmark and Calendar from the compiled UEFI application. Keep the core EFI/boot tools, file and text/image viewing, pointer/screen tests, serial console/log viewer, themes, configuration, language and clipboard. Retain the working build 2 startup safeguards and diagnostic EFI probe. The build checks linked application symbols and reports the compressed-size estimate for future embedding; no bootloader changes or flashing are performed.
