# SPDX-License-Identifier: GPL-2.0-only
"""Copy only the reviewed mock suite and minimal pure types into a stock tree."""
import hashlib
from pathlib import Path
import re
import sys

HASHES = {
    "generated": "5ab36aa14f771f466ad84a51a379111707eec64ee134d54ef833d9c2d60499e2",
    "drivers/firmware/qcom/qcom_scm.h": "a2ffa6b65cd32bc840c6ad559ceecafe0b9ea78f27c4ff788dd6936761e2b6b1",
    "drivers/firmware/qcom/qsee_lease.h": "db9597cf62e80c30e477e8d3092c97033b43f82c9e77790c5b2708a7c4e5b771",
    "include/linux/firmware/qcom/qcom_scm.h": "df3732fc5daeaabb789be9c5635d774a5f3250a8cd239b84a4df43cac2bc3bfd",
}
OLD = '''#include <linux/firmware/qcom/qcom_scm.h>
#include "../../drivers/firmware/qcom/qcom_scm.h"
#include "../../drivers/firmware/qcom/qsee_lease.h"

#if IS_ENABLED(CONFIG_QCOM_SCM) || IS_ENABLED(CONFIG_TEE) || !IS_BUILTIN(CONFIG_KUNIT)
#error "Use the isolated built-in KUnit config"
#endif'''
NEW = '''#include "listener021_types.h"

#if !IS_BUILTIN(CONFIG_KUNIT) || !IS_ENABLED(CONFIG_ARCH_QCOM) || \\
    !IS_ENABLED(CONFIG_KASAN_GENERIC) || !IS_ENABLED(CONFIG_LOCKDEP) || \\
    IS_ENABLED(CONFIG_KUNIT_AUTORUN_ENABLED)
#error "Use the opt-in native mock KUnit config"
#endif'''


def checked(path, key):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != HASHES[key]:
        raise ValueError("input hash mismatch: " + key)
    return data.decode()


def one(src, pattern):
    found = re.findall(pattern, src, re.S | re.M)
    if len(found) != 1:
        raise ValueError("missing or duplicate private definition")
    return found[0]


def definitions(extract):
    h = checked(extract/"drivers/firmware/qcom/qcom_scm.h", "drivers/firmware/qcom/qcom_scm.h")
    pub = checked(extract/"include/linux/firmware/qcom/qcom_scm.h", "include/linux/firmware/qcom/qcom_scm.h")
    lease = checked(extract/"drivers/firmware/qcom/qsee_lease.h", "drivers/firmware/qcom/qsee_lease.h")
    # Only data types, macro arithmetic and the two pure inline helpers.
    # No real SCM/TEE APIs or production headers are copied.
    chunks = [one(h, r"^#define MAX_QCOM_SCM_ARGS 10$"),
              one(h, r"^enum qcom_scm_arg_types {.*?^};"),
              one(h, r"^#define QCOM_SCM_ARGS_IMPL.*?^#define QCOM_SCM_ARGS\(\.\.\.\).*?$"),
              one(h, r"^struct qcom_scm_desc {.*?^};"),
              one(h, r"^enum qcom_scm_qseecom_result {.*?^};"),
              one(h, r"^enum qcom_scm_qseecom_tz_owner {.*?^};"),
              one(h, r"^static inline bool qcom_scm_qseecom_result_uncertain\(.*?^}"),
              one(pub, r"^enum qcom_scm_qseecom_listener_status {.*?^};"),
              one(pub, r"^struct qcom_scm_qseecom_listener {.*?^};"),
              one(lease, r"^static inline bool qsee_span32\(.*?^}")]
    return ("/* SPDX-License-Identifier: GPL-2.0-only */\n"
            "/* Private mock definitions extracted from reviewed source. */\n"
            "#ifndef LISTENER021_TYPES_H\n#define LISTENER021_TYPES_H\n"
            "#include <linux/types.h>\n#include <linux/list.h>\n\n" +
            "\n\n".join(chunks) + "\n#endif\n")


def adapt(extract, generated, native):
    data = checked(generated, "generated")
    if data.count(OLD) != 1:
        raise ValueError("unexpected fixture prologue")
    out = native/"lib/kunit"
    c, h, mk = out/"listener019.c", out/"listener021_types.h", out/"Makefile"
    if c.exists() or c.is_symlink() or h.exists() or h.is_symlink() or "listener019.o" in mk.read_text():
        raise ValueError("native tree not fresh")
    native_c = data.replace(OLD, NEW)
    if native_c.replace(NEW, OLD) != data:
        raise ValueError("changed test bodies")
    h.write_text(definitions(extract))
    c.write_text(native_c)
    with mk.open("a") as f:
        f.write("\nobj-$(CONFIG_KUNIT) += listener019.o\n")


if __name__ == "__main__":
    adapt(*(Path(p) for p in sys.argv[1:]))
