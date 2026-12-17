#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
: "${WORK:?}" "${TESTS:?}" "${GITHUB_WORKSPACE:?}" "${GITHUB_RUN_ID:?}" "${GITHUB_RUN_ATTEMPT:?}"
BASE=66dd9d192e35c9450b75129c644557e88c1bffad
oldtests=$GITHUB_WORKSPACE/tests/fingerprint-listener
native=$WORK/linux
release_suffix="-sdm845-fpc-test-$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT"
[[ "$GITHUB_RUN_ID" =~ ^[1-9][0-9]*$ && "$GITHUB_RUN_ATTEMPT" =~ ^[1-9][0-9]*$ ]]
export ARCH=arm64 LOCALVERSION=$release_suffix
export KBUILD_BUILD_USER=kunit KBUILD_BUILD_HOST=sdm845-native KBUILD_BUILD_VERSION=1
export KDEB_SOURCENAME=linux-sdm845-fpc-native
export DEB_BUILD_PROFILES=pkg.linux-sdm845-fpc-native.nokerneldbg
export KDEB_CHANGELOG_DIST=unstable
export PYTHONDONTWRITEBYTECODE=1
jobs=$(nproc)
(( jobs >= 2 ))
if (( jobs > 4 )); then jobs=4; fi

case "$1" in
stage)
    (cd "$GITHUB_WORKSPACE" && sha256sum -c "$TESTS/INPUTS.SHA256SUMS")
    git init -q "$native"
    git -C "$native" fetch -q --no-tags --depth=1 https://github.com/s4lm6n/linux-sdm845.git "$BASE"
    git -C "$native" checkout -q --detach FETCH_HEAD
    test "$(git -C "$native" rev-parse HEAD)" = "$BASE"
    test -z "$(git -C "$native" status --porcelain)"
    git -C "$native" worktree add --detach "$WORK/extract" "$BASE"
    # The production patches never enter the native boot tree.
    (cd "$WORK/extract" && TESTS="$oldtests" bash "$oldtests/stage.sh")
    python3 "$TESTS/adapt.py" "$WORK/extract" "$WORK/src/lib/kunit/listener019.c" "$native"
    cd "$native"
    git add lib/kunit/Makefile lib/kunit/listener019.c lib/kunit/listener021_types.h
    expected=$'lib/kunit/Makefile\nlib/kunit/listener019.c\nlib/kunit/listener021_types.h'
    test "$(git diff --cached --name-only)" = "$expected"
    git diff --quiet
    test -z "$(git ls-files --others --exclude-standard)"
    git diff --cached --check
    sha256sum -c <<'HASHES'
c8690bda4bd2aed3fa6e4375f1032d03ae85a52ff359a82c0a7880cfcff05726  lib/kunit/listener019.c
e6aeca82e952bcbf81a63132b1f98fd345876225c02e97f4c5ae2e35433a12b0  lib/kunit/listener021_types.h
HASHES
    git diff --cached --binary > "$WORK/native-source.diff"
    ;;
build)
    cd "$native"
    test "$(git rev-parse HEAD)" = "$BASE"
    test "$(git diff --cached --name-only)" = $'lib/kunit/Makefile\nlib/kunit/listener019.c\nlib/kunit/listener021_types.h'
    git diff --quiet
    git diff --cached --binary | cmp - "$WORK/native-source.diff"
    make -j"$jobs" sdm845_magi_defconfig
    cp .config "$WORK/base.config"
    scripts/config --disable LOCALVERSION_AUTO --set-str LOCALVERSION '' \
        -e DEBUG_KERNEL -e KUNIT -d KUNIT_DEFAULT_ENABLED -d KUNIT_AUTORUN_ENABLED \
        -d KUNIT_DEBUGFS -d KUNIT_ALL_TESTS -d KUNIT_TEST -d KUNIT_EXAMPLE_TEST -d KUNIT_FAULT_TEST \
        --set-str KUNIT_DEFAULT_FILTER_GLOB listener019 --set-str KUNIT_DEFAULT_FILTER '' \
        --set-str KUNIT_DEFAULT_FILTER_ACTION '' --set-val KUNIT_DEFAULT_TIMEOUT 30 \
        -e KASAN -e KASAN_GENERIC -e KASAN_OUTLINE -d KASAN_KUNIT_TEST \
        -e PROVE_LOCKING -e DEBUG_LOCK_ALLOC -e DEBUG_ATOMIC_SLEEP -e STACKTRACE
    make -j"$jobs" olddefconfig
    python3 "$TESTS/config.py" "$WORK/base.config" .config
    release=$(make -s kernelrelease)
    PYTHONPATH="$TESTS" python3 -c 'import packages,sys; sys.exit(0 if packages.release_ok(sys.argv[1]) else 1)' "$release"
    [[ "$release" == *"$release_suffix" ]]
    printf '%s\n' "$release" > "$WORK/release.txt"
    sha256sum .config > "$WORK/config.sha"
    if ! make -j"$jobs" W=1 lib/kunit/listener019.o > "$WORK/object.log" 2>&1; then
        tail -n 100 "$WORK/object.log"; exit 1
    fi
    if grep -Eqi 'warning:|error:' "$WORK/object.log"; then tail -n 100 "$WORK/object.log"; exit 1; fi
    python3 "$TESTS/verify.py" lib/kunit/listener019.o
    if ! timeout --signal=TERM --kill-after=30s 9000s make -j"$jobs" bindeb-pkg > "$WORK/build.log" 2>&1; then
        tail -n 100 "$WORK/build.log"; exit 1
    fi
    sha256sum -c "$WORK/config.sha"
    python3 "$TESTS/config.py" "$WORK/base.config" .config
    python3 "$TESTS/verify.py" lib/kunit/listener019.o
    test "$(make -s kernelrelease)" = "$release"
    git diff --quiet
    git diff --cached --binary | cmp - "$WORK/native-source.diff"
    nm -g --defined-only vmlinux > "$WORK/global-symbols"
    if grep -Eq ' (qcom_beryllium_fpc[^ ]*|qcom_scm_qseecom_listener_(register|unregister)|qseecom_tee_[^ ]*)$' "$WORK/global-symbols"; then
        echo 'Unexpected production fingerprint code'; exit 1
    fi
    # Only exact release-specific image and headers, never libc-dev or debug debs.
    shopt -s nullglob
    images=("$WORK"/linux-image-"$release"_*_arm64.deb)
    headers=("$WORK"/linux-headers-"$release"_*_arm64.deb)
    test "${#images[@]}" = 1
    test "${#headers[@]}" = 1
    python3 "$TESTS/packages.py" "$release" "${images[0]}" "${headers[0]}"
    mkdir "$WORK/artifacts"
    cp "${images[0]}" "${headers[0]}" "$WORK/artifacts/"
    cp .config "$WORK/artifacts/kernel.config"
    cp "$WORK/base.config" "$WORK/native-source.diff" "$WORK/release.txt" "$WORK/artifacts/"
    {
        echo "Kernel: $release"
        echo "Base: $BASE"
        echo "Workflow: $GITHUB_SHA"
        echo "Run: $GITHUB_RUN_ID/$GITHUB_RUN_ATTEMPT"
        echo "Compiler: $(gcc --version | head -1)"
        echo 'Native production tree: stock; Task 016-018 extraction only.'
        echo 'KUnit explicit opt-in; no hardware fingerprint operations.'
    } > "$WORK/artifacts/build-info.txt"
    (cd "$WORK/artifacts" && sha256sum *.deb kernel.config base.config native-source.diff release.txt build-info.txt > SHA256SUMS)
    echo "Native mock build and package inspection complete; boot not tested."
    ;;
*) exit 2 ;;
esac
