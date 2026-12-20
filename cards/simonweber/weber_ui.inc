; SimonWeber genuine Navigator UI, 8086/V30, one segment (CS = DS).
; Caller owns weber_url (256 bytes) and weber_page (2048 bytes).
; Keep this include LAST: Navigator owns scratch following the object table.
; Native calls retain the original far wrapper stack frame used by SELECT.
; No framebuffer/font/title/clock/Dock implementation is included here.

%define WEB_GO       0064h
%define WEB_URL      0065h
%define WEB_NEXT     0066h
%define WEB_PREV     0067h
%define WEB_LINKS    0068h
%define WEB_SETTINGS 0069h
%define WEB_BODY     006ah
%define WEB_FULL     006bh
%define WEB_MENU     006fh
%define WEB_ZOOM     0070h
%define WEB_STATUS   0071h
%define WEB_BAR      0072h
%define WEB_FILL     0073h
%define WEB_ZOOM_MAX 1
%define WEB_FIXED_OBJECT_COUNT 19
%define WEB_HIT_REGION_COUNT 32
%define WEB_OBJECT_COUNT (WEB_FIXED_OBJECT_COUNT+WEB_HIT_REGION_COUNT)

%macro WEB_OBJ 17
    dw %1,%2,%3,%4,%5,%6,%7,%8,%9,%10,%11,%12,%13,%14,%15,%16,%17
%endmacro

weber_ui_init:
    mov [web_message_head+2],ds
    mov [web_message_head+6],ds
    mov [web_previous+2],ds
    mov si,web_objects
    mov cx,WEB_OBJECT_COUNT
.segments:
    cmp word [si+12],0
    je .no_text
    mov [si+14],ds
.no_text:
    add si,34
    loop .segments
    mov [web_objects+WEB_OBJECT_COUNT*34+32],ds
    mov [nav_serv],ds
    mov word [nav_serv+2],nav_serv
    mov word [nav_serv+4],web_objects
    mov word [nav_serv+14],6
    mov [nav_serv+24],ds
    mov word [nav_serv+26],web_nav_version
    push cs
    call web_initialize_far
    ; The resource contains -1 for URL/body: these are application buffers,
    ; not message-workspace strings. Reassert them after resource loading.
    mov word [web_objects+6*34+12],weber_page
    push es
    push ds
    pop es
    mov si,web_objects
    mov di,web_object_original
    mov cx,WEB_OBJECT_COUNT*17
    rep movsw
    pop es
    xor ax,ax
    call weber_ui_set_view
    call weber_ui_redraw
    ret

weber_ui_dispatch:
    mov ax,0ch
    call web_service
    mov ax,[nav_serv+4]
    ret

weber_ui_redraw:
    call web_status_update
    call weber_ui_build_hit_regions
    mov ax,2
    call web_service
    call web_progress_draw
    call web_reading_border
    call weber_ui_draw_link_lines
    ret

; ROM BGI02 repeats the original left/right panel edges, but has no end cap.
; Close the NORMAL reading panel with native SELECT's line service.
; ROM strip02 has one left pixel at portrait x9 but two right pixels190/191.
; Remove only outer x191 with NAV's OR-white rectangle, then close x10..189
; (reversed short-axis189..10). The surviving x9/190 corners stay connected.
; Fullscreen is deliberately borderless; Menu keeps its ROM folder outline.
web_reading_border:
    push ax
    cmp word [web_menu_view],0
    jne .done
    cmp word [web_full_view],0
    jne .done
    ; One column, Y48..479 inclusive. AX05's horizontal span is inclusive,
    ; so span0 is one pixel; its long-axis size432 covers the432 native rows.
    mov word [nav_serv+4],48
    mov word [nav_serv+6],8
    mov word [nav_serv+8],432
    mov word [nav_serv+10],0
    mov word [nav_serv+12],2
    mov ax,5
    call web_service
    mov ax,48
    mov [nav_serv+4],ax
    mov [nav_serv+8],ax
    mov word [nav_serv+6],189
    mov word [nav_serv+10],10
    mov ax,6
    call web_service
    mov ax,479
    mov [nav_serv+4],ax
    mov [nav_serv+8],ax
    mov word [nav_serv+6],189
    mov word [nav_serv+10],10
    mov ax,6
    call web_service
.done:
    pop ax
    ret

; AX=0 normal, AX=1 reading view.  Change only our own native object records,
; never Navigator's firmware or resident state.  Caller redraws after reflow.
weber_ui_set_view:
    and ax,1
    mov [web_full_view],ax
    jmp web_layout

; AX=0 page, AX=1 browser menu, AX=2 Web Form. No drawing until redraw.
weber_ui_set_menu:
    cmp ax,2
    jbe .valid
    xor ax,ax
.valid:
    mov [web_menu_view],ax
    jmp web_layout

web_layout:
    push ax
    push bx
    push cx
    push si
    push di
    push es
    push ds
    pop es
    mov si,web_object_original
    mov di,web_objects
    mov cx,WEB_OBJECT_COUNT*17
    rep movsw
    mov si,web_background_normal
    mov di,web_state
    mov cx,20
    rep movsw
    ; Secondary-menu controls are absent from the ordinary reading page.
    mov bx,web_objects+12*34
    call web_hide_object
    mov bx,web_objects+13*34
    call web_hide_object
    mov bx,web_objects+14*34
    call web_hide_object
    cmp word [web_full_view],0
    jne .full
    mov bx,web_objects+15*34
    call web_hide_object
    jmp .menu
.full:
    mov si,web_background_full
    mov di,web_state
    mov cx,20
    rep movsw
    mov bx,web_objects
    mov cx,6
.hide_chrome:
    call web_hide_object
    add bx,34
    loop .hide_chrome
    ; 7FFEh is discovered afresh by NAV's clock poll. Removing this special
    ; ID suppresses ALL periodic clock drawing, not merely the initial frame.
    mov word [web_objects+5*34],7ffdh
    mov word [web_objects+6*34+4],34
    mov word [web_objects+6*34+8],490
    mov word [web_objects+6*34+6],199
    mov word [web_objects+6*34+10],200
    mov word [web_objects+6*34+20],0
    mov word [web_objects+7*34+4],589
    mov word [web_objects+8*34+4],541
    mov word [web_objects+9*34+4],541
    mov word [web_objects+10*34+4],541
    mov word [web_objects+11*34+4],589
    ; Compact original-font address above the original Filer progress bar.
    ; The first page glyph is body34+3=37; 37x13 or20x24 rows fit before keys.
    mov word [web_objects+16*34+4],2
    mov word [web_objects+17*34+4],17
    mov word [web_objects+18*34+4],20
    ; Original Phone Power toggles 0028h -> 0022h with ICN 002Ch unchanged.
    ; Preserve that exact selected border, not a substitute bitmap.
    mov word [web_objects+11*34+2],0022h
.menu:
    cmp word [web_menu_view],0
    je .ready
    ; An independent Phone Menu page has its original title, clock and Dock,
    ; even when opened from fullscreen. The previous reading view is kept in
    ; web_full_view and reconstructed when this menu closes.
    mov si,web_background_menu
    mov di,web_state
    mov cx,20
    rep movsw
    mov si,web_object_original
    mov di,web_objects
    mov cx,6*17
    rep movsw
    mov bx,web_objects+6*34
    call web_hide_object
    mov bx,web_objects+7*34
    call web_hide_object
    mov bx,web_objects+8*34
    call web_hide_object
    mov bx,web_objects+9*34
    call web_hide_object
    mov bx,web_objects+11*34
    call web_hide_object
    mov bx,web_objects+15*34
    call web_hide_object
    mov bx,web_objects+16*34
    call web_hide_object
    mov bx,web_objects+17*34
    call web_hide_object
    mov bx,web_objects+18*34
    call web_hide_object
    ; Original PHONE menu uses 158x39 paper-tab controls, ICN11h, over the
    ; exact BGI00/02/03 outer-folder composition. No painted imitation.
    mov si,web_menu_buttons
    mov di,web_objects+12*34
    mov cx,3*17
    rep movsw
    mov si,web_menu_back_object
    mov di,web_objects+10*34
    mov cx,17
    rep movsw
    mov [web_objects+10*34+14],ds
    mov [web_objects+12*34+14],ds
    mov [web_objects+13*34+14],ds
    mov [web_objects+14*34+14],ds
    ; URL/Field uses the ROM's wide rounded button, not the paper-tab11h.
    ; Its158x39 hit area and168x48 artwork are original, not stretched.
    mov word [web_objects+12*34+24],000ah
    mov word [web_objects+12*34+26],-4
    mov word [web_objects+12*34+28],-5
    ; Navigation between menu/form/reading belongs to the original Dock.
    mov bx,web_objects+10*34
    call web_hide_object
    cmp word [web_menu_view],2
    je .form
    ; Forms reuses the otherwise hidden fullscreen Large Text record,
    ; so the resource count stays19.
    mov si,web_menu_forms_object
    mov di,web_objects+15*34
    mov cx,17
    rep movsw
    mov [web_objects+15*34+14],ds
    jmp .ready
.form:
    mov word [web_objects+4*34+12],web_form_title_label
    mov word [web_objects+12*34+12],weber_form_label
    mov word [web_objects+13*34+12],web_form_edit_label
    mov word [web_objects+14*34+12],web_form_submit_label
.ready:
    mov ax,[web_zoom]
    call weber_ui_set_zoom
    mov ax,[web_progress]
    call web_progress_width
    mov [web_objects+18*34+10],ax
    mov word [web_objects+18*34+2],0
    pop es
    pop di
    pop si
    pop cx
    pop bx
    pop ax
    ret

; Hidden native objects have no drawing payload or hit rectangle.  They retain
; nonzero IDs so the object list itself remains valid for Navigator.
web_hide_object:
    mov word [bx+2],0
    mov word [bx+4],639
    mov word [bx+6],0
    mov word [bx+8],1
    mov word [bx+10],1
    mov word [bx+12],0
    mov word [bx+14],0
    mov word [bx+24],0060h
    ret

; Two actual ROM font sizes: font 1 (normal), font 3 (large).  Font 2 is only
; bold, not a zoom level.  Object +16 selects the font; +22 is line advance.
weber_ui_set_zoom:
    push ax
    cmp ax,WEB_ZOOM_MAX
    jbe .valid
    mov ax,WEB_ZOOM_MAX
.valid:
    mov [web_zoom],ax
    cmp word [web_menu_view],0
    jne .done
    cmp word [web_full_view],0
    je .font
    mov word [web_objects+15*34+2],0028h
    or ax,ax
    jz .font
    mov word [web_objects+15*34+2],0022h
.font:
    or ax,ax
    jnz .large
    mov word [web_objects+6*34+16],1
    mov word [web_objects+6*34+22],13
    jmp .done
.large:
    mov word [web_objects+6*34+16],3
    mov word [web_objects+6*34+22],24
.done:
    pop ax
    ret

weber_ui_get_zoom:
    mov ax,[web_zoom]
    ret

; AX=safe columns, BX=safe lines.  No guest text may run beyond these limits:
; the original Navigator string primitive does not clip at the object edge.
weber_ui_metrics:
    mov ax,14
    mov bx,30
    cmp word [web_full_view],0
    je .font
    mov ax,16
    mov bx,37
.font:
    cmp word [web_zoom],0
    je .done
    mov ax,8
    mov bx,16
    cmp word [web_full_view],0
    je .done
    mov ax,10
    mov bx,20
.done:
    ret

; AX=0..100 true response-byte progress. Like original FILER, the frame is
; an object, but its solid fill uses NAV service 05h (not an outline flag).
; This updates only the inside of the bar, never the whole reading page.
weber_ui_set_progress:
    push ax
    cmp ax,100
    jbe .bounded
    mov ax,100
.bounded:
    mov [web_progress],ax
    call web_progress_width
    mov [web_objects+18*34+10],ax
    call web_progress_draw
    pop ax
    ret

web_progress_draw:
    push ax
    cmp word [web_menu_view],0
    jne .done
    ; Match FILER's OR-white whole interior, followed by XOR-black used
    ; span. Service 05h's horizontal argument is span-1 (inclusive length).
    mov ax,[web_objects+18*34+4]
    mov [nav_serv+4],ax
    mov word [nav_serv+6],177
    mov word [nav_serv+8],8
    mov word [nav_serv+10],153
    mov word [nav_serv+12],2
    mov ax,5
    call web_service
    mov ax,[web_objects+18*34+10]
    or ax,ax
    jz .done
    dec ax
    mov [nav_serv+10],ax
    mov word [nav_serv+12],4
    mov ax,5
    call web_service
.done:
    pop ax
    ret

web_progress_width:
    push bx
    push dx
    mov bx,154
    mul bx
    mov bx,100
    div bx
    pop dx
    pop bx
    ret

; Compact current address in the normal ROM font, independently of zoom.
; The endpoint still receives the original, unmodified weber_url buffer.
web_status_update:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    mov si,weber_url
    mov di,weber_status_text
    xor dx,dx
    mov cx,60
.character:
    lodsb
    or al,al
    jz .terminate
    cmp al,32
    jb .replace
    cmp al,126
    jbe .measure
.replace:
    mov al,'?'
.measure:
    xor ah,ah
    mov bx,ax
    sub bx,32
    xor ah,ah
    add dl,[web_font1_widths+bx]
    adc dh,0
    cmp dx,157
    ja .ellipsis
    mov [di],al
    inc di
    loop .character
.ellipsis:
    mov byte [di],'.'
    mov byte [di+1],'.'
    mov byte [di+2],'.'
    add di,3
.terminate:
    mov byte [di],0
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; Native font advance metadata, not copied glyph artwork.  These measurements
; come from the three original ROM fonts selected by NAV at D744h..D76Eh.
; The guest never dereferences an undocumented ROM address.  A formatter can
; use these advances to pack proportional text safely instead of a character
; count limit.  AL=printable ASCII; AX=advance.  Other registers are preserved.
weber_ui_glyph_width:
    push bx
    xor ah,ah
    cmp al,32
    jb .replacement
    cmp al,126
    jbe .valid
.replacement:
    mov al,'?'
.valid:
    sub ax,32
    mov bx,ax
    cmp word [web_zoom],0
    jne .large
    mov al,[web_font1_widths+bx]
    jmp .done
.large:
    mov al,[web_font3_widths+bx]
.done:
    xor ah,ah
    pop bx
    ret

weber_ui_line_pixels:
    mov ax,169
    cmp word [web_full_view],0
    je .done
    mov ax,200
.done:
    ret

; AX=safe line pixels; DS:BX=95-byte printable-ASCII advance table.
weber_ui_pixel_metrics:
    call weber_ui_line_pixels
    mov bx,web_font1_widths
    cmp word [web_zoom],0
    je .done
    mov bx,web_font3_widths
.done:
    ret

; Caller writes D:\WEBURL.TXT first, and reloads it when Navigator restarts
; CARDTOOL.EXE. PCE is the stock Simon keyboard/editor, used by Calendar and
; To Do. /M sets its text-line parameter; the caller must still bound the URL
; read to 240 bytes. The title token's underscores mean spaces.
weber_ui_edit_url:
    mov bx,web_edit_command
    jmp weber_ui_launch

; DS:BX is a NUL-terminated EXE command. NAV replaces the foreground process.
weber_ui_launch:
    mov [nav_serv+4],ds
    mov [nav_serv+6],bx
    mov ax,22h
    call web_service
    mov ax,4c00h
    int 21h

; Near wrapper keeps all caller registers except AX. INT99 does not use BX/CX
; after registration, but setting them also keeps the entry convention clear.
web_service:
    push bx
    push cx
    push dx
    push si
    push di
    push es
    push ds
    mov bx,ds
    mov cx,nav_serv
    push cs
    call web_service_far
    pop ds
    pop es
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    ret
web_service_far:
    push bp
    mov bp,sp
    int 99h
    pop bp
    retf

web_initialize_far:
    push bp
    mov bp,sp
    mov ax,1
    mov bx,ds
    mov cx,nav_serv
    int 99h
    mov ax,21h
    int 99h
    mov ax,[nav_serv+4]
    mov dx,[nav_serv+6]
    mov [nav_serv+30],ax
    mov [nav_serv+28],dx
    mov [nav_serv+6],ds
    mov word [nav_serv+8],web_message_head
    mov [nav_serv+10],ds
    mov word [nav_serv+12],web_objects
    mov ax,29h
    int 99h
    mov word [nav_serv+32],0fd4h
    mov word [nav_serv+34],0ef00h
    pop bp
    retf

; Native modal message/help. BX = card-side message stem e.g. d:webhelp.
weber_ui_message:
    push es
    push si
    push di
    push cx
    push ds
    pop es
    mov si,nav_serv
    mov di,web_saved_nav
    mov cx,18
    rep movsw
    mov di,nav_serv
    xor ax,ax
    mov cx,18
    rep stosw
    mov word [nav_serv],4
    mov [nav_serv+2],ds
    mov [nav_serv+4],bx
    mov word [nav_serv+12],1
    mov [nav_serv+14],ds
    mov word [nav_serv+16],web_popup
    mov ax,2ah
    call web_service
    mov ax,20h
    call web_service
    mov si,web_saved_nav
    mov di,nav_serv
    mov cx,18
    rep movsw
    pop cx
    pop di
    pop si
    pop es
    ret

web_edit_command db 'C:\PCE.EXE D:\WEBURL.TXT Web_address /M240',0
web_phone_command db 'C:\PHONE.EXE',0
web_office_command db 'C:\PHONE.EXE 1',0
web_message_stem db 'd:weber',0
web_nav_version db 'Navigator Services (C)Copyright IBM Corp. 1993',0
                db '@@@### navserv  version:1  12/9/93',0
align 2
nav_serv: times 36 db 0
web_saved_nav: times 36 db 0
%include "weber_link_ui.inc"

web_popup: times 34 db 0
web_full_view dw 0
web_menu_view dw 0
web_progress dw 0
web_zoom dw 0
web_font1_widths:
    db 6,3,4,7,7,10,7,3,4,4,6,7,4,7,4,6
    db 6,6,6,6,6,6,6,6,6,6,4,4,7,7,7,6
    db 11,8,7,7,7,6,6,8,7,3,5,7,6,8,7,8
    db 6,8,6,6,6,7,8,12,7,8,7,3,6,3,6,6
    db 4,6,6,6,6,6,4,6,6,2,2,6,3,8,6,6
    db 6,6,5,6,4,6,6,8,6,6,5,4,3,4,7
web_font3_widths:
    db 10,4,8,13,14,16,15,4,7,7,10,10,4,10,4,10
    db 12,12,12,12,12,12,12,12,12,12,4,4,10,10,10,11
    db 19,15,14,15,14,13,13,16,14,4,11,13,12,16,14,16
    db 13,16,13,13,12,14,15,20,15,16,14,6,10,6,9,10
    db 6,12,12,12,12,12,7,12,12,4,5,11,5,16,12,12
    db 12,12,8,11,7,12,12,16,13,12,11,8,6,8,10
web_object_original: times WEB_OBJECT_COUNT*34 db 0
web_message_head:
    dw web_message_stem,0,web_workspace,0,0,0,1,0
web_workspace:
web_title db 'SimonWeber',0
web_go db 'Refresh',0
web_prev db 'Prev',0
web_next db 'Next',0
web_links db 'Links',0
web_settings db 'Connect',0
web_full db 'Full',0
web_menu db 'MENU',0
web_url_label db 'URL',0
web_menu_back db 'Back',0
web_menu_forms db 'Forms',0
web_form_title_label db 'Web Form',0
web_form_edit_label db 'Edit',0
web_form_submit_label db 'Submit',0
web_large_text db 'Large',10,'Text',0
    times 512 db 0
web_parent:
    db 24h,24h,22h,01h
    times 11 db 02h
    db 03h
    times 24 db 25h
web_previous: dw web_parent,0
web_state:
    times 40 db 0
web_background_normal:
    db 24h,24h,22h
    times 27 db 02h
    times 7 db 25h
    db 1eh,1fh,20h
web_background_full:
    ; ROM .bgd ID24 is the original solid-white title/background tile. Unlike
    ; ID02, it contains no side edges: full-width guest text starts at x0.
    times 33 db 24h
    times 7 db 25h
web_background_menu:
    ; Original PHONE menu table 6FFAEh, terminator -> 6D3Ch:2BC6h.
    db 24h,24h,22h,00h
    times 17 db 02h
    db 03h
    times 15 db 25h
    db 1eh,1fh,20h
web_menu_buttons:
    WEB_OBJ WEB_URL,0028h,74,179,39,158,web_url_label,0,2,4,-5,15,0011h,-4,-5,0,0
    WEB_OBJ WEB_LINKS,0028h,127,179,39,158,web_links,0,2,4,-5,15,0011h,-4,-5,0,0
    WEB_OBJ WEB_SETTINGS,0028h,180,179,39,158,web_settings,0,2,4,-5,15,0011h,-4,-5,0,0
web_menu_back_object:
    WEB_OBJ WEB_MENU,0028h,233,179,39,158,web_menu_back,0,2,4,-5,15,0011h,-4,-5,0,0
web_menu_forms_object:
    WEB_OBJ WEB_ZOOM,0028h,233,179,39,158,web_menu_forms,0,2,4,-5,15,0011h,-4,-5,0,0
web_objects:
    WEB_OBJ 000ah,0028h,0258h,00c5h,0023h,002dh,0,0,1,8,0fffah,0,0060h,0,0,0,0
    WEB_OBJ 000bh,0028h,0258h,0093h,0023h,002dh,0,0,1,8,0fffbh,0,0060h,0,0,0,0
    WEB_OBJ 000ch,0028h,0258h,0061h,0023h,002dh,0,0,1,8,0fff9h,0,0060h,0,0,0,0
    WEB_OBJ 000dh,0028h,0258h,002fh,0023h,002dh,0,0,1,8,0fffah,0,0060h,0,0,0,0
    WEB_OBJ 000eh,0008h,000ah,00c5h,0010h,0043h,web_title,0,2,0fff8h,0fffah,000fh,0060h,0,0,0,0
    WEB_OBJ 07ffeh,0008h,0,003ah,001eh,0038h,0,0,1,1,0fffch,0,0060h,0,0,0,0
    WEB_OBJ WEB_BODY,0008h,82,188,398,169,weber_page,0,1,3,-6,13,0060h,0,0,0,0
    WEB_OBJ WEB_GO,0028h,541,188,39,54,web_go,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_PREV,0028h,493,188,39,54,web_prev,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_NEXT,0028h,493,126,39,54,web_next,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_MENU,0028h,493,64,39,54,web_menu,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_FULL,0028h,541,64,39,54,web_full,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_URL,0028h,125,188,39,54,web_url_label,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_LINKS,0028h,125,126,39,54,web_links,0,2,4,-5,15,002ch,-5,-6,0,0
    WEB_OBJ WEB_SETTINGS,0028h,125,64,39,54,web_settings,0,2,4,-5,15,002ch,-5,-6,0,0
web_large_text_object:
    WEB_OBJ WEB_ZOOM,0028h,589,126,39,54,web_large_text,0,2,4,-5,15,002ch,-5,-6,0,0
    ; ROM font1 address occupies Y50..62, leaving two pixels before the bar.
    WEB_OBJ WEB_STATUS,0008h,50,188,13,169,weber_status_text,0,1,0,-6,13,0060h,0,0,0,0
    ; NAV CD3Eh uses signed (height-(16-(top&7)))>>4 without a lower clamp.
    ; At top65/17, height14 underflows its word loop and XORs a CGA bank.
    ; Height16 is safe at either position and ends before body82/34.
    WEB_OBJ WEB_BAR,0002h,65,180,16,160,0,0,1,0,0,0,0060h,0,0,0,0
    WEB_OBJ WEB_FILL,0000h,68,177,8,0,0,0,1,0,0,0,0060h,0,0,0,0
web_hit_objects:
%assign web_hit_id 0080h
%rep WEB_HIT_REGION_COUNT
    WEB_OBJ web_hit_id,0,639,0,1,1,0,0,1,0,0,0,0060h,0,0,0,0
%assign web_hit_id web_hit_id+1
%endrep
    WEB_OBJ 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,web_state,0
    times 2048 db 0
