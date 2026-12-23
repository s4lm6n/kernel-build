from pathlib import Path
import sys
root=Path(sys.argv[1])
p=root/'src/main/uefimain.c'
s=p.read_text()
for old,new in [
    ('#include<Library/PcdLib.h>', '#include<Library/PcdLib.h>\n#include<Library/UefiBootServicesTableLib.h>'),
    ('static int post_main(){', 'static void stage(CHAR16 *msg){\n\tif(gST && gST->ConOut)gST->ConOut->OutputString(gST->ConOut,msg);\n\tif(gBS)gBS->Stall(250000);\n}\n\nstatic int post_main(){'),
    ('REPORT_STATUS_CODE(EFI_PROGRESS_CODE,(EFI_SOFTWARE_DXE_BS_DRIVER|EFI_SW_PC_USER_SETUP));','stage(L"SI 1: UefiMain entered\\r\\n");'),
    ('EfiBootManagerConnectAll();','/* U-Boot already exposes its boot disks. Do not probe extra devices. */'),
    ('errno=0;','stage(L"SI 2: before setjmp\\r\\n");\n\terrno=0;'),
    ('logger_set_console(PcdGetBool(PcdLoggerdUseConsole));','stage(L"SI 3: post_main\\r\\n");\n\tlogger_set_console(PcdGetBool(PcdLoggerdUseConsole));'),
    ('confd_init();','stage(L"SI 4: config init\\r\\n");\n\tconfd_init();'),
    ('logger_init();','stage(L"SI 5: logger init\\r\\n");\n\tlogger_init();'),
    ('if((r=gui_pre_init())!=0)return r;','stage(L"SI 6: GUI pre-init\\r\\n");\n\tif((r=gui_pre_init())!=0)return r;'),
    ('if((r=gui_screen_init())!=0)return r;','stage(L"SI 7: GUI screen init\\r\\n");\n\tif((r=gui_screen_init())!=0)return r;'),
    ('gui_splash_draw();','stage(L"SI 8: splash draw\\r\\n");\n\tgui_splash_draw();'),
    ('\tuefi_dump_info();','/* Skip optional firmware table dumps during compatibility test. */'),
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
