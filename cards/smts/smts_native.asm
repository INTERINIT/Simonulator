; SMTS - Simon Tools 1.0
; Native IBM Simon Navigator client.
;
; Unlike the early framebuffer experiment, this program does not paint a
; title bar, buttons, clock, or Dock.  It registers a Navigator screen/object
; table through the resident INT 99h interface used by the production Simon
; applications.  Navigator owns the appearance and interaction semantics.

bits 16
cpu 8086
org 0

; Each page is a small independent Navigator client.  Service 22h performs
; the same safe application switch already used by the standard Dock.
%ifndef SMTS_PAGE
%define SMTS_PAGE 0
%endif
%if SMTS_PAGE = 0
%define FIRST_BUTTON 0064h
%elif SMTS_PAGE = 1
%define FIRST_BUTTON 0070h
%else
%define FIRST_BUTTON 0080h
%endif

%macro OBJ 17
    dw %1, %2, %3, %4, %5, %6, %7, %8, %9, %10, %11, %12, %13, %14, %15, %16, %17
%endmacro

start:
    push cs
    pop ds
    cld

    mov [message_head + 2], ds
    mov [message_head + 6], ds
    mov [screen_previous + 2], ds
    mov [screen_objects + 4*34 + 14], ds
    mov [screen_objects + 6*34 + 14], ds
    mov [screen_objects + 7*34 + 14], ds
    mov [screen_objects + 8*34 + 14], ds
    mov [screen_objects + 9*34 + 32], ds

    ; Populate the invariant part of NAV_SERV, then enter the same far-call
    ; initialization wrapper emitted by the production Borland build.
    mov [nav_serv + 0], ds
    mov word [nav_serv + 2], nav_serv
    mov word [nav_serv + 4], screen_objects
    mov word [nav_serv + 14], 6
    mov [nav_serv + 24], ds
    mov word [nav_serv + 26], nav_version
    push cs
    call nav_initialize

    ; SELECT.EXE registers each ordinary push button after installing its
    ; object table.  Service 12 returns the NAV-owned object handle in the
    ; same scratch word; the handle itself is not needed by this first event
    ; loop, but the registration step is required for painting/hit testing.
    mov word [nav_serv + 4], FIRST_BUTTON
    push cs
    call nav_register_object
    mov word [nav_serv + 4], FIRST_BUTTON + 1
    push cs
    call nav_register_object
    mov word [nav_serv + 4], FIRST_BUTTON + 2
    push cs
    call nav_register_object

    ; Service 2 makes the registered screen current.  Service 0Ch is NAV's
    ; own blocking dispatcher: it keeps the original title/time and Dock live
    ; and returns only when the native screen is dismissed.
    push cs
    call nav_show
.event_loop:
    push cs
    call nav_dispatch

%if SMTS_PAGE = 0
    cmp ax, FIRST_BUTTON
    jne .check_about
    jmp launch_dos
.check_about:
    cmp ax, FIRST_BUTTON + 1
    je .about
    cmp ax, FIRST_BUTTON + 2
    jne .check_dock
    mov bx, dump_request
    jmp launch_application
%else
    cmp ax, FIRST_BUTTON
    jb .check_dock
    cmp ax, FIRST_BUTTON + 2
    ja .check_dock
    sub ax, FIRST_BUTTON
%if SMTS_PAGE = 1
    cmp ax, 2
    jne .perform_dump
    mov bx, copy_request
    jmp launch_application
%endif
.perform_dump:
    mov [dump_operation], al
    mov word [dump_status], 1
    call critical_install
%if SMTS_PAGE = 1
    cmp byte [dump_operation], 0
    jne .flash
    call smts_dump_bios
    jmp .dump_returned
.flash:
    call smts_dump_flash
%else
    mov al, [dump_operation]
    call smts_copy_disk
%endif
.dump_returned:
    mov [dump_error], ax
    call critical_restore
    or ax, ax
    jnz .dump_failed
    mov word [dump_status], 2
    mov bx, success_message_stem
    jmp .dump_message
.dump_failed:
    mov word [dump_status], 3
    mov bx, error_message_stem
    cmp ax, 0ff02h
    jne .check_exists
    mov bx, full_message_stem
    jmp .dump_message
.check_exists:
    cmp ax, 0ff01h
    je .exists
    cmp ax, 80
    jne .dump_message
.exists:
    mov bx, exists_message_stem
.dump_message:
    call show_system_message
    jmp .event_loop
%endif
.check_dock:
    cmp ax, 000ah
    je .help
    cmp ax, 000bh
    je .phone
    cmp ax, 000ch
    je .mobile_office
    cmp ax, 000dh
    je .back
    jmp .event_loop

.about:
    mov bx, about_message_stem
    call show_system_message
    jmp .event_loop

.help:
    mov bx, help_message_stem
    call show_system_message
    jmp .event_loop

.phone:
    mov bx, phone_request
    jmp launch_application

.mobile_office:
    mov bx, office_request
    jmp launch_application

.back:
%if SMTS_PAGE = 0
    mov bx, office_request
%elif SMTS_PAGE = 1
    mov bx, main_request
%else
    mov bx, dump_request
%endif
    jmp launch_application

%if SMTS_PAGE != 0
; Return DOS critical errors to the operation instead of opening an invisible
; Abort/Retry/Ignore prompt under Navigator.  Always restore the prior vector.
critical_install:
    push ax
    push bx
    push dx
    push es
    mov ax, 3524h
    int 21h
    mov [critical_old], bx
    mov [critical_old + 2], es
    mov dx, critical_error
    mov ax, 2524h
    int 21h
    pop es
    pop dx
    pop bx
    pop ax
    ret

critical_restore:
    push ax
    push dx
    push ds
    mov dx, [critical_old]
    mov ds, [critical_old + 2]
    mov ax, 2524h
    int 21h
    pop ds
    pop dx
    pop ax
    ret

critical_error:
    mov al, 3
    iret

critical_old dw 0, 0
%endif

; NAVSERV is a far-call API even when its wrappers live in the client's code
; segment.  Borland emits PUSH CS + near CALL and each wrapper returns with
; RETF.  In particular, service 2's BIOS trampoline expects this exact frame.
nav_initialize:
    push bp
    mov bp, sp
    mov ax, 1
    mov bx, ds
    mov cx, nav_serv
    int 99h

    push cs
    call nav_get_context

    mov [nav_serv + 6], ds
    mov word [nav_serv + 8], message_head
    mov [nav_serv + 10], ds
    mov word [nav_serv + 12], screen_objects
    mov ax, 29h
    int 99h

    mov word [nav_serv + 32], 0fd4h
    mov word [nav_serv + 34], 0ef00h
    pop bp
    retf

nav_get_context:
    push bp
    mov bp, sp
    mov ax, 21h
    int 99h
    mov ax, [nav_serv + 4]
    mov dx, [nav_serv + 6]
    mov [nav_serv + 30], ax
    mov [nav_serv + 28], dx
    pop bp
    retf

nav_register_object:
    push bp
    mov bp, sp
    mov ax, 12h
    int 99h
    pop bp
    retf

nav_show:
    push bp
    mov bp, sp
    mov ax, 2
    int 99h
    pop bp
    retf

nav_dispatch:
    push bp
    mov bp, sp
    mov ax, 0ch
    int 99h
    mov ax, [nav_serv + 4]
    pop bp
    retf

; Display a Navigator-owned modal/help page.  This is the same service pair
; used by the production Dock Help action: 2Ah builds the system page and 20h
; runs it until the user closes it.  BX selects the native message stem.
show_system_message:
    push si
    push di
    push cx
    push es

    push ds
    pop es
    mov si, nav_serv
    mov di, saved_nav_serv
    mov cx, 18
    rep movsw

    mov di, nav_serv
    xor ax, ax
    mov cx, 18
    rep stosw

    pop es
    pop cx
    pop di
    pop si

    mov word [nav_serv + 0], 4
    mov [nav_serv + 2], ds
    mov word [nav_serv + 4], bx
    mov word [nav_serv + 12], 1
    mov [nav_serv + 14], ds
    mov word [nav_serv + 16], popup_workspace
    mov ax, 2ah
    int 99h
    mov ax, 20h
    int 99h

    push ds
    pop es
    mov si, saved_nav_serv
    mov di, nav_serv
    mov cx, 18
    rep movsw
    ret

; Exit NAV through the same native application-switch service used by the
; built-in programs (for example SELECT -> PHONE).  Service 22 receives a
; far pointer to a command line in NAV_SERV words 2/3; terminating afterwards
; lets Navigator's launcher replace this foreground process cleanly.
launch_dos:
    mov bx, command_request
launch_application:
    mov [nav_serv + 4], ds
    mov [nav_serv + 6], bx
    mov ax, 22h
    int 99h
    mov ax, 4c00h
    int 21h

; Keep the launch request beside executable code.  Navigator uses storage
; immediately following the object table as private scratch space, so static
; data placed after that table is not stable while the page is active.
command_request db 'D:\SMTSDOS.EXE',0
phone_request db 'C:\PHONE.EXE',0
office_request db 'C:\PHONE.EXE 1',0
main_request db 'D:\CARDTOOL.EXE',0
dump_request db 'D:\SMTSDUMP.EXE',0
copy_request db 'D:\SMTSCOPY.EXE',0

; Read-only test observability; no test writes application/firmware memory.
dump_status_tag db 'SMTSSTAT', '0' + SMTS_PAGE, 0
dump_status dw 0                 ; 0 idle, 1 working, 2 success, 3 error
dump_error dw 0                  ; DOS/custom result from the storage routine
dump_operation db 0

%if SMTS_PAGE = 1
%include "smts_romdump.inc"
%elif SMTS_PAGE = 2
%include "smts_copydisk.inc"
%endif

align 2
nav_serv:
    times 36 db 0
saved_nav_serv:
    times 36 db 0
popup_workspace:
    times 34 db 0

; NAV uses this exact compatibility banner when checking NAV_SERV v6 clients.
nav_version db 'Navigator Services (C)Copyright IBM Corp. 1993',0
            db '@@@### navserv  version:1  12/9/93',0

; MSG_HEAD reconstructed from SELECT.EXE's native Password screen:
;   far app/message stem, far string workspace, two reserved words, record id,
;   and a final flags word.  Omitting that last word makes NAVSERV consume the
;   first two bytes of the following filename as flags: the page still paints,
;   but ordinary controls never complete their activation event.
message_head:
    dw message_stem, 0
    dw message_workspace, 0
    dw 0, 0
    dw 1
    dw 0

%if SMTS_PAGE = 0
message_stem db 'd:smts',0
%elif SMTS_PAGE = 1
message_stem db 'd:smtsd',0
%else
message_stem db 'd:smtsl',0
%endif
about_message_stem db 'd:smtsa',0
help_message_stem db 'd:smtsh',0
success_message_stem db 'd:smtsr',0
error_message_stem db 'd:smtsx',0
full_message_stem db 'd:smtsf',0
exists_message_stem db 'd:smtse',0
message_workspace:
title_text  db 'Simon Tools',0
%if SMTS_PAGE = 0
exit_text   db 'Exit NAV',0
about_text  db 'About',0
third_text  db 'Dump',0
%elif SMTS_PAGE = 1
exit_text   db 'Dump BIOS',0
about_text  db 'Dump FlashROM',0
third_text  db 'Copy Disk',0
%else
exit_text   db 'Copy Drive A:',0
about_text  db 'Copy Drive B:',0
third_text  db 'Copy Drive C:',0
%endif
    times 256 db 0

; SELECT keeps a second page-state pointer immediately before the active
; 40-byte state image.  The target below is the native predecessor-state
; shape used by the page that opens Password; service 0Ch consults this page
; chain while turning a selected control into an activation event.
parent_state:
    db 24h,24h,22h,01h
    times 11 db 02h
    db 03h
    times 24 db 25h
screen_previous:
    dw parent_state, 0

; Navigator keeps a private 40-byte page-state image immediately before the
; object array.  The otherwise empty terminator record points back to it.
; This hidden pointer is required by service 02h: an all-zero terminator makes
; NAVSERV read state from 0000:0000 and eventually corrupt the client image.
screen_state:
    ; Byte-for-byte seed used by PHONE's native Password page.  NAVSERV treats
    ; this as live page metadata (not merely scratch space) while composing
    ; the title/time bar, Dock and ordinary controls.
    db 24h,24h,22h,01h
    times 14 db 02h
    db 04h
    times 18 db 25h
    db 1eh,1fh,20h

; 34-byte Navigator object records.  IDs 10..13 are the production Dock;
; 14 is the title/time bar and 7ffe is the standard content panel.  The final
; three interactive records use the production Password push-button format.
screen_objects:
    OBJ 000ah,0028h,0258h,00c5h,0023h,002dh,0,0,1,8,0fffah,0,0060h,0,0,0,0
    OBJ 000bh,0028h,0258h,0093h,0023h,002dh,0,0,1,8,0fffbh,0,0060h,0,0,0,0
    OBJ 000ch,0028h,0258h,0061h,0023h,002dh,0,0,1,8,0fff9h,0,0060h,0,0,0,0
    OBJ 000dh,0028h,0258h,002fh,0023h,002dh,0,0,1,8,0fffah,0,0060h,0,0,0,0
    OBJ 000eh,0008h,000ah,00c5h,0010h,0043h,title_text,0,2,0fff8h,0fffah,000fh,0060h,0,0,0,0
    OBJ 07ffeh,0008h,0000h,003ah,001eh,0038h,0,0,1,1,0fffch,0,0060h,0,0,0,0
    OBJ FIRST_BUTTON,0028h,0045h,00b3h,0027h,009eh,exit_text,0,2,3,0fffah,000dh,000ah,0fffch,0fffbh,0,0
    OBJ FIRST_BUTTON+1,0028h,007ah,00b3h,0027h,009eh,about_text,0,2,3,0fffah,000dh,000ah,0fffch,0fffbh,0,0
    OBJ FIRST_BUTTON+2,0028h,00afh,00b3h,0027h,009eh,third_text,0,2,3,0fffah,000dh,000ah,0fffch,0fffbh,0,0
    OBJ 0000h,0000h,0000h,0000h,0000h,0000h,0,0,0,0,0,0,0,0,0,screen_state,0
