#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Only in the new temporary checkout made by run.sh.
set -euo pipefail
test "$(git rev-parse HEAD)" = 66dd9d192e35c9450b75129c644557e88c1bffad
git diff --cached --quiet
patch=$GITHUB_WORKSPACE/patches/fingerprint-dev.patch
echo "12eb265c1485a5b14474b44c8e0ba62a2f904ca002dfff950db0e0b4273e4ec1  $patch" | sha256sum -c -
apply_delta() {
    git apply --index --whitespace=nowarn "$1"
    test "$(git write-tree)" = "$2"
}
apply_delta "$patch" d400738bde8cb01b4d1ea0557b680925b237049f
git diff --cached --abbrev=9 | sha256sum | grep -q '^1e9c5289faf3ce034345e13f6120245a024ff248d64a56bf0f59386bedf3207d '
apply_delta "$TESTS/ownership.patch" e305378ca48269ed3cf9dc710aeae1d3171ca613
apply_delta "$TESTS/hardening.patch" c2e52814710e94ab993f415de3ae4057fd34d4ac
apply_delta "$TESTS/retirement.patch" c27aab9ba5d7bb7d2d998b95e17712e68b4e8577
sha256sum -c <<'HASHES'
db9597cf62e80c30e477e8d3092c97033b43f82c9e77790c5b2708a7c4e5b771  drivers/firmware/qcom/qsee_lease.h
3c5042534aeaaa3c9558807f15df75c48c3457fd4af251fb6607a78d8eb36d21  drivers/firmware/qcom/qcom_tzmem.c
HASHES
python3 "$TESTS/overlay.py" "$WORK/src"
cd "$WORK/src"
python3 "$TESTS/generate.py"
echo '5ab36aa14f771f466ad84a51a379111707eec64ee134d54ef833d9c2d60499e2  lib/kunit/listener019.c' | sha256sum -c -
