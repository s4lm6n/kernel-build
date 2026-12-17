# SPDX-License-Identifier: GPL-2.0-only
"""Fail closed on the pinned kernel's serial KTAP. Never echo guest text."""
from pathlib import Path
import re
import sys

LIMIT = 8 * 1024 * 1024
CASES = ("disconnect_add", "session_failure", "delayed_shm", "pending_retire",
         "denied_reconnect", "rejected_drop", "uncertain_drop", "transport_drop")
SUITE = "listener019"
COUNTS = "pass:8 fail:0 skip:0 total:8"
EXPECTED = ["KTAP version 1", "1..1", "KTAP version 1", "# Subtest: " + SUITE,
            "# module: " + SUITE, "1..8",
            *(f"ok {i} {name}" for i, name in enumerate(CASES, 1)),
            "# " + SUITE + ": " + COUNTS, "# Totals: " + COUNTS, "ok 1 " + SUITE]
PREFIX = re.compile(r"^<([0-7])>\s*(?:\[\s*\d+\.\d+\]\s*)?(?:\[\s*[TC]\d+\]\s*)?")
BAD = re.compile(
    r"\b(?:WARNING|WARN|BUG|Oops|KASAN|KCSAN|UBSAN|PANIC|timeout|timeouts|timed out|"
    r"soft lockup|hard lockup|hung task|Call trace|cut here|Bail out|SKIPped)\b|"
    r"lockdep:|lockdep (?:is |has been )?(?:disabled|turned off)|"
    r"possible .*locking|circular locking|inconsistent lock|locking correctness|"
    r"held lock freed|scheduling while atomic|unable to handle kernel|"
    r"test should be marked slow|kunit executor:|#\s*(?:skip|todo)\b|"
    r"\bnot\s+ok\b|(?:messages|printk records) dropped|qemu-system-.*:",
    re.I)
RECORD = re.compile(r"^(?:K?TAP\b|\d+\.\.|ok\b|#\s*(?:Subtest|Totals|module|listener019)\b)", re.I)
OFF = "reboot: Power down"


def valid(data):
    if not data or len(data) > LIMIT or not data.endswith(b"\n"):
        return False
    try:
        text = data.decode("utf-8", errors="strict").replace("\r\n", "\n")
    except UnicodeDecodeError:
        return False
    if re.search(r"[\x00-\x08\x0b-\x1f\x7f]", text):
        return False
    pos = 0
    kasan = lockdep = powered = False
    for raw in text.split("\n"):
        if not raw.strip():
            continue
        match = PREFIX.match(raw)
        line = raw[match.end():].strip() if match else raw.strip()
        if powered:
            return False
        if line == OFF:
            if pos != len(EXPECTED) or not match or match[1] != "0":
                return False
            powered = True
            continue
        if match and int(match[1]) <= 4:
            return False
        if line == "KernelAddressSanitizer initialized (generic)" and pos == 0:
            kasan = bool(match and match[1] == "6")
            continue
        if line.startswith("Lock dependency validator: Copyright ") and pos == 0:
            lockdep = bool(match and match[1] == "6")
            continue
        # The fixed boot arguments contain panic=1, not a kernel diagnostic.
        if not pos and line.startswith("Kernel command line: "):
            line = line.replace(" panic=1", "")
        if BAD.search(line):
            return False
        if RECORD.match(line) or 0 < pos < len(EXPECTED):
            if (not match or match[1] != "6" or pos >= len(EXPECTED)
                    or line != EXPECTED[pos]):
                return False
            pos += 1
    return kasan and lockdep and powered and pos == len(EXPECTED)


def main(path):
    try:
        with path.open("rb") as stream:
            passed = valid(stream.read(LIMIT + 1))
    except OSError:
        passed = False
    print("Listener KTAP and shutdown verified" if passed else "Listener KTAP validation failed")
    if passed:
        print("Validated cases " + ", ".join(CASES))
    return 0 if passed else 1


def diagnose(path):
    """Bounded allowlisted observations; never a PASS verdict or raw serial."""
    try:
        with path.open("rb") as stream:
            data = stream.read(LIMIT + 1)
    except OSError:
        print("Diagnostic: serial unavailable")
        return 1
    print("Diagnostic: serial bytes sampled", len(data))
    print("Diagnostic: sample at cap", len(data) >= LIMIT)
    lines = data[:LIMIT].decode("utf-8", errors="replace").splitlines()
    milestones = set()
    outcomes = []
    faults = set()
    for raw in lines:
        line = PREFIX.sub("", raw, count=1).strip()
        for name, pattern in (
            ("kernel entry", r"^Booting Linux on physical CPU"),
            ("kernel banner", r"^Linux version "),
            ("early console", r"^earlycon:|^printk:.*bootconsole.*enabled"),
            ("console handoff", r"^printk:.*bootconsole.*disabled"),
            ("PSCI", r"^psci:"),
            ("architected timer", r"^arch_timer:"),
            ("command line", r"^Kernel command line:"),
            ("KASAN init", r"^KernelAddressSanitizer initialized"),
            ("lockdep init", r"^Lock dependency validator:"),
            ("secondary CPUs", r"^SMP: Total of|^smp: Brought up"),
            ("KTAP header", r"^KTAP version 1$"),
            ("listener suite", r"^# Subtest: listener019$"),
            ("suite result", r"^(?:not )?ok 1 listener019$"),
            ("power down", r"^reboot: Power down$"),
        ):
            if re.search(pattern, line):
                milestones.add(name)
        for i, case in enumerate(CASES, 1):
            if re.fullmatch(r"(?:not )?ok " + str(i) + " " + case, line):
                if len(outcomes) < 16:
                    outcomes.append(("FAIL" if line.startswith("not ") else "PASS", case))
        for name, pattern in (
            ("KASAN", r"BUG: KASAN|KASAN:"),
            ("locking", r"circular locking|lockdep:|locking correctness|held lock freed"),
            ("panic", r"Kernel panic|Oops:|Call trace:"),
            ("warning", r"WARNING:|BUG:"),
            ("timeout", r"timed out|timeout|hung task|lockup"),
            ("QEMU error", r"qemu-system-.*:"),
        ):
            if re.search(pattern, line, re.I):
                faults.add(name)
    print("Diagnostic: milestones", ", ".join(sorted(milestones)) or "none")
    print("Diagnostic: case records", ", ".join(status + " " + case for status, case in outcomes) or "none")
    print("Diagnostic: fault categories", ", ".join(sorted(faults)) or "none observed")
    return 0


def trace_diagnose(path):
    """Optional TCG exception log: report only fixed counters, never raw trace."""
    try:
        with path.open("rb") as stream:
            data = stream.read(LIMIT + 1)
    except OSError:
        print("Trace: unavailable")
        return 1
    capped = len(data) >= LIMIT
    lines = data[:LIMIT].decode("utf-8", errors="replace").splitlines()
    counts = {"exceptions": 0, "IRQ/FIQ": 0, "abort": 0, "undefined": 0,
              "trap": 0, "guest error indications": 0}
    for line in lines:
        if re.search(r"Taking exception", line, re.I):
            counts["exceptions"] += 1
            for label, pattern in (("IRQ/FIQ", r"\b(?:IRQ|FIQ)\b"),
                                   ("abort", r"abort"), ("undefined", r"undefined"),
                                   ("trap", r"trap")):
                if re.search(pattern, line, re.I):
                    counts[label] += 1
        if re.search(r"guest error|invalid (?:read|write|access)|unimplemented", line, re.I):
            counts["guest error indications"] += 1
    print("Trace: bytes sampled", len(data))
    print("Trace: sample at cap", capped)
    for label, count in counts.items():
        print("Trace:", label, count)
    # A saturated trace is incomplete. VM/strict serial verdict still controls success.
    return int(capped)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--diagnose":
        sys.exit(diagnose(Path(sys.argv[2])))
    if len(sys.argv) == 3 and sys.argv[1] == "--trace":
        sys.exit(trace_diagnose(Path(sys.argv[2])))
    sys.exit(main(Path(sys.argv[1])))
