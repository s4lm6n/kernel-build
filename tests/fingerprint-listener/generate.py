"""Generate static copies in a disposable source overlay."""
from pathlib import Path
from hashlib import sha256
import re

here = Path(__file__).resolve().parent
fw = Path("drivers/firmware/qcom")
out = Path("lib/kunit/listener019.c")
if out.exists() or out.is_symlink() or "listener019.o" not in (out.parent/"Makefile").read_text():
    raise SystemExit("use a fresh overlay.py tree")


def read(path, digest):
    data = path.read_bytes()
    if sha256(data).hexdigest() != digest:
        raise ValueError(path)
    return data.decode()


tee = read(fw/"qseecomtee.c", "fc92c553d5b4ec8bb9d0d79775c3d0068d3466d2fd7c2bf88410e128e26e6486")
scm = read(fw/"qcom_scm.c", "cf19d38580517c1f94517692744bad10dcbbeac992b02f9c79a45303755d4854")
core = read(Path("drivers/tee/tee_core.c"), "05c202fc9945f56a02feca99421c2e67a1c9b7c9f1237aa31ba639c9794f9989")
shm = read(Path("drivers/tee/tee_shm.c"), "a1f0c0864036e1285ad0d8774dde133939e15b05b5f5395096579299d7a642af")
read(fw/"qcom_scm.h", "a2ffa6b65cd32bc840c6ad559ceecafe0b9ea78f27c4ff788dd6936761e2b6b1")


def one(src, pattern):
    found = re.findall(pattern, src, re.S | re.M)
    if len(found) != 1:
        raise ValueError(pattern)
    return found[0]


def edit(s, old, new):
    if s.count(old) != 1:
        raise ValueError(old)
    return s.replace(old, new)


types = [one(tee, "^struct "+n+r" \{.*?^\};") for n in
         "qseecom_tee_supp qseecom_tee qseecom_tee_listener qseecom_tee_session qseecom_tee_context".split()]
types += [one(scm, r"^struct qcom_scm_qseecom_resp \{.*?^\};"),
          one(scm, r"^enum qcom_scm_qseecom_resp_type \{.*?^\};"),
          one(scm, r"^#define QSEE_LOCAL_SLOTS .*?^#define QSEE_LISTENER_REPLY [0-9]+")]
bodies = []
for src, names in [
    (core, "tee_device_put teedev_ctx_release teedev_ctx_put"),
    (shm, "tee_shm_get_va tee_shm_get_from_id tee_shm_release tee_shm_put"),
    (scm, "qsee_listener_slot qsee_overlaps_listener qsee_local_range qsee_local_continue "
          "qsee_local_transaction qcom_scm_qseecom_listener_register qcom_scm_qseecom_listener_unregister"),
    (tee, "fpc_time_only fpc_listener_bit fpc_listener_allowed qseecom_tee_uuid_is_null "
          "qseecom_tee_session_find qseecom_tee_session_add qseecom_tee_listener_service "
          "qseecom_tee_listener_release qseecom_listener_buffer qseecom_listener_publish "
          "qseecom_tee_supp_open_session fpc_detach_receiver fpc_interrupt_receiver "
          "qseecom_tee_supp_recv qseecom_tee_supp_close_session fpc_disconnect"),
]:
    for name in names.split():
        body = one(src, r"^[\w ]+\*?\n?"+name+r"\([^;{}]*\)\n\{.*?^\}")
        if not body.startswith("static "):
            body = "static "+body
        if name == "tee_shm_release":
            # Pool path only. Exclude DMA, dma-buf and dynamic unregister entirely.
            a = body.index("\tif (shm->flags")
            b = body.index("\tteedev_ctx_put")
            call = one(body, r"^\s*teedev->pool->ops->free\(teedev->pool, shm\);")
            body = body[:a] + "\tif (WARN_ON(shm->flags != TEE_SHM_POOL))\n\t\treturn;\n\t"+call.strip()+"\n"+body[b:]
        if name == "qseecom_tee_session_add":
            body = edit(body, "kzalloc_obj(*sess)", "fx->fail_session ? NULL : fx->session")
        if name == "qseecom_tee_supp_open_session":
            body = edit(body, "kzalloc_obj(*listener)", "fx->listener")
        if name == "qseecom_tee_supp_recv":
            body = edit(body, "if (wait_event_interruptible(", "if (bounded_recv(")
        if name == "qseecom_tee_listener_service":
            body = edit(body, "status = left ?", "check(left > 0);\n\t\tstatus = left ?")
            body = edit(body, "wake_up_interruptible(&supp->wq);",
                        "wake_up_interruptible(&supp->wq);\n\tcomplete(&fx->pending);")
        if name == "qseecom_tee_listener_release":
            body = edit(body, "wake_up_all(&supp->wq);",
                        "wake_up_all(&supp->wq);\n\tcomplete(&fx->retiring);")
        bodies.append(body)

code = "\n\n".join(bodies)
for name in ("tee_device_put teedev_ctx_release teedev_ctx_put tee_shm_get_va tee_shm_get_from_id "
             "tee_shm_release tee_shm_put qcom_scm_qseecom_listener_register "
             "qcom_scm_qseecom_listener_unregister").split():
    code = re.sub(r"\b"+name+r"\b", "local_"+name, code)
for name in ("__qcom_scm_qseecom_call qcom_scm_fpc_trial qsee_local_gate qcom_tzmem_alloc "
             "qcom_tzmem_free qcom_tzmem_quarantine qcom_tzmem_validate_range "
             "qseecom_tee_supp_load_app qseecom_tee_app_put kfree dev_err dev_warn_once dev_warn").split():
    code = re.sub(r"\b"+name+r"\b", "fake_"+name.lstrip("_"), code)
template = (here/"listener019.c.in").read_text()
with out.open("x") as f:
    f.write(edit(edit(template, "/* TYPES */", "\n".join(types)), "/* PATHS */", code))
print(len(bodies), "private function bodies")
