# SPDX-License-Identifier: GPL-2.0-only
"""Inspect Debian archives without installing or executing maintainer scripts."""
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import tarfile

SUFFIX = re.compile(r"^[a-z0-9.+-]+-sdm845-fpc-test-[1-9][0-9]*-[1-9][0-9]*$")


def release_ok(release):
    return len(release) <= 64 and bool(SUFFIX.fullmatch(release))


def path_allowed(name, release, package):
    if name.startswith("/") or ".." in PurePosixPath(name).parts:
        return False
    p = name.removeprefix("./").rstrip("/")
    roots = (f"lib/modules/{release}", f"usr/lib/modules/{release}",
             f"usr/share/doc/{package}")
    if package.startswith("linux-image-"):
        roots += (f"usr/lib/linux-image-{release}",)
        files = {f"boot/{part}-{release}" for part in ("vmlinuz", "System.map", "config")}
    else:
        roots += (f"usr/src/linux-headers-{release}",)
        files = set()
    return p in files or any(p == r or p.startswith(r+"/") for r in roots)


def field(path, name):
    return subprocess.check_output(["dpkg-deb", "-f", str(path), name], text=True).strip()


def inspect(path, release, kind):
    pkg = f"linux-{kind}-{release}"
    if not release_ok(release) or field(path, "Package") != pkg or field(path, "Architecture") != "arm64":
        raise ValueError("wrong package identity")
    if any(field(path, key) for key in ("Conflicts", "Breaks", "Replaces")):
        raise ValueError("package can replace or conflict with other kernels")
    proc = subprocess.Popen(["dpkg-deb", "--fsys-tarfile", str(path)], stdout=subprocess.PIPE)
    seen = set()
    try:
        with tarfile.open(fileobj=proc.stdout, mode="r|*") as archive:
            for entry in archive:
                name = entry.name.removeprefix("./").rstrip("/")
                if entry.name.startswith("/") or ".." in PurePosixPath(entry.name).parts:
                    raise ValueError("unsafe archive path")
                if entry.isdir():
                    continue
                if not path_allowed(entry.name, release, pkg) or name in seen:
                    raise ValueError("unexpected package file " + name)
                seen.add(name)
                if entry.islnk() and not path_allowed(entry.linkname, release, pkg):
                    raise ValueError("unsafe archive hardlink")
                if entry.issym():
                    # A header build symlink to this release is expected; other
                    # symlinks must resolve within this package's versioned roots.
                    import posixpath
                    dest = (entry.linkname.lstrip("/") if entry.linkname.startswith("/")
                            else posixpath.normpath(posixpath.join(posixpath.dirname(name), entry.linkname)))
                    if not path_allowed(dest, release, pkg):
                        raise ValueError("symlink targets another namespace")
                elif not (entry.isfile() or entry.islnk()):
                    raise ValueError("special archive entry")
    finally:
        proc.stdout.close()
        status = proc.wait()
    if status:
        raise ValueError("package data read failed")
    if kind == "image":
        expected = {f"boot/{part}-{release}" for part in ("vmlinuz", "System.map", "config")}
        expected |= {f"usr/lib/linux-image-{release}/qcom/sdm845-xiaomi-beryllium-{panel}.dtb"
                     for panel in ("ebbg", "tianma")}
        if not expected <= seen or not any(x.endswith("/modules.builtin") for x in seen):
            raise ValueError("missing kernel, config, module metadata or Poco DTBs")
    else:
        if f"usr/src/linux-headers-{release}/Makefile" not in seen:
            raise ValueError("missing headers")
        if not ({f"lib/modules/{release}/build", f"usr/lib/modules/{release}/build"} & seen):
            raise ValueError("missing versioned module build symlink")
    print(pkg + ": arm64, versioned paths and expected contents verified")


if __name__ == "__main__":
    release, image, headers = sys.argv[1:]
    inspect(Path(image), release, "image")
    inspect(Path(headers), release, "headers")
