# SPDX-License-Identifier: GPL-2.0-only
"""Offline provenance, image integrity and reuse policy fixtures."""
from copy import deepcopy
from pathlib import Path
import tempfile
import unittest

import artifact

SHA = "a" * 40
IDENT = artifact.identity("12", "2", SHA, "b" * 64)
CFG = "".join("CONFIG_" + sym + "=y\n" for sym in """
ARM64 64BIT SMP MMU ARM64_4K_PAGES ARM64_VA_BITS_48
PRINTK BUG TTY ARM_AMBA SERIAL_AMBA_PL011 SERIAL_AMBA_PL011_CONSOLE SERIAL_EARLYCON
OF OF_EARLY_FLATTREE OF_IRQ ARM_ARCH_TIMER ARM_GIC_V3 ARM_PSCI_FW
KUNIT KUNIT_DEFAULT_ENABLED KUNIT_AUTORUN_ENABLED DEBUG_KERNEL
PROVE_LOCKING DEBUG_LOCK_ALLOC DEBUG_ATOMIC_SLEEP LOCKDEP STACKTRACE
SYSFS KASAN KASAN_GENERIC KASAN_OUTLINE
""".split()) + """CONFIG_NR_CPUS=4
CONFIG_CMDLINE=""
CONFIG_KUNIT_DEFAULT_TIMEOUT=30
CONFIG_KUNIT_DEFAULT_FILTER_GLOB=""
CONFIG_KUNIT_DEFAULT_FILTER=""
CONFIG_KUNIT_DEFAULT_FILTER_ACTION=""
"""
IMAGE = b"\0" * 56 + b"ARM\x64" + b"\0" * 4 + b"fixture"


class Bundle(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        root = Path(self.temp.name)
        self.image, self.cfg, self.bundle = root / "Image", root / ".config", root / "bundle"
        self.image.write_bytes(IMAGE)
        self.cfg.write_text(CFG)

    def pack(self):
        artifact.seal(self.bundle, self.image, self.cfg, IDENT)

    def test_round_trip(self):
        self.pack()
        artifact.verify(self.bundle, IDENT)
        self.assertEqual((self.bundle / "Image").read_bytes(), IMAGE)
        self.assertEqual((self.bundle / "kernel.config").read_text(), CFG)

    def test_corruption_and_binding(self):
        self.pack()
        for key, value in (("commit", "c"*40), ("manifest_sha256", "d"*64),
                           ("run_id", 34), ("run_attempt", 1)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                artifact.verify(self.bundle, dict(IDENT, **{key: value}))
        for name, mutation in (("Image", IMAGE+b"changed"), ("kernel.config", CFG.encode()+b"# comment\n"),
                               ("provenance.json", b"{}\n")):
            path = self.bundle / name
            original = path.read_bytes()
            path.write_bytes(mutation)
            with self.subTest(name=name), self.assertRaises(ValueError):
                artifact.verify(self.bundle, IDENT)
            path.write_bytes(original)
        artifact.verify(self.bundle, IDENT)

    def test_bad_config(self):
        for changed in (CFG.replace("CONFIG_KASAN=y", "# CONFIG_KASAN is not set"),
                        CFG.replace("CONFIG_LOCKDEP=y", "# CONFIG_LOCKDEP is not set"),
                        CFG.replace("CONFIG_SERIAL_EARLYCON=y", "# CONFIG_SERIAL_EARLYCON is not set"),
                        CFG+"CONFIG_QCOM_SCM=y\n", CFG+"CONFIG_TEE=y\n"):
            self.cfg.write_text(changed)
            with self.assertRaises(ValueError):
                self.pack()

    def test_bad_type_and_extra(self):
        self.pack()
        extra = self.bundle/"extra"
        extra.write_bytes(b"unexpected")
        with self.assertRaises(ValueError):
            artifact.verify(self.bundle, IDENT)
        extra.unlink()
        path = self.bundle/"Image"
        path.unlink()
        path.symlink_to(self.image)
        with self.assertRaises(ValueError):
            artifact.verify(self.bundle, IDENT)

    def test_wrong_image_and_size(self):
        self.image.write_bytes(b"wrong architecture")
        with self.assertRaises(ValueError):
            self.pack()
        self.image.write_bytes(IMAGE)
        with self.image.open("r+b") as stream:
            stream.truncate(artifact.MAX_IMAGE + 1)
        with self.assertRaises(ValueError):
            self.pack()


def run(run_id):
    return {"id": run_id, "event": "workflow_dispatch", "head_branch": "main",
            "head_sha": SHA, "path": artifact.WORKFLOW, "workflow_id": 9,
            "repository": {"full_name": artifact.REPO},
            "head_repository": {"full_name": artifact.REPO},
            "status": "completed", "conclusion": "failure", "run_attempt": 2}


class Selection(unittest.TestCase):
    def setUp(self):
        self.responses = {
            "/actions/runs/12": run(12),
            "/actions/runs/13": run(13),
            "/actions/runs/12/attempts/2/jobs?per_page=100": {
                "total_count": 1, "jobs": [{"name": "listener", "status": "completed",
                    "steps": [{"name": name, "status": "completed", "conclusion": "success"}
                              for name in artifact.BUILD_STEPS]}]},
            "/actions/runs/12/artifacts?per_page=100": {
                "total_count": 1, "artifacts": [{"id": 77, "name": "listener019-arm64-image-2",
                                              "size_in_bytes": 2000, "expired": False}]},
        }

    def choose(self):
        return artifact.choose(self.responses.__getitem__, "12", "13", SHA)

    def test_completed_failed_boot_reusable(self):
        self.assertEqual(self.choose(), {"artifact_id": 77, "run_id": 12, "run_attempt": 2})
        self.responses["/actions/runs/12"]["conclusion"] = "success"
        self.assertEqual(self.choose()["artifact_id"], 77)

    def test_reject_wrong_origin(self):
        past = self.responses["/actions/runs/12"]
        original = deepcopy(past)
        for key, value in (("head_sha", "c"*40), ("head_branch", "test"), ("event", "push"),
                           ("workflow_id", 8), ("path", "other.yml"), ("status", "in_progress"),
                           ("conclusion", "cancelled"), ("repository", {"full_name": "other/repo"}),
                           ("head_repository", {"full_name": "other/repo"})):
            with self.subTest(key=key), self.assertRaises(ValueError):
                past.update(original)
                past[key] = value
                self.choose()
        for invalid in ("", "0", "012", "../12", "12\n", "9999999999999999", "13"):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                artifact.choose(self.responses.__getitem__, invalid, "13", SHA)

    def test_reject_skipped_or_failed_build(self):
        job = self.responses["/actions/runs/12/attempts/2/jobs?per_page=100"]["jobs"][0]
        old = deepcopy(job)
        for index in range(len(artifact.BUILD_STEPS)):
            for conclusion in ("skipped", "failure"):
                job.update(deepcopy(old))
                job["steps"][index]["conclusion"] = conclusion
                with self.subTest(index=index, conclusion=conclusion), self.assertRaises(ValueError):
                    self.choose()
        job["steps"] = []
        with self.assertRaises(ValueError):
            self.choose()

    def test_reject_wrong_artifact(self):
        response = self.responses["/actions/runs/12/artifacts?per_page=100"]
        original = deepcopy(response)
        for key, value in (("expired", True), ("size_in_bytes", artifact.MAX_ARCHIVE+1),
                           ("name", "listener019-arm64-image-1"), ("id", 0)):
            response.update(deepcopy(original))
            response["artifacts"][0][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.choose()
        response.update(deepcopy(original))
        response["total_count"] = 2
        with self.assertRaises(ValueError):
            self.choose()
        response["artifacts"] *= 2
        with self.assertRaises(ValueError):
            self.choose()


if __name__ == "__main__":
    unittest.main()
