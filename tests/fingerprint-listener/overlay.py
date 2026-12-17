"""Create a new disposable Kbuild tree. Never edit the source target."""
from pathlib import Path
import sys

src = Path.cwd()
dst = Path(sys.argv[1]).resolve()
dst.mkdir()
for rel in (".", "lib", "lib/kunit"):
    (dst/rel).mkdir(exist_ok=True)
    for f in (src/rel).iterdir():
        path = f.relative_to(src)
        if str(path) in (".git", "lib", "lib/kunit"):
            continue
        target = dst/path
        if str(path) == "lib/kunit/Makefile":
            target.write_text(f.read_text()+"\nobj-$(CONFIG_KUNIT) += listener019.o\n")
        else:
            target.symlink_to(f)
