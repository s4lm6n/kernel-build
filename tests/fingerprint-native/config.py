# SPDX-License-Identifier: GPL-2.0-only
"""Validate native effective configuration without weakening stock security."""
import re
from pathlib import Path
import sys

REQUIRED = """ARM64 ARCH_QCOM EFI EFI_STUB BLK_DEV_INITRD MODULES DEVTMPFS
    OF SCSI_UFSHCD SCSI_UFS_QCOM EXT4_FS QCOM_SCM TEE PRINTK KALLSYMS
    IKCONFIG IKCONFIG_PROC SECURITY_LOCKDOWN_LSM KUNIT
    DEBUG_KERNEL KASAN KASAN_GENERIC KASAN_OUTLINE LOCKDEP PROVE_LOCKING
    DEBUG_LOCK_ALLOC DEBUG_ATOMIC_SLEEP STACKTRACE""".split()
DISABLED = """LOCALVERSION_AUTO KUNIT_DEFAULT_ENABLED KUNIT_AUTORUN_ENABLED KUNIT_DEBUGFS
    KUNIT_ALL_TESTS KUNIT_TEST KUNIT_EXAMPLE_TEST KUNIT_FAULT_TEST KASAN_KUNIT_TEST
    CMDLINE_FORCE QCOM_BERYLLIUM_FPC_TEST QCOM_BERYLLIUM_FPC_TEE""".split()
PRESERVE = ("ARCH_QCOM", "ARM64_", "QCOM_", "TEE", "OPTEE", "QCOMTEE",
            "EFI", "OF", "SECURITY", "LOCK_DOWN", "MODULE", "DRM_", "INPUT_",
            "TOUCHSCREEN_", "SND_", "I2C_", "SPI_", "MMC", "SCSI", "PHY_",
            "USB", "EXT4_FS", "BLK_DEV_INITRD", "DEVTMPFS", "DM_", "FS_ENCRYPTION")


def parse(path):
    result = {}
    for line in path.read_text().splitlines():
        m = re.fullmatch(r"CONFIG_(\w+)=(.+)|# CONFIG_(\w+) is not set", line)
        if m:
            k = m[1] or m[3]
            if k in result:
                raise ValueError("duplicate config symbol")
            result[k] = m[2] or "n"
    return result


def validate(base, current):
    b, c = parse(base), parse(current)
    for related in REQUIRED:
        if c.get(related) != "y":
            raise ValueError("missing required " + related)
    for related in DISABLED:
        if c.get(related, "n") != "n":
            raise ValueError("unexpected enabled " + related)
    for k, v in b.items():
        if k.startswith(PRESERVE) and k not in DISABLED and c.get(k, "n") != v:
            raise ValueError("stock hardware/security config changed: " + k)
    for k, v in c.items():
        if v in ("y", "m") and (k.endswith(("_KUNIT_TEST", "_KUNIT_TESTS")) or
                                   k.startswith("QCOM_BERYLLIUM_FPC")):
            raise ValueError("unexpected active tests or fingerprint driver")
    for k, v in {"LOCALVERSION": '""', "KUNIT_DEFAULT_FILTER_GLOB": '"listener019"',
                 "KUNIT_DEFAULT_FILTER": '""', "KUNIT_DEFAULT_FILTER_ACTION": '""',
                 "KUNIT_DEFAULT_TIMEOUT": "30"}.items():
        if c.get(k) != v:
            raise ValueError("unexpected " + k)
    if re.search(r"\bkunit[._]", c.get("CMDLINE", "")):
        raise ValueError("embedded KUnit boot command")


if __name__ == "__main__":
    validate(*(Path(p) for p in sys.argv[1:]))
