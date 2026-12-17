# SPDX-License-Identifier: GPL-2.0-only
"""Fail closed on a complete raw dmesg from an explicitly opted-in native boot."""
import re
from pathlib import Path
import sys

from verify import CASES
from packages import release_ok

LIMIT = 16 * 1024 * 1024
SUITE = "listener019"
COUNTS = "pass:8 fail:0 skip:0 total:8"
EXPECTED = ["KTAP version 1", "1..1", "KTAP version 1", "# Subtest: "+SUITE,
            "# module: "+SUITE, "1..8", *(f"ok {i} {n}" for i,n in enumerate(CASES, 1)),
            "# "+SUITE+": "+COUNTS, "# Totals: "+COUNTS, "ok 1 "+SUITE]
PREFIX = re.compile(r"^<([0-7])>\s*(?:\[\s*\d+\.\d+\]\s*)?(?:\[\s*[TC]\d+\]\s*)?")
RECORD = re.compile(r"^(?:K?TAP\b|\d+\.\.|(?:not )?ok\b|#\s*(?:Subtest|Totals|module|listener019)\b)", re.I)
FAULT = re.compile(r"\b(?:WARNING|WARN|BUG|Oops|KASAN|KCSAN|UBSAN|PANIC|"
                   r"soft lockup|hard lockup|hung task|Call trace|cut here|Bail out|"
                   r"timed out|timeout|timeouts)\b|lockdep:|lockdep (?:is |has been )?(?:disabled|turned off)|"
                   r"possible .*locking|circular locking|inconsistent lock|locking correctness|"
                   r"held lock freed|scheduling while atomic|unable to handle kernel|"
                   r"test should be marked slow|kunit executor:|#\s*(?:skip|todo)\b|"
                   r"(?:messages|printk records) dropped", re.I)


def valid(data, release):
    if not release_ok(release) or not data or len(data) > LIMIT or not data.endswith(b"\n"):
        return False
    try:
        text = data.decode("utf-8", "strict").replace("\r\n", "\n")
    except UnicodeDecodeError:
        return False
    if re.search(r"[\x00-\x08\x0b-\x1f\x7f]", text):
        return False
    banner = kasan = lockdep = cmd = False
    pos = 0
    for raw in text.splitlines():
        if not raw.strip():
            continue
        prefix = PREFIX.match(raw)
        if not prefix:
            return False
        level, line = int(prefix[1]), raw[prefix.end():].strip()
        # Conservative on real hardware: unrelated boot warnings also require review.
        if level <= 4:
            return False
        if line.startswith("Linux version "):
            if banner or not line.startswith("Linux version "+release+" "):
                return False
            banner = True
        elif line == "KernelAddressSanitizer initialized (generic)":
            if kasan or pos or level != 6:
                return False
            kasan = True
        elif line.startswith("Lock dependency validator: Copyright "):
            if lockdep or pos or level != 6:
                return False
            lockdep = True
        elif line.startswith("Kernel command line: "):
            if cmd or pos:
                return False
            args = line.split(": ", 1)[1].split()
            want = {"kunit.enable=1", "kunit.autorun=1", "kunit.filter_glob=listener019"}
            observed = [a for a in args if a.startswith(("kunit.", "kunit_"))]
            if set(observed) != want or len(observed) != 3:
                return False
            cmd = True
        elif FAULT.search(line):
            return False
        elif RECORD.match(line):
            if level != 6 or pos >= len(EXPECTED) or line != EXPECTED[pos]:
                return False
            if not (banner and kasan and lockdep and cmd):
                return False
            pos += 1
    return banner and kasan and lockdep and cmd and pos == len(EXPECTED)


if __name__ == "__main__":
    try:
        with Path(sys.argv[2]).open("rb") as stream:
            passed = valid(stream.read(LIMIT+1), sys.argv[1])
    except (OSError, IndexError):
        passed = False
    print("Native listener KTAP verified (8/8, complete log, no fault indicators)" if passed
          else "Native listener validation FAILED or incomplete; inspect local boot log")
    sys.exit(0 if passed else 1)
