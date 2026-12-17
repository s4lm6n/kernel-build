#!/bin/bash
# Run from the generated overlay with the absolute O= directory as argument.
set -euo pipefail
out=${1:?ARM64 output directory}
obj=$out/lib/kunit/listener019.o
echo '5ab36aa14f771f466ad84a51a379111707eec64ee134d54ef833d9c2d60499e2  lib/kunit/listener019.c' | sha256sum -c -
for sym in ARM64 KUNIT KUNIT_AUTORUN_ENABLED LOCKDEP PROVE_LOCKING DEBUG_ATOMIC_SLEEP KASAN KASAN_GENERIC SERIAL_AMBA_PL011_CONSOLE; do
    grep -qx "CONFIG_$sym=y" "$out/.config"
done
if grep -Eq '^CONFIG_(TEE|QCOM_SCM|QCOM_QSEECOM|QCOM_BERYLLIUM_FPC_TEST|ARCH_QCOM|MODULES)=[my]$' "$out/.config"; then
    echo 'Unexpected production configuration' >&2
    exit 1
fi
file "$obj" | grep 'ARM aarch64'
symbols=$(nm -u "$obj" | awk '{print $NF}')
grep -qx lock_is_held_type <<< "$symbols"
grep -q '^__asan_' <<< "$symbols"
if grep -Ei 'scm|tzmem|qsee|^tee_|^teedev_|dma_|firmware|device_(add|register)|platform_device' <<< "$symbols"; then
    echo 'Unexpected backend dependency' >&2
    exit 1
fi
names=$(nm --defined-only "$obj" | awk '$2=="t" {print $3}')
for name in disconnect_add session_failure delayed_shm pending_retire denied_reconnect rejected_drop uncertain_drop transport_drop; do
    grep -qx "$name" <<< "$names"
done
echo 'Static checks passed for eight case symbols, instrumentation and backend isolation'
