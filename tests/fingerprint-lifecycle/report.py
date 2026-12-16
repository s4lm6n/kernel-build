# SPDX-License-Identifier: GPL-2.0-only
"""Validate one non-parameterized KTAP suite without printing guest text."""
from pathlib import Path
import re
import sys

LIMIT = 8 * 1024 * 1024
SUITE = "synthetic-lifecycle"
CASES = re.findall(r"KUNIT_CASE\((\w+)\)", Path(__file__).with_name(
    "lifecycle_kunit.c").read_text())
PREFIX = re.compile(r"^(?:<\d+>)?\s*(?:\[\s*\d+\.\d+\]\s*)?(?:\[\s*[TC]\d+\]\s*)?")
RESULT = re.compile(r"(ok|not ok) +(\d+) +(?::?- +)?([\w-]+)(?: +# (.*))?")
FAULTS = ("Kernel panic", "BUG:", "WARNING:", "Oops:", "Bail out!",
          "kunit executor:", "Unable to handle kernel")


def report(log):
    faults = sum(log.count(tag) for tag in FAULTS)
    header = ["KTAP version 1", "1..1", "KTAP version 1",
              "# Subtest: " + SUITE, f"1..{len(CASES)}"]
    expected = header + CASES + [SUITE]
    seen = 0
    failed = bool(faults) or len(CASES) != 11 or len(set(CASES)) != 11
    print(f"Guest fault markers {faults}")
    print("~~~ktap")
    for raw in log.splitlines():
        line = PREFIX.sub("", raw, count=1).strip()
        if not line.startswith(("KTAP version", "# Subtest:", "1..", "ok ", "not ok ")):
            continue
        if seen >= len(expected):
            failed = True
            break
        name = expected[seen]
        if seen < len(header):
            if line != name:
                failed = True
                break
            print(("    " if seen >= 2 else "") + name)
        else:
            match = RESULT.fullmatch(line)
            index = 1 if name == SUITE else seen - len(header) + 1
            if not match or match[2] != str(index) or match[3] != name:
                failed = True
                break
            skip = (match[4] or "").startswith("SKIP")
            failed |= match[1] != "ok" or match[4] is not None
            indent = "" if name == SUITE else "    "
            print(f"{indent}{match[1]} {index} {name}" + (" # SKIP" if skip else ""))
        seen += 1
    print("~~~")
    if seen != len(expected):
        print("Incomplete or malformed KTAP")
        return 1
    return int(failed)


def main(path):
    try:
        with path.open("rb") as stream:
            data = stream.read(LIMIT + 1)
    except OSError:
        print("Guest log unavailable")
        return 1
    if len(data) > LIMIT:
        print("Guest log exceeds reporting limit")
        return 1
    return report(data.decode(errors="replace"))


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1])))
