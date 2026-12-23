#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work="$root/work"
out="$root/output"
si_ref=3d66a6e78d519dd050fbebde4db6c5ac933f9aa4
edk_ref=e1999b264f1f9d7230edf2448f757c73da567832
mkdir -p "$work" "$out"
fetch() {
    git init -q "$3"
    git -C "$3" fetch --depth=1 "$1" "$2"
    git -C "$3" checkout --detach FETCH_HEAD
    test "$(git -C "$3" rev-parse HEAD)" = "$2"
    git -C "$3" submodule update --init --recursive --depth=1
}
fetch https://github.com/BigfootACA/simple-init.git "$si_ref" "$work/simple-init"
fetch https://github.com/tianocore/edk2.git "$edk_ref" "$work/edk2"
# Disable automatic boot, persistent config writes and automatic external
# driver/Lua loading for the first hardware smoke test. Preserve the GUI.
python3 "$root/scripts/prepare-preview.py" "$work/simple-init"
python3 "$root/scripts/prune-uefi.py" "$work/simple-init" | tee "$out/prune-test.log"
python3 "$root/scripts/phone-ui.py" "$work/simple-init" | tee "$out/phone-ui-test.log"
cd "$work/simple-init"
mkdir -p src/compat-probe
cp "$root/probe/"* src/compat-probe/
printf '\n  src/compat-probe/Probe.inf\n' >> SimpleInit.inc
# Old EDK II BaseTools and vendored libraries predate GCC 13 warnings.
# Keep compile errors fatal, but do not promote new warnings to errors.
python3 - "$work/edk2" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1])
for path in [root/'BaseTools/Conf/tools_def.template', * (root/'BaseTools/Source/C').rglob('Makefile'), * (root/'BaseTools/Source/C').rglob('*.makefile')]:
    if path.is_file():
        s=path.read_text(); path.write_text(s.replace('-Werror ', '-Wno-error ').replace('-Werror\n', '-Wno-error\n'))
PY
export EDK2="$work/edk2"
bash scripts/build-edk2.sh AARCH64 2>&1 | tee "$out/build.log"
image=build-edk2/Build/SimpleInit/RELEASE_GCC5/AARCH64/SimpleInitMain.efi
install -m 0644 "$image" "$out/SimpleInit.efi"
python3 "$root/scripts/verify-efi.py" "$out/SimpleInit.efi" | tee "$out/verify.log"
file "$out/SimpleInit.efi" | tee -a "$out/verify.log"
# Check linked symbols: removed app code is absent, retained apps really link.
aarch64-linux-gnu-nm --defined-only build-edk2/Build/SimpleInit/RELEASE_GCC5/AARCH64/SimpleInitMain.debug > "$work/simpleinit-symbols.txt"
for sym in acpi_manager acpi_load add_ramdisk mouse_menu benchmark calendar regedit; do
    if grep -qE " guireg_${sym}$" "$work/simpleinit-symbols.txt"; then
        echo "Unexpected removed application: $sym" >&2; exit 1
    fi
done
for sym in uefi_bootmenu uefi_shell bootmgr boot_linux abootimg filemgr text_edit picture_viewer pointer_test screen_test serial_open logviewer conftool theme_menu language clipboard; do
    grep -qE " guireg_${sym}$" "$work/simpleinit-symbols.txt"
done
echo "PASS: removed GUI symbols absent; retained application symbols linked" | tee -a "$out/prune-test.log"
printf 'Uncompressed SimpleInit.efi: %s bytes\n' "$(stat -c%s "$out/SimpleInit.efi")" | tee "$out/size-report.txt"
printf 'Gzip size estimate (not a flash image): %s bytes\n' "$(gzip -n -9 -c "$out/SimpleInit.efi" | wc -c)" | tee -a "$out/size-report.txt"
aarch64-linux-gnu-objdump -p "$out/SimpleInit.efi" > "$out/pe-headers.txt"
install -m 0644 build-edk2/Build/SimpleInit/RELEASE_GCC5/AARCH64/EfiProbe.efi "$out/EfiProbe.efi"
python3 "$root/scripts/verify-efi.py" "$out/EfiProbe.efi" | tee -a "$out/verify.log"
cp LICENSE "$out/SimpleInit-LICENSE.txt"
printf 'SimpleInit: %s\nEDK II: %s\nTarget: AARCH64 UEFI application (preview)\n' "$si_ref" "$edk_ref" > "$out/build-info.txt"
(cd "$out" && sha256sum SimpleInit.efi EfiProbe.efi > SHA256SUMS)
