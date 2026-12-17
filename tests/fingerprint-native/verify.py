# SPDX-License-Identifier: GPL-2.0-only
"""Fail closed on unexpected external symbols in the native mock object."""
import re
import subprocess
from pathlib import Path
import sys

CASES = ("disconnect_add", "session_failure", "delayed_shm", "pending_retire",
         "denied_reconnect", "rejected_drop", "uncertain_drop", "transport_drop")
# A native config can introduce additional compiler/debugging helper calls.
# Unknown symbols block packaging until independently reviewed.
EXACT = set("""__stack_chk_fail __stack_chk_guard __warn_printk warn_slowpath_fmt
    _printk printk _mcount mcount __fentry__ __sanitizer_cov_trace_pc
    __dynamic_pr_debug __dynamic_pr_debug_call __cond_resched __might_sleep
    __might_resched __might_fault debug_locks lock_is_held_type lock_acquire
    lock_release __lock_acquire lockdep_rcu_suspicious
    mutex_lock mutex_lock_nested mutex_unlock mutex_trylock __mutex_init
    __mutex_lock_slowpath __mutex_lock_interruptible_slowpath
    complete complete_all completion_done wait_for_completion_timeout
    __init_waitqueue_head prepare_to_wait_event finish_wait __wake_up
    schedule schedule_timeout schedule_timeout_interruptible wake_up_process
    kthread_create_on_node kthread_stop_put kthread_stop __put_task_struct
    put_task_struct_rcu_user refcount_warn_saturate
    idr_alloc idr_find idr_remove idr_destroy idr_is_empty
    radix_tree_empty radix_tree_lookup __radix_tree_lookup
    radix_tree_delete radix_tree_tagged xa_load xa_empty
    jiffies __msecs_to_jiffies msecs_to_jiffies memchr_inv memcpy memset memcmp
    memmove __memcpy __memset __memmove __arch_copy_from_user
    __list_add_valid_or_report __list_del_entry_valid_or_report
    __list_add_valid __list_del_entry_valid __rcu_read_lock __rcu_read_unlock
    rcu_read_lock rcu_read_unlock rcu_is_watching __local_bh_enable_ip
    preempt_count_add preempt_count_sub __preempt_count_add __preempt_count_sub
    _raw_spin_lock _raw_spin_unlock _raw_spin_lock_irqsave _raw_spin_unlock_irqrestore
    _raw_spin_lock_irq _raw_spin_unlock_irq _raw_spin_lock_bh _raw_spin_unlock_bh
    __kasan_check_read __kasan_check_write kasan_check_read kasan_check_write
    __tsan_func_entry __tsan_func_exit __hwasan_tag_mismatch
    __pi_memcpy __pi_memset __read_once_size
""".split())
PREFIX = re.compile(r"^(?:__asan_[A-Za-z0-9_]+|__ubsan_handle_[A-Za-z0-9_]+|"
                    r"(?:__)?kunit_[A-Za-z0-9_]+|__aarch64_(?:ldadd|cas|swp)[A-Za-z0-9_]+)$")
FORBIDDEN = re.compile(r"scm|tzmem|qsee|(?:^|_)tee(?:_|$)|(?:^|_)teedev_|"
                       r"smccc|\b[sh]mc\b|dma|firmware|fpc|platform_device|device_(?:add|register)|"
                       r"gpio|regulator|regmap|iommu|spi_|i2c_|clk_", re.I)


def validate_undefined(symbols):
    symbols = set(symbols)
    for sym in sorted(symbols):
        if FORBIDDEN.search(sym) or (sym not in EXACT and not PREFIX.fullmatch(sym)):
            raise ValueError("unreviewed native mock external symbol: " + sym)
    if "lock_is_held_type" not in symbols or not any(s.startswith("__asan_") for s in symbols):
        raise ValueError("mock lacks lockdep or KASAN instrumentation")


def output(*args):
    return subprocess.check_output(args, text=True)


def verify(obj):
    if "AArch64" not in output("readelf", "-h", str(obj)):
        raise ValueError("not an AArch64 object")
    undef = [line.split()[-1] for line in output("nm", "-u", str(obj)).splitlines() if line.strip()]
    validate_undefined(undef)
    defined = {}
    for line in output("nm", "--defined-only", str(obj)).splitlines():
        parts = line.split()
        if len(parts) == 3:
            defined[parts[-1]] = parts[-2]
    for case in CASES:
        if defined.get(case) != "t":
            raise ValueError("missing private test " + case)
    # Real firmware instructions must not be present in this translation unit.
    if re.search(r"^\s*[0-9a-f]+:\s+[0-9a-f]+\s+(?:smc|hvc)\b",
                 output("objdump", "-d", str(obj)), re.M | re.I):
        raise ValueError("secure-call instruction in mock")
    print("Eight private case symbols, KASAN/lockdep and strict external allowlist verified")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
