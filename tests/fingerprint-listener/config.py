# SPDX-License-Identifier: GPL-2.0-only
"""Check the effective allnoconfig output, including implicit selections."""
from pathlib import Path
import re
import sys


def validate(path):
    cfg = {}
    for line in path.read_text().splitlines():
        m = re.fullmatch(r"CONFIG_(\w+)=(.+)|# CONFIG_(\w+) is not set", line)
        if not m:
            continue
        key = m[1] or m[3]
        if key in cfg:
            raise ValueError("duplicate symbol")
        cfg[key] = m[2] or "n"
    required = """ARM64 64BIT SMP MMU ARM64_4K_PAGES ARM64_VA_BITS_48
        PRINTK BUG TTY ARM_AMBA SERIAL_AMBA_PL011 SERIAL_AMBA_PL011_CONSOLE SERIAL_EARLYCON
        OF OF_EARLY_FLATTREE OF_IRQ ARM_ARCH_TIMER ARM_GIC_V3 ARM_PSCI_FW
        KUNIT KUNIT_DEFAULT_ENABLED KUNIT_AUTORUN_ENABLED DEBUG_KERNEL
        PROVE_LOCKING DEBUG_LOCK_ALLOC DEBUG_ATOMIC_SLEEP LOCKDEP STACKTRACE
        SYSFS KASAN KASAN_GENERIC KASAN_OUTLINE""".split()
    values = dict.fromkeys(required, "y")
    values.update(NR_CPUS="4", CMDLINE='""', KUNIT_DEFAULT_TIMEOUT="30",
                  KUNIT_DEFAULT_FILTER_GLOB='""', KUNIT_DEFAULT_FILTER='""',
                  KUNIT_DEFAULT_FILTER_ACTION='""')
    for key, value in values.items():
        if cfg.get(key) != value:
            raise ValueError("missing required setting " + key)
    forbidden = """ARCH_QCOM MODULES TEE OPTEE NET BLOCK PCI VIRTIO USB USB_SUPPORT
        SCSI MMC BLK_DEV_INITRD FW_LOADER DMA_ENGINE ARM_SMMU ARM_SMMU_V3
        KVM VIRTUALIZATION KEXEC KEXEC_FILE DEBUG_FS KUNIT_ALL_TESTS
        KUNIT_TEST KUNIT_EXAMPLE_TEST SHADOW_CALL_STACK CPU_BIG_ENDIAN""".split()
    for key, value in cfg.items():
        if value == "m" or (value == "y" and (key in forbidden or
                key.startswith(("QCOM_", "TEE_", "OPTEE_", "VIRTIO_", "FPC_")) or
                key.endswith(("_KUNIT_TEST", "_KUNIT_TESTS")))):
            raise ValueError("unexpected setting " + key)


if __name__ == "__main__":
    validate(Path(sys.argv[1]))
