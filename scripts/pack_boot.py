#!/usr/bin/env python3
"""Pack the Pocketblue SDM845 legacy Android boot image (v0, kernel only)."""

import hashlib
import struct
import sys
from pathlib import Path

PAGE = 4096
HEADER = struct.Struct("<8s10I16s512s32s1024s")

def pad(data):
    return data + b"\0" * (-len(data) % PAGE)

def make_image(kernel):
    # Android boot image v0 hashes kernel, ramdisk and second plus their LE sizes.
    digest = hashlib.sha1(kernel + struct.pack("<III", len(kernel), 0, 0)).digest()
    header = HEADER.pack(
        b"ANDROID!", len(kernel), 0x8000, 0, 0x1000000,
        0, 0xf00000, 0x100, PAGE, 0, 0,
        b"", b"", digest, b"",
    )
    return pad(header) + pad(kernel)

def verify(image, kernel):
    values = HEADER.unpack_from(image)
    assert values[0] == b"ANDROID!"
    assert values[1:11] == (len(kernel), 0x8000, 0, 0x1000000,
                            0, 0xf00000, 0x100, PAGE, 0, 0)
    assert values[13][:20] == hashlib.sha1(
        kernel + struct.pack("<III", len(kernel), 0, 0)).digest()
    assert image[PAGE:PAGE + len(kernel)] == kernel
    assert len(image) == PAGE + len(pad(kernel))
    assert not any(image[HEADER.size:PAGE])
    assert not any(image[PAGE + len(kernel):])
    # Payload must contain gzip U-Boot followed by an EBBG flattened DTB.
    import zlib
    stream = zlib.decompressobj(16 + zlib.MAX_WBITS)
    assert stream.decompress(kernel) and stream.eof
    dtb = stream.unused_data
    assert len(dtb) >= 40 and dtb[:4] == b"\xd0\x0d\xfe\xed"
    assert struct.unpack_from(">I", dtb, 4)[0] <= len(dtb)

if __name__ == "__main__":
    kernel = Path(sys.argv[1]).read_bytes()
    image = make_image(kernel)
    verify(image, kernel)
    Path(sys.argv[2]).write_bytes(image)
    print("PASS: Android boot image v0 header, SHA-1, alignment and gzip+DTB payload")
