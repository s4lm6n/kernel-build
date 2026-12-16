# SPDX-License-Identifier: GPL-2.0-only
"""Synthetic KTAP fixtures. No guest, kernel or network is used."""
import contextlib
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import report

HERE = Path(__file__).resolve().parent
NAMES = """competing_clients recycled_id pinned_drain failed_put uncertain_put
uncertain_work acquisition_failure parallel_acquire parallel_drain
parallel_failure parallel_quarantine""".split()
LINES = [
    "KTAP version 1", "1..1", "    KTAP version 1",
    "    # Subtest: synthetic-lifecycle", "    1..11",
    *(f"    ok {i} {name}" for i, name in enumerate(NAMES, 1)),
    "# Totals: pass:11 fail:0 skip:0 total:11",
    "ok 1 synthetic-lifecycle",
]


class ReportTests(unittest.TestCase):
    def check(self, lines, expected=1, prefix=""):
        log = "guest-canary\n" + "".join(prefix + line + "\r\n" for line in lines)
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            self.assertEqual(report.report(log), expected)
        self.assertNotIn("guest-canary", output.getvalue())
        return output.getvalue()

    def test_success(self):
        for prefix in ("", "[    0.012345] ", "[   12.345678][   T23] "):
            with self.subTest(prefix=prefix):
                self.assertIn("ok 11 parallel_quarantine", self.check(LINES, 0, prefix))

    def test_failure(self):
        lines = LINES.copy()
        lines[5] = "    not ok 1 competing_clients"
        lines[-1] = "not ok 1 synthetic-lifecycle"
        lines.insert(5, "    # guest-canary")
        self.assertIn("not ok 1 competing_clients", self.check(lines))

    def test_skip(self):
        for status in ("ok", "not ok"):
            lines = LINES.copy()
            lines[5] = f"    {status} 1 competing_clients # SKIP guest-canary"
            self.assertIn("# SKIP", self.check(lines))

    def test_structure(self):
        for lines in (LINES[:6] + LINES[5:], LINES[:5] + LINES[6:],
                      LINES[:5] + LINES[6:7] + LINES[5:6] + LINES[7:],
                      LINES + LINES[-1:], LINES[1:], LINES[:2] + LINES[3:],
                      LINES[:4] + ["    1..10"] + LINES[5:],
                      LINES[:-1] + ["ok 2 synthetic-lifecycle"]):
            self.check(lines)

    def test_faults(self):
        for marker in report.FAULTS:
            self.check(LINES + [marker + " guest-canary"])

    def test_truncation(self):
        for end in range(len(LINES)):
            self.check(LINES[:end])
        self.check(LINES[:-1] + ["ok 1 synthetic-life"])

    def test_runner_status(self):
        # Simulate kunit.py exits, including an absent or incomplete log.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            stub = root / "tools/testing/kunit/kunit.py"
            stub.parent.mkdir(parents=True)
            summary = root / "summary"
            env = dict(os.environ, SRC=directory, OUT=directory, TESTS=str(HERE),
                       GITHUB_STEP_SUMMARY=str(summary))
            for rc, lines, expected in [(37, None, 37), (124, LINES[:3], 124),
                                        (2, LINES, 2), (0, LINES[:-1], 1), (0, LINES, 0)]:
                stub.write_text(f"print('guest-canary')\nraise SystemExit({rc})\n")
                if lines is not None:
                    (root / "test.log").write_text("\n".join(lines))
                result = subprocess.run(["bash", HERE / "run.sh", "exec"], env=env,
                                        capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, expected)
                self.assertNotIn("guest-canary", summary.read_text() + result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
