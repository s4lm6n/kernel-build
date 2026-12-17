#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
: "${WORK:?}" "${TESTS:?}" "${GITHUB_STEP_SUMMARY:?}"
out=$WORK/out
case "$1" in
stage)
    git init -q "$WORK/linux"
    cd "$WORK/linux"
    git fetch -q --no-tags --depth=1 https://github.com/s4lm6n/linux-sdm845.git 66dd9d192e35c9450b75129c644557e88c1bffad
    git checkout -q --detach FETCH_HEAD
    test "$(df -Pk "$WORK" | awk 'END { print $4 }')" -ge 3145728
    bash "$TESTS/stage.sh"
    ;;
build)
    cd "$WORK/src"
    mkdir "$out"
    mk=(make ARCH=arm64 O="$out" W=1 -j2)
    "${mk[@]}" KCONFIG_ALLCONFIG="$TESTS/kunit.config" allnoconfig > "$WORK/config.log" 2>&1
    python3 "$TESTS/config.py" "$out/.config"
    sha256sum "$out/.config" > "$WORK/config.sha"
    "${mk[@]}" lib/kunit/listener019.o > "$WORK/object.log" 2>&1
    if grep -Eqi 'warning:|error:' "$WORK/object.log"; then exit 1; fi
    bash "$TESTS/verify.sh" "$out"
    "${mk[@]}" Image > "$WORK/build.log" 2>&1
    sha256sum -c "$WORK/config.sha"
    bash "$TESTS/verify.sh" "$out"
    test -s "$out/arch/arm64/boot/Image"
    nm --defined-only "$out/vmlinux" > "$WORK/symbols"
    if grep -Eq ' [a-zA-Z] (__?qcom_scm|qcom_scm|qcom_tzmem|tee_device_register|qseecom_tee_probe)' "$WORK/symbols"; then exit 1; fi
    grep -Eq ' [tT] pending_retire$' "$WORK/symbols"
    printf 'Image built in %ss. Image compiler warning lines %s.\n' "$SECONDS" "$(grep -ic 'warning:' "$WORK/build.log" || true)" >> "$GITHUB_STEP_SUMMARY"
    ;;
exec)
    cd "$WORK"
    test -s "$WORK/image-bundle/Image"
    trace_args=()
    case "${BOOT_TRACE:-false}" in
        false) ;;
        true) trace_args=(-d int,guest_errors -D "$WORK/qemu.trace") ;;
        *) exit 2 ;;
    esac
    rc=0
    (ulimit -f 8192; exec timeout --signal=KILL 120s qemu-system-aarch64 \
        -no-user-config -nodefaults -machine virt,gic-version=3 -accel tcg \
        -cpu max -smp 2 -m 2048 -display none -monitor none -serial stdio \
        -nic none -no-reboot "${trace_args[@]}" -kernel "$WORK/image-bundle/Image" \
        -append 'earlycon=pl011,mmio32,0x09000000 console=ttyAMA0,115200n8 console_msg_format=syslog loglevel=7 kunit.enable=1 kunit.filter_glob=listener019 kunit_shutdown=poweroff panic_on_warn=1 panic=1' \
        </dev/null > "$WORK/guest.log" 2>&1) || rc=$?
    report=0
    timeout --signal=KILL 10s python3 "$TESTS/report.py" "$WORK/guest.log" >> "$GITHUB_STEP_SUMMARY" || report=$?
    diag=0
    timeout --signal=KILL 10s python3 "$TESTS/report.py" --diagnose "$WORK/guest.log" | tee -a "$GITHUB_STEP_SUMMARY" || diag=$?
    trace=0
    if [[ "${BOOT_TRACE:-false}" == true ]]; then
        timeout --signal=KILL 10s python3 "$TESTS/report.py" --trace "$WORK/qemu.trace" | tee -a "$GITHUB_STEP_SUMMARY" || trace=$?
    fi
    printf 'VM status %d. Reporter status %d. Diagnostic status %d. Trace status %d.\n' "$rc" "$report" "$diag" "$trace" | tee -a "$GITHUB_STEP_SUMMARY"
    if (( rc == 0 && report == 0 && diag != 0 )); then exit "$diag"; fi
    if (( rc == 0 && report == 0 && trace != 0 )); then exit "$trace"; fi
    if (( rc != 0 )); then exit "$rc"; fi
    exit "$report"
    ;;
*) exit 2 ;;
esac
