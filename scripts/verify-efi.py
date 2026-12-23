import struct
import sys
from pathlib import Path
p=Path(sys.argv[1]); b=p.read_bytes()
assert len(b)>512 and b[:2]==b'MZ', 'missing DOS header'
pe=struct.unpack_from('<I',b,0x3c)[0]
assert b[pe:pe+4]==b'PE\0\0', 'missing PE signature'
machine,sections=struct.unpack_from('<HH',b,pe+4)
assert machine==0xAA64 and sections>0, 'not AArch64 PE'
opt=pe+24
assert struct.unpack_from('<H',b,opt)[0]==0x20B, 'not PE32+'
entry=struct.unpack_from('<I',b,opt+16)[0]
assert entry, 'missing entry point'
assert struct.unpack_from('<H',b,opt+68)[0]==10, 'not EFI application'
print(f'PASS: AArch64 PE32+ EFI application, entry RVA 0x{entry:x}, {len(b)} bytes')
