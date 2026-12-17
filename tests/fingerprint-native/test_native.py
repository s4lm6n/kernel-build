# SPDX-License-Identifier: GPL-2.0-only
"""Offline fail-closed fixtures; no kernel build, firmware or installation."""
from pathlib import Path
import tempfile
import unittest

import config
import native_report as report
import packages
import verify

RELEASE = "7.4.0-rc6-sdm845-fpc-test-12345-1"
GOOD = ("<6>[    0.000000] Linux version "+RELEASE+" (test)\n"
        "<6>KernelAddressSanitizer initialized (generic)\n"
        "<6>Lock dependency validator: Copyright (c) 2006 Red Hat, Inc.\n"
        "<6>Kernel command line: root=UUID=mock kunit.enable=1 kunit.autorun=1 kunit.filter_glob=listener019\n"
        + "\n".join("<6>"+line for line in report.EXPECTED)
        + "\n<6>Run /sbin/init as init process\n").encode()


class Native(unittest.TestCase):
    def test_native_ktap(self):
        self.assertTrue(report.valid(GOOD, RELEASE))
        self.assertTrue(report.valid(GOOD.replace(b"<6>1..8", b"<6>unrelated info\n<6>1..8"), RELEASE))
        for old,new in [(b"ok 1 disconnect_add",b"not ok 1 disconnect_add"),
                        (b"ok 8 transport_drop",b"ok 8 other"),
                        (b"pass:8",b"pass:7"),(b"skip:0",b"skip:1"),
                        (b"kunit.autorun=1",b"kunit.autorun=0"),
                        (b"kunit.filter_glob=listener019",b"kunit.filter_glob=*"),
                        (b"root=UUID=mock",b"kunit_shutdown=poweroff"),
                        (b"KernelAddressSanitizer initialized (generic)",b"missing kasan"),
                        (b"Lock dependency validator: Copyright ",b"missing lockdep ")]:
            self.assertFalse(report.valid(GOOD.replace(old,new), RELEASE))
        self.assertFalse(report.valid(GOOD, "7.4.0-stock"))
        self.assertFalse(report.valid(GOOD+GOOD, RELEASE))
        self.assertFalse(report.valid(GOOD.replace(b"<6>1..8\n", b""), RELEASE))
        self.assertFalse(report.valid(GOOD+b"<3>BUG: KASAN: use-after-free\n", RELEASE))
        self.assertFalse(report.valid(GOOD+b"<4>unrelated hardware warning\n", RELEASE))
        self.assertFalse(report.valid(GOOD[:-1], RELEASE))

    def test_config_gates(self):
        required={k:"y" for k in config.REQUIRED}
        required.update({"QCOM_QSEECOM":"y","QCOMTEE":"m","LOCK_DOWN_KERNEL_FORCE_INTEGRITY":"y",
                         "EFI_ZBOOT":"y","DRM_MSM":"m","LOCALVERSION":'""',
                         "KUNIT_DEFAULT_FILTER_GLOB":'"listener019"', "KUNIT_DEFAULT_FILTER":'""',
                         "KUNIT_DEFAULT_FILTER_ACTION":'""',"KUNIT_DEFAULT_TIMEOUT":"30"})
        with tempfile.TemporaryDirectory() as tmp:
            b,c=Path(tmp)/"base",Path(tmp)/"current"
            def write(path, values):
                path.write_text("".join(f"CONFIG_{k}={v}\n" for k,v in values.items()))
            write(b,required);write(c,required)
            config.validate(b,c)
            for key,value in (("KASAN","n"),("LOCKDEP","n"),("KUNIT_DEFAULT_ENABLED","y"),
                              ("KUNIT_AUTORUN_ENABLED","y"),("QCOM_BERYLLIUM_FPC_TEST","y"),
                              ("KASAN_KUNIT_TEST","m"),("QCOM_QSEECOM","n"),("DRM_MSM","n"),
                              ("LOCK_DOWN_KERNEL_FORCE_INTEGRITY","n"),("CMDLINE",'"kunit_shutdown=poweroff"')):
                write(c,dict(required,**{key:value}))
                with self.subTest(key=key),self.assertRaises(ValueError):
                    config.validate(b,c)

    def test_external_allowlist(self):
        ok={"__asan_load8","lock_is_held_type","mutex_lock","kunit_kmalloc_array","memchr_inv"}
        verify.validate_undefined(ok)
        for sym in ["qcom_scm_qseecom_listener_register","__arm_smccc_smc","tee_shm_put",
                    "dma_alloc_attrs","device_register","gpiod_set_value","unknown_helper"]:
            with self.subTest(sym=sym),self.assertRaises(ValueError):
                verify.validate_undefined(ok|{sym})
        with self.assertRaises(ValueError):
            verify.validate_undefined(ok-{"lock_is_held_type"})

    def test_versioned_package_namespace(self):
        self.assertTrue(packages.release_ok(RELEASE))
        self.assertFalse(packages.release_ok("7.4.0-sdm845"))
        image="linux-image-"+RELEASE
        for p in [f"./boot/vmlinuz-{RELEASE}",f"lib/modules/{RELEASE}/modules.builtin",
                  f"usr/lib/linux-image-{RELEASE}/qcom/sdm845-xiaomi-beryllium-tianma.dtb"]:
            self.assertTrue(packages.path_allowed(p, RELEASE,image))
        for p in ("boot/vmlinuz","boot/grub/grub.cfg","boot/efi/EFI/BOOT/BOOTAA64.EFI",
                  "lib/modules/stock/a.ko","etc/default/grub","/boot/vmlinuz-"+RELEASE,
                  "lib/modules/"+RELEASE+"/../../other"):
            self.assertFalse(packages.path_allowed(p, RELEASE,image))
        self.assertTrue(packages.path_allowed(f"usr/src/linux-headers-{RELEASE}/Makefile",
                                               RELEASE,"linux-headers-"+RELEASE))


if __name__ == "__main__":
    unittest.main()
