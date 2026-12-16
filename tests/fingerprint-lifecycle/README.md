<!-- SPDX-License-Identifier: GPL-2.0-only -->
# Synthetic lifecycle KUnit

Manual main-branch run only. The workflow builds a disposable ARM64 guest
with one added suite under lib/kunit. It uses no board patch or device
interface. No package, kernel image or guest log is published.

One static registry protects one synthetic slot. Callers hold a live kref
through acquisition. The registry holds one more through drain and final
release. Only the registry mutex guards transitions. Mock calls and final
reference drops run unlocked in sleepable context. Failed or uncertain
release retains ownership. Fixture teardown discards only a simulated world.

Seven serial cases cover lifecycle rules. Four cases use two bound kernel
threads. One races acquisition. Three hold work across drain, check that
new admission and early release fail, then finish work before the final
successful, failed or uncertain release. A shared gate starts both CPUs.
Completions order the work and drain assertions. Five-second waits, explicit
task references and joins keep worker data alive on setup failure or timeout.
No fatal assertion runs with workers live. The external guest timeout is
the backstop for a kernel deadlock. Both CPUs must be online.

The build uses two jobs and a 30-minute limit. The guest uses QEMU virt,
two CPUs and 1 GiB RAM. The runner enforces a 120-second test limit.
The summary reports allowlisted KTAP, phase durations, diagnostic counts
and compiler cache statistics. Only a bounded compiler cache persists.
The cache prefix fixes kernel, toolchain and configuration. A hash of C,
headers, Makefile and kunitconfig lets changed suites save a new immutable
entry after restoring compatible objects. No cache hit rate is assumed.

Review the run summary for all eleven cases. Missing, duplicate, reordered,
skipped or failed cases fail validation. A guest pass would only exercise
these synthetic transitions. It cannot establish device or firmware safety.


Run `python3 -B -m unittest test_report` here for synthetic log fixtures only.
The reporter checks the two KTAP plans, ordered results and suite verdict.
It rejects logs above 8 MiB. Only the first 8 MiB of runner diagnostics are
counted. Report processing has a separate 10-second limit. Runner failure
takes precedence over report failure, including on timeout.
