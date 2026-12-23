from pathlib import Path
import sys
root=Path(sys.argv[1])
def edit(path, pairs):
    p=root/path
    s=p.read_text()
    for old,new in pairs:
        assert s.count(old)==1,(path,old)
        s=s.replace(old,new)
    p.write_text(s)

edit("SimpleInit.dec",[("PcdGuiDefaultDPI            | 200","PcdGuiDefaultDPI            | 400")])
edit("src/gui/gui_init.c",[
    ("#ifdef DEFAULT_DARK","#if defined(DEFAULT_DARK) || defined(ENABLE_UEFI)"),
    ("gui_font_size_small=font_sizes[i-1];","gui_font_size_small=font_sizes[i>0?i-1:0];"),
    ("lv_palette_main(LV_PALETTE_BLUE),","lv_color_hex(0xa8c7fa),"),
    ("lv_palette_main(LV_PALETTE_RED),","lv_color_hex(0x9ad4c1),"),
])
edit("src/gui/interface/core/sysbar.c",[
    ("sysbar.size=gui_font_size+(gui_dpi/10);","sysbar.size=gui_font_size+(gui_dpi/10);\n\t#ifdef ENABLE_UEFI\n\tif(gui_w==1080 && gui_h>=2200 && sysbar.size<135)sysbar.size=135;\n\t#endif"),
])
p=root/"src/gui/interface/core/guiapp.c"
s=p.read_text()
s=s.replace("lv_obj_t*screen,*bg,*tabview,*author;","lv_obj_t*screen,*bg,*tabview,*author,*heading;")
s=s.replace("lv_obj_set_pos(ga->tabview,0,0);","lv_obj_set_pos(ga->tabview,0,gui_font_size*3);")
s=s.replace("lv_obj_get_y(ga->author)-gui_font_size);","lv_obj_get_y(ga->author)-gui_font_size*4);")
s=s.replace("lv_obj_set_style_pad_all(page,gui_dpi/50,0);","lv_obj_set_style_pad_all(page,gui_font_size/3,0);\n\tlv_obj_set_style_pad_row(page,gui_font_size/3,0);\n\tlv_obj_set_style_pad_column(page,gui_font_size/3,0);")
a=s.index("\tai->app=lv_draw_line_wrapper(warp,NULL,NULL);")
b=s.index("\n\tlist_obj_add_new(&ga->apps,ai);",a)
s=s[:a]+'''\tai->app=lv_btn_create(warp);
\tlv_obj_set_size(ai->app,lv_pct(100),lv_pct(100));
\tlv_obj_set_style_bg_color(ai->app,lv_color_hex(0x344b69),0);
\tlv_obj_set_style_bg_color(ai->app,lv_color_hex(0xc2d9ff),LV_STATE_FOCUSED);
\tlv_obj_set_style_text_color(ai->app,lv_color_hex(0xf1f5ff),0);
\tlv_obj_set_style_text_color(ai->app,lv_color_hex(0x102847),LV_STATE_FOCUSED);
\tlv_obj_set_style_radius(ai->app,gui_font_size/2,0);
\tlv_obj_set_style_pad_all(ai->app,gui_font_size/4,0);
\tlv_obj_set_style_shadow_width(ai->app,0,0);
\tlv_obj_set_style_outline_width(ai->app,0,LV_STATE_FOCUSED);
\tlv_obj_set_user_data(ai->app,ai);
\tlv_obj_add_event_cb(ai->app,click_btn,LV_EVENT_CLICKED,ai);
\tlv_obj_add_event_cb(ai->app,focused_btn,LV_EVENT_FOCUSED,ai);
\tlv_obj_update_layout(ai->app);
\tif(guiact_is_active_page(ga->screen))lv_group_add_obj(gui_grp,ai->app);
\tlv_coord_t is=gui_font_size*3/2;
\tlv_obj_t*icon_w=lv_draw_wrapper(ai->app,NULL,NULL,is,is);
\tlv_obj_set_size(icon_w,is,is);
\tlv_obj_set_style_bg_opa(icon_w,LV_OPA_0,0);
\tlv_obj_set_style_pad_all(icon_w,0,0);
\tlv_obj_set_style_border_width(icon_w,0,0);
\tlv_obj_clear_flag(icon_w,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
\tlv_obj_align(icon_w,LV_ALIGN_LEFT_MID,0,0);
\tlv_obj_t*icon=lv_img_create(icon_w);
\tlv_obj_clear_flag(icon,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
\tlv_img_src_try(icon,"app",p->name,p->icon);
\tlv_obj_center(icon);
\tlv_img_fill_image(icon,is,is);
\tlv_obj_t*txt=lv_label_create(ai->app);
\tlv_obj_set_width(txt,lv_obj_get_content_width(ai->app)-is-gui_font_size/3);
\tlv_label_set_long_mode(txt,LV_LABEL_LONG_WRAP);
\tlv_label_set_text(txt,_(p->title));
\tlv_obj_set_style_text_font(txt,gui_font,0);
\tlv_obj_align_to(txt,icon_w,LV_ALIGN_OUT_RIGHT_MID,gui_font_size/3,0);
'''+s[b:]
s=s.replace("lv_coord_t x_cnt=act->w/gui_dpi*2,y_cnt=act->h/gui_dpi;","lv_coord_t x_cnt=2,y_cnt=(act->h-gui_font_size*7)/(gui_font_size*4);\n\tif(y_cnt<1)y_cnt=1;")
s=s.replace("lv_obj_align_to(ga->author,NULL,LV_ALIGN_BOTTOM_MID,0,-gui_font_size);","lv_obj_align_to(ga->author,NULL,LV_ALIGN_BOTTOM_MID,0,-gui_font_size/3);")
s=s.replace("static int guiapp_draw(struct gui_activity*act){","static void return_to_uboot(lv_event_t*e){\n\t(void)e;\n\tgui_run_and_exit(NULL);\n}\n\nstatic int guiapp_draw(struct gui_activity*act){")
s=s.replace("ga->screen=act->page;","ga->screen=act->page;\n\tlv_obj_set_style_bg_color(act->page,lv_color_hex(0x101b2d),0);\n\tlv_obj_set_style_bg_opa(act->page,LV_OPA_COVER,0);")
a=s.index("\tga->author=lv_label_create(act->page);")
b=s.index("\n\tlist_free_all(ga->apps,NULL);",a)
s=s[:a]+'''\tga->heading=lv_label_create(act->page);
\tlv_label_set_text(ga->heading,"System Tools");
\tlv_obj_set_style_text_font(ga->heading,gui_font,0);
\tlv_obj_set_style_text_color(ga->heading,lv_color_hex(0xf1f5ff),0);
\tlv_obj_align(ga->heading,LV_ALIGN_TOP_LEFT,gui_font_size/2,gui_font_size/3);
\tlv_obj_t*subtitle=lv_label_create(act->page);
\tlv_label_set_text(subtitle,"Poco F1 | UEFI");
\tlv_obj_set_style_text_font(subtitle,gui_font_small,0);
\tlv_obj_set_style_text_color(subtitle,lv_color_hex(0xb4c4dc),0);
\tlv_obj_align_to(subtitle,ga->heading,LV_ALIGN_OUT_BOTTOM_LEFT,0,gui_font_size/5);
\tga->author=lv_btn_create(act->page);
\tlv_obj_set_size(ga->author,lv_pct(94),gui_font_size*2);
\tlv_obj_set_style_bg_color(ga->author,lv_color_hex(0xc2d9ff),0);
\tlv_obj_set_style_text_color(ga->author,lv_color_hex(0x102847),0);
\tlv_obj_set_style_radius(ga->author,gui_font_size/2,0);
\tlv_obj_add_event_cb(ga->author,return_to_uboot,LV_EVENT_CLICKED,NULL);
\tlv_obj_t*back=lv_label_create(ga->author);
\tlv_label_set_text(back,"Return to U-Boot");
\tlv_obj_center(back);
\tlv_obj_align(ga->author,LV_ALIGN_BOTTOM_MID,0,-gui_font_size/3);
'''+s[b:]
# Footer stays accessible with hardware navigation, and no stale group references.
s=s.replace("int page=confd_get_integer(\"gui.guiapp.page\",0);","lv_group_add_obj(gui_grp,ga->author);\n\tint page=confd_get_integer(\"gui.guiapp.page\",0);\n\tif(page<0||page>ga->app_page)page=0;")
s=s.replace("static int guiapp_lost_focus(struct gui_activity*d){\n\tstruct gui_app*ga=d->data;","static int guiapp_lost_focus(struct gui_activity*d){\n\tstruct gui_app*ga=d->data;\n\tlv_group_remove_obj(ga->author);")
s=s.replace("lv_coord_t ls=gui_dpi/100;","lv_coord_t ls=gui_font_size/8;")
p.write_text(s)

# UEFI Absolute Pointer input: respect button bit and release, not coordinate changes.
p=root/"src/gui/drivers/uefi_touch.c"
s=p.read_text()
a=s.index("static void touch_read(")
b=s.index("static bool proto_cmp",a)
s=s[:a]+'''static bool pressed;
static void touch_read(lv_indev_drv_t*indev_drv,lv_indev_data_t*data){
\tlist*l=list_first(touchs);
\tEFI_ABSOLUTE_POINTER_STATE p;
\t(void)indev_drv;
\tif(l){
\t\tLIST_DATA_DECLARE(d,l,struct input_data*);
\t\tEFI_ABSOLUTE_POINTER_MODE*m=d->touch->Mode;
\t\tEFI_STATUS st=d->touch->GetState(d->touch,&p);
\t\tif(!EFI_ERROR(st)&&m&&m->AbsoluteMaxX>m->AbsoluteMinX&&m->AbsoluteMaxY>m->AbsoluteMinY){
\t\t\tUINT64 x=p.CurrentX<m->AbsoluteMinX?m->AbsoluteMinX:p.CurrentX;
\t\t\tUINT64 y=p.CurrentY<m->AbsoluteMinY?m->AbsoluteMinY:p.CurrentY;
\t\t\tif(x>m->AbsoluteMaxX)x=m->AbsoluteMaxX;
\t\t\tif(y>m->AbsoluteMaxY)y=m->AbsoluteMaxY;
\t\t\tlx=(UINT64)(gui_w-1)*(x-m->AbsoluteMinX)/(m->AbsoluteMaxX-m->AbsoluteMinX);
\t\t\tly=(UINT64)(gui_h-1)*(y-m->AbsoluteMinY)/(m->AbsoluteMaxY-m->AbsoluteMinY);
\t\t\tpressed=(p.ActiveButtons&EFI_ABSP_TouchActive)!=0;
\t\t}else if(st!=EFI_NOT_READY)pressed=false;
\t}else pressed=false;
\tdata->state=pressed?LV_INDEV_STATE_PR:LV_INDEV_STATE_REL;
\tdata->point.x=lx;data->point.y=ly;
\tdata->continue_reading=false;
}
'''+s[b:]
s=s.replace("if(list_search_one(touchs,proto_cmp,touch))return 0;","if(!touch||!touch->Mode||!touch->GetState)return -1;\n\tif(list_search_one(touchs,proto_cmp,touch))return 0;")
p.write_text(s)
print("PASS: two-column phone launcher, dark theme, notch margin and absolute pointer button state")
