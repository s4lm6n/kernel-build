from pathlib import Path
import sys
root=Path(sys.argv[1])
p=root/'src/main/uefimain.c'
s=p.read_text()
for old,new in [
    ('EfiBootManagerRefreshAllBootOption();','/* Preview: do not refresh persistent Boot#### options. */'),
    ('boot_load_drivers();','/* Preview: skip automatic external driver loading. */'),
    ('boot_init_configs();','boot_init_configs();\n\tconfd_set_integer("boot.timeout",-1);'),
    ('xlua_run_confd(L,TAG,"lua.on_post_startup");','/* Preview: skip external startup Lua hooks. */'),
]:
    assert s.count(old)==1, old
    s=s.replace(old,new)
p.write_text(s)
p=root/'src/confd/uefi.c'
s=p.read_text()
old='const char*fn=file?file:def_path;\n\treturn conf_save_file(def_fp,fn);'
assert s.count(old)==1
p.write_text(s.replace(old,'(void)file;\n\t/* Smoke test: keep config changes in RAM only. */\n\treturn 0;'))
