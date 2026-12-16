#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$SRC"
common=(--arch=arm64 --build_dir="$OUT" --kunitconfig="$TESTS/kunitconfig")
case "$1" in
  build)
    limit=1800
    args=(--jobs=2 '--make_options=CC=ccache gcc')
    ;;
  exec)
    limit=120
    args=(--timeout=115 '--qemu_args=-smp 2' synthetic-lifecycle)
    ;;
  *) exit 2 ;;
esac
start=$SECONDS
status=0
timeout --signal=KILL "${limit}s" python3 tools/testing/kunit/kunit.py "$1" "${common[@]}" "${args[@]}" > "$OUT/$1.log" 2>&1 || status=$?
printf '%s duration %ss, exit %d\n' "$1" "$((SECONDS-start))" "$status" >> "$GITHUB_STEP_SUMMARY"
# Only fixed categories and counts leave the ephemeral runner.
for tag in 'error:' 'warning:' 'timed out' 'Traceback'; do
  count=$(head -c 8388608 "$OUT/$1.log" | grep -icF "$tag" || true)
  printf '%s %s %d\n' "$1" "$tag" "$count" >> "$GITHUB_STEP_SUMMARY"
done
if [[ "$1" == exec ]]; then
  report_status=0
  timeout --signal=KILL 10s python3 "$TESTS/report.py" "$OUT/test.log" >> "$GITHUB_STEP_SUMMARY" || report_status=$?
  if ((report_status != 0)); then
    printf 'KTAP validation failed (exit %d)\n' "$report_status" >> "$GITHUB_STEP_SUMMARY"
    if ((status == 0)); then status=$report_status; fi
  fi
elif ((status == 0)); then
  test -s "$OUT/arch/arm64/boot/Image.gz"
  for flag in ARM64 SMP KUNIT; do grep -Fxq "CONFIG_$flag=y" "$OUT/.config"; done
fi
exit "$status"
