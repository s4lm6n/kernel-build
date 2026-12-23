#!/usr/bin/env python3
"""Bound the upstream SPMI observer read wait so missing FG access cannot hang UI."""
from pathlib import Path
import sys
p = Path(sys.argv[1]) / "drivers/spmi/spmi-msm.c"
s = p.read_text()
old = """\t/* Wait till CMD DONE status */
\treg = 0;
\twhile (!reg) {
\t\treg = readl(priv->spmi_obs + ch_offset + SPMI_REG_STATUS);
\t}"""
new = """\t/* Bound observer reads, including inaccessible PMI8998 peripherals. */
\tif (readl_poll_timeout(priv->spmi_obs + ch_offset + SPMI_REG_STATUS,
\t\t\t       reg, reg != 0, 10000))
\t\treturn -ETIMEDOUT;"""
assert s.count(old) == 1
s = s.replace(old, new).replace("#include <spmi/spmi.h>", "#include <spmi/spmi.h>\n#include <linux/iopoll.h>")
p.write_text(s)
