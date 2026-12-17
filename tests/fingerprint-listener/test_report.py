# SPDX-License-Identifier: GPL-2.0-only
"""Offline serial transcripts and an executable stand-in. Never launch QEMU."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

import report

HERE = Path(__file__).resolve().parent
GOOD = """<6>KernelAddressSanitizer initialized (generic)
<6>Lock dependency validator: Copyright (c) 2006 Red Hat, Inc., Ingo Molnar
<6>Kernel command line: earlycon=pl011,mmio32,0x09000000 console=ttyAMA0,115200n8 console_msg_format=syslog loglevel=7 kunit.enable=1 kunit.filter_glob=listener019 kunit_shutdown=poweroff panic_on_warn=1 panic=1
<6>KTAP version 1
<6>1..1
<6>    KTAP version 1
<6>    # Subtest: listener019
<6>    # module: listener019
<6>    1..8
<6>    ok 1 disconnect_add
<6>    ok 2 session_failure
<6>    ok 3 delayed_shm
<6>    ok 4 pending_retire
<6>    ok 5 denied_reconnect
<6>    ok 6 rejected_drop
<6>    ok 7 uncertain_drop
<6>    ok 8 transport_drop
<6># listener019: pass:8 fail:0 skip:0 total:8
<6># Totals: pass:8 fail:0 skip:0 total:8
<6>ok 1 listener019
<0>reboot: Power down
""".encode()


class Reporter(unittest.TestCase):
    def test_exact(self):
        self.assertTrue(report.valid(GOOD))
        cmdline = re.search(r"-append '([^']+)'", (HERE/"run.sh").read_text())[1]
        self.assertIn(("Kernel command line: "+cmdline+"\n").encode(), GOOD)
        self.assertTrue(report.valid(GOOD.replace(b"<6>", b"<6>[ 0.456] ").replace(b"\n", b"\r\n")))
        names = re.findall(r"KUNIT_CASE\((\w+)\)", (HERE/"listener019.c.in").read_text())
        self.assertEqual(tuple(names), report.CASES)

    def test_missing_duplicate(self):
        lines = GOOD.splitlines(keepends=True)
        for i in [0, 1, *range(3, len(lines))]:
            self.assertFalse(report.valid(b"".join(lines[:i]+lines[i+1:])), i)
            if i >= 3:
                self.assertFalse(report.valid(b"".join(lines[:i]+[lines[i]]+lines[i:])), i)
        self.assertFalse(report.valid(GOOD+GOOD))

    def test_wrong_order_number_name_directives(self):
        lines = GOOD.splitlines(keepends=True)
        lines[9], lines[10] = lines[10], lines[9]
        self.assertFalse(report.valid(b"".join(lines)))
        for old, new in [(b"ok 1 ", b"not ok 1 "), (b"1..8", b"1..9"),
                         (b"ok 4", b"ok 04"), (b"listener019", b"wrong"),
                         (b"session_failure", b"other"), (b"skip:0", b"skip:1"),
                         (b"pass:8", b"pass:7"), (b"fail:0", b"fail:1"),
                         (b"ok 1 listener019", b"not ok 1 listener019")]:
            self.assertFalse(report.valid(GOOD.replace(old, new)))
        for i in [*range(9,17),19]:
            for directive in [b" # SKIP", b" # todo", b" # unexpected"]:
                line = GOOD.splitlines()[i]
                self.assertFalse(report.valid(GOOD.replace(line, line+directive)))

    def test_faults(self):
        for tag in [b"WARNING:", b"BUG:", b"KASAN: use-after-free", b"Kernel panic",
                    b"lockdep is turned off", b"possible circular locking dependency",
                    b"try timed out", b"timeout", b"test case cleanup timed out",
                    b"Bail out!", b"Test should be marked slow", b"Oops:", b"Call trace:",
                    b"not ok 1", b"ok 2 extra", b"1..0 # SKIP", b"KTAP version 1"]:
            for sample in (b"<6>"+tag+b"\n"+GOOD, GOOD.replace(b"<0>", b"<6>"+tag+b"\n<0>")):
                self.assertFalse(report.valid(sample), tag)
        for data in [b"", GOOD[:-1], b"\xff\n"+GOOD, GOOD+b"\x00\n", b"<4>generic\n"+GOOD,
                     b"<3>unclassified\n"+GOOD, b"x"*report.LIMIT+GOOD]:
            self.assertFalse(report.valid(data))

    def test_diagnostics(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"serial"
            path.write_bytes(b"<6>Linux version guest-canary\n<6>earlycon: guest-canary\n<6>ok 1 disconnect_add\n<3>BUG: KASAN: guest-canary\n")
            proc = subprocess.run(["python3", str(HERE/"report.py"), "--diagnose", str(path)],
                                  capture_output=True, timeout=5)
            self.assertEqual(proc.returncode, 0)
            self.assertIn(b"kernel banner", proc.stdout)
            self.assertIn(b"early console", proc.stdout)
            self.assertIn(b"PASS disconnect_add", proc.stdout)
            self.assertIn(b"KASAN", proc.stdout)
            self.assertNotIn(b"guest-canary", proc.stdout+proc.stderr)
            path.write_bytes(b"")
            proc = subprocess.run(["python3", str(HERE/"report.py"), "--diagnose", str(path)],
                                  capture_output=True, timeout=5)
            self.assertIn(b"milestones none", proc.stdout)

    def test_trace(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"trace"
            path.write_bytes(b"Taking exception 5 [IRQ] guest-canary\n"
                             b"Taking exception 4 [Data Abort] guest-canary\n")
            proc = subprocess.run(["python3", str(HERE/"report.py"), "--trace", str(path)],
                                  capture_output=True, timeout=5)
            self.assertEqual(proc.returncode, 0)
            self.assertIn(b"Trace: exceptions 2", proc.stdout)
            self.assertIn(b"Trace: IRQ/FIQ 1", proc.stdout)
            self.assertIn(b"Trace: abort 1", proc.stdout)
            self.assertNotIn(b"guest-canary", proc.stdout+proc.stderr)
            path.write_bytes(b"x"*report.LIMIT)
            proc = subprocess.run(["python3", str(HERE/"report.py"), "--trace", str(path)],
                                  capture_output=True, timeout=5)
            self.assertEqual(proc.returncode, 1)
            self.assertIn(b"sample at cap True", proc.stdout)
            path.unlink()
            self.assertEqual(subprocess.run(["python3", str(HERE/"report.py"), "--trace", str(path)],
                                             capture_output=True, timeout=5).returncode, 1)

    def test_wrapper(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for command in ("bash", "cat", "python3", "timeout", "tee"):
                (root/command).symlink_to(shutil.which(command))
            (root/"image-bundle").mkdir()
            (root/"image-bundle"/"Image").write_bytes(b"stub")
            vm = root/"qemu-system-aarch64"
            vm.write_text('''#!/bin/sh
while [ "$#" -gt 0 ]; do
    if [ "$1" = "-D" ]; then
        shift
        printf '%s\\n' 'Taking exception 5 [IRQ] guest-canary' > "$1"
    fi
    shift
done
cat sample
exit "$STUB_STATUS"
''')
            vm.chmod(0o700)
            summary = root/"summary"
            for status, sample, want in [(0, GOOD, 0), (0, b"guest-canary\n", 1),
                                         (124, GOOD, 124), (137, GOOD, 137), (43, b"", 43)]:
                (root/"sample").write_bytes(sample)
                env = dict(os.environ, PATH=tmp, WORK=tmp,
                           TESTS=str(HERE), GITHUB_STEP_SUMMARY=str(summary), STUB_STATUS=str(status), BOOT_TRACE="false")
                proc = subprocess.run(["bash", str(HERE/"run.sh"), "exec"], env=env,
                                      capture_output=True, timeout=12)
                self.assertEqual(proc.returncode, want, proc.stderr)
                self.assertNotIn(b"guest-canary", proc.stdout+proc.stderr+summary.read_bytes())
            (root/"sample").write_bytes(GOOD)
            env.update(BOOT_TRACE="true", STUB_STATUS="0")
            proc = subprocess.run(["bash", str(HERE/"run.sh"), "exec"], env=env,
                                  capture_output=True, timeout=12)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn(b"Trace: exceptions 1", proc.stdout)
            self.assertNotIn(b"guest-canary", proc.stdout+proc.stderr+summary.read_bytes())
            env["BOOT_TRACE"] = "arbitrary"
            self.assertEqual(subprocess.run(["bash", str(HERE/"run.sh"), "exec"], env=env,
                                             capture_output=True, timeout=12).returncode, 2)


if __name__ == "__main__":
    unittest.main()
