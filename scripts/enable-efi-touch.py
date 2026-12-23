#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(sys.argv[1])
p=root/'cmd/lvgl-demo.c'
s=p.read_text()
anchor='static void shell_refresh(int force)'
assert s.count(anchor)==1
code=r'''
/* EFI Absolute Pointer, opt-in while launching a binary from the LVGL shell.
 * The EFI app owns touch and screen; the native hardware keys stay available.
 * No polling timer after ExitBootServices, no new PMIC writes. */
#include <efi_loader.h>
static bool efi_touch_session;
static bool efi_touch_ready, efi_touch_armed, efi_touch_pending;
static ulong efi_touch_polled;
static const efi_guid_t efi_touch_guid =
    EFI_GUID(0x8d59d32b,0xc655,0x4ae9,0x9b,0x15,0xf2,0x59,0x04,0x99,0x2a,0x43);
struct phone_abs_mode {
    u64 min_x,min_y,min_z,max_x,max_y,max_z;
    u32 attributes;
};
struct phone_abs_state { u64 x,y,z; u32 buttons; };
struct phone_abs_pointer {
    efi_status_t (EFIAPI *reset)(struct phone_abs_pointer *, bool);
    efi_status_t (EFIAPI *get_state)(struct phone_abs_pointer *, struct phone_abs_state *);
    struct efi_event *wait_for_input;
    struct phone_abs_mode *mode;
};
static struct phone_abs_mode phone_mode = {0,0,0,1079,2245,0,0};
static struct phone_abs_state phone_state;
static struct phone_abs_pointer phone_pointer;

static void efi_touch_poll(void)
{
    int x=0,y=0,sample;
    u32 down;
    if (!efi_touch_session || !shell_chip || efi_touch_pending ||
        get_timer(efi_touch_polled)<25)
        return;
    efi_touch_polled=get_timer(0);
    sample=ft8719_read(shell_chip,&x,&y);
    if(sample==TOUCH_RELEASE)efi_touch_armed=true;
    down=sample==TOUCH_PRESS && efi_touch_armed;
    if(down){
        if(x<0)x=0;
        if(y<0)y=0;
        if(x>1079)x=1079;
        if(y>2245)y=2245;
        if(phone_state.buttons && phone_state.x==x && phone_state.y==y)return;
        phone_state.x=x;phone_state.y=y;
    } else if(!phone_state.buttons)return;
    phone_state.buttons=down;
    efi_touch_pending=true;
}
static efi_status_t EFIAPI phone_abs_reset(struct phone_abs_pointer *this, bool extended)
{
    EFI_ENTRY("%p, %d",this,extended);
    if(this!=&phone_pointer)return EFI_EXIT(EFI_INVALID_PARAMETER);
    efi_touch_armed=false;efi_touch_pending=false;
    phone_state.buttons=0;
    if(phone_pointer.wait_for_input)phone_pointer.wait_for_input->is_signaled=false;
    return EFI_EXIT(EFI_SUCCESS);
}
static efi_status_t EFIAPI phone_abs_get(struct phone_abs_pointer *this, struct phone_abs_state *out)
{
    EFI_ENTRY("%p, %p",this,out);
    if(this!=&phone_pointer || !out)return EFI_EXIT(EFI_INVALID_PARAMETER);
    if(!efi_touch_session)return EFI_EXIT(EFI_NOT_READY);
    efi_touch_poll();
    if(!efi_touch_pending)return EFI_EXIT(EFI_NOT_READY);
    *out=phone_state;
    efi_touch_pending=false;
    if(phone_pointer.wait_for_input)phone_pointer.wait_for_input->is_signaled=false;
    return EFI_EXIT(EFI_SUCCESS);
}
static void EFIAPI phone_abs_wait(struct efi_event *event, void *context)
{
    EFI_ENTRY("%p, %p",event,context);
    efi_touch_poll();
    if(efi_touch_session && efi_touch_pending)efi_signal_event(event);
    EFI_EXIT(EFI_SUCCESS);
}
void lvgl_efi_touch_register(void)
{
    efi_status_t ret;
    efi_handle_t handle;
    const char *off=env_get("efi_touch");
    if(!efi_touch_session || !shell_chip || (off && !strcmp(off,"off")))return;
    efi_touch_armed=false;efi_touch_pending=false;
    memset(&phone_state,0,sizeof(phone_state));
    if(efi_touch_ready)return;
    phone_pointer.reset=phone_abs_reset;
    phone_pointer.get_state=phone_abs_get;
    phone_pointer.mode=&phone_mode;
    ret=efi_create_handle(&handle);
    if(ret!=EFI_SUCCESS)return;
    ret=efi_create_event(EVT_NOTIFY_WAIT,TPL_CALLBACK,phone_abs_wait,NULL,NULL,
                         &phone_pointer.wait_for_input);
    if(ret!=EFI_SUCCESS){efi_delete_handle(handle);return;}
    ret=efi_add_protocol(handle,&efi_touch_guid,&phone_pointer);
    if(ret!=EFI_SUCCESS){
        EFI_CALL(efi_close_event(phone_pointer.wait_for_input));
        phone_pointer.wait_for_input=NULL;
        efi_delete_handle(handle);return;
    }
    efi_touch_ready=true;
    puts("FT8719: EFI Absolute Pointer ready\n");
}

'''
s=s.replace(anchor,code+anchor)
# No LVGL drawing or touch consumption while EFI is on-screen.
s=s.replace('if (!shell_active || shell_rendering ||','if (!shell_active || efi_touch_session || shell_rendering ||',1)
s=s.replace('if (!shell_active) return 0;\n    if (shell_pending_pos','if (!shell_active || efi_touch_session) return 0;\n    if (shell_pending_pos',1)
old='        run_command(line,0);\n        shell_full_dirty=1;'
assert s.count(old)==1
s=s.replace(old,'''        const char *cmd=line;
        while(*cmd==' ' || *cmd=='\\t')cmd++;
        efi_touch_session=!strncmp(cmd,"bootefi ",8);
        run_command(line,0);
        efi_touch_session=false;
        efi_touch_pending=false;
        shell_full_dirty=1;''')
p.write_text(s)
p=root/'cmd/bootefi.c'
s=p.read_text()
old='\tret = efi_init_obj_list();\n\tif (ret != EFI_SUCCESS)\n\t\treturn CMD_RET_FAILURE;'
assert s.count(old)==1
s=s.replace(old,old+'\n\textern void lvgl_efi_touch_register(void);\n\tlvgl_efi_touch_register();')
p.write_text(s)
