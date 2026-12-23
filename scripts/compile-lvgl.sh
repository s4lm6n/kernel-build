#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
lvgl=$(realpath "$1")
out=$(realpath -m "$2")
mkdir -p "$out"
python3 "$root/scripts/gen-terminal-font.py" "$out/terminal-font.h"
cc=${CC:-gcc}
archflags=()
if [[ $($cc -dumpmachine) == aarch64* ]]; then
  archflags=(-mgeneral-regs-only -ffixed-x18)
fi
flags=(-Os -ffreestanding -fno-builtin -fno-pie -fno-stack-protector -fno-strict-aliasing -ffunction-sections -fdata-sections "${archflags[@]}" -Dabs=boot_lvgl_abs -Dlabs=boot_lvgl_labs -DLV_CONF_INCLUDE_SIMPLE -I"$root/src" -I"$lvgl" -I"$out")
sources=()
while IFS= read -r -d '' file; do sources+=("$file"); done < <(find "$lvgl/src" -name '*.c' -print0 | sort -z)
sources+=("$root/src/demo.c" "$root/src/freestanding.c" "$root/src/touch.c" "$root/src/shell.c")
objs=()
for i in "${!sources[@]}"; do
  obj="$out/$i.o"
  "$cc" "${flags[@]}" -c "${sources[$i]}" -o "$obj"
  objs+=("$obj")
done
"$cc" -nostdlib -no-pie -r "${objs[@]}" -o "$out/lvgl-demo-lib.o"
