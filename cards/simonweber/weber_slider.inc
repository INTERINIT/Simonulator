; Genuine Navigator slider composition, reconstructed from stock SELECT Sound
; Settings.  No framebuffer, custom bitmap, mouse-driver hook or BIOS patch.
; See work/analysis/native-control-catalog/slider-research.txt for evidence.
;
; Include before the UI object table. Requires CS=DS and:
;   nav_serv (36 bytes), web_service (near), web_zoom (word 0/1),
;   web_slider_object (34-byte object, ID 0070h, flags 0008h, ROM icon 000Eh).
; The UI owns its geometry: long-axis top 547, short-axis position 180..32,
; size 29x31, native icon offsets -4,+2, no text. Two REAL ROM font levels.
;
; Near interfaces:
;   weber_slider_sync     AX=0/1, update value/thumb, no drawing.
;   weber_slider_redraw   full native page, then track/thumb in correct order.
;   weber_slider_draw     draw on a clean page whose thumb was not yet drawn.
;   weber_slider_dispatch native input loop, returns normal ID or 0070h after
;                         a changed slider is released; web_zoom is new 0/1.
;   weber_slider_reset    clear pending gesture when changing page/view.

%define WEB_SLIDER_ID 0070h
%define WEB_SLIDER_LEFT 180
%define WEB_SLIDER_RIGHT 32
%define WEB_SLIDER_MIDDLE 106

weber_slider_sync:
    push ax
    cmp ax,1
    jbe .valid
    mov ax,1
.valid:
    mov [web_zoom],ax
    or ax,ax
    mov ax,WEB_SLIDER_LEFT
    jz .position
    mov ax,WEB_SLIDER_RIGHT
.position:
    mov [web_slider_object+6],ax
    pop ax
    ret

weber_slider_reset:
    mov word [web_slider_dragging],0
    mov word [web_slider_pending],0
    ret

; NAV object redraw uses the original native composition. Prevent the full
; page renderer drawing a thumb before the line: 0060h is the stock no-icon
; value, not a replacement bitmap. Then draw the stock 000Eh icon once.
weber_slider_redraw:
    push ax
    mov word [web_slider_object+24],0060h
    mov ax,2
    call web_service
    mov word [web_slider_object+24],000eh
    call weber_slider_draw
    pop ax
    ret

weber_slider_draw:
    push ax
    mov ax,[web_slider_object+4]
    add ax,14
    mov [nav_serv+4],ax
    mov [nav_serv+8],ax
    mov word [nav_serv+6],180
    mov word [nav_serv+10],20
    mov ax,6
    call web_service
    mov ax,[web_slider_object+4]
    add ax,15
    mov [nav_serv+4],ax
    mov [nav_serv+8],ax
    mov word [nav_serv+6],180
    mov word [nav_serv+10],20
    mov ax,6
    call web_service
    call web_slider_paint_thumb
    pop ax
    ret

web_slider_paint_thumb:
    mov word [nav_serv+4],WEB_SLIDER_ID
    mov ax,3
    call web_service
    ret

; Original Sound Settings uses service 11h, not blocking button service 0Ch,
; while dragging. It returns native long axis, reversed short axis, button
; state and control ID in request+4/+6/+8/+0Ah. Remember a normal button ID
; while held; emit it on release, exactly like the stock app's dispatcher.
weber_slider_dispatch:
    push bx
    push cx
    push dx
.poll:
    mov word [nav_serv+8],0
    mov ax,11h
    call web_service
    mov bx,[nav_serv+4]
    mov cx,[nav_serv+6]
    mov dx,[nav_serv+8]
    or dx,dx
    jz .released
    cmp word [web_slider_dragging],0
    jne .drag
    ; As in SELECT, the track has an application-owned hit region. The
    ; native thumb itself deliberately has no ordinary button activation.
    cmp cx,20
    jb .button
    cmp cx,180
    ja .button
    cmp bx,[web_slider_object+4]
    jb .button
    mov ax,[web_slider_object+4]
    add ax,29
    cmp bx,ax
    jae .button
    mov word [web_slider_dragging],1
    mov ax,[web_zoom]
    mov [web_slider_start],ax
    mov word [web_slider_pending],0
.drag:
    ; Two discrete font sizes, not fictitious continuously scaled fonts.
    ; Captured drags clamp at the endpoints even if the pen leaves the rail.
    xor ax,ax
    cmp cx,WEB_SLIDER_MIDDLE
    jae .level
    inc ax
.level:
    cmp ax,[web_zoom]
    je .poll
    push ax
    call web_slider_paint_thumb
    pop ax
    call weber_slider_sync
    call web_slider_paint_thumb
    jmp .poll
.button:
    mov ax,[nav_serv+10]
    mov [web_slider_pending],ax
    jmp .poll
.released:
    cmp word [web_slider_dragging],0
    je .normal
    mov word [web_slider_dragging],0
    mov ax,[web_zoom]
    cmp ax,[web_slider_start]
    je .poll
    mov ax,WEB_SLIDER_ID
    jmp .return
.normal:
    mov ax,[web_slider_pending]
    mov word [web_slider_pending],0
    or ax,ax
    jz .poll
    cmp ax,0ffffh
    je .poll
.return:
    pop dx
    pop cx
    pop bx
    ret

web_slider_dragging dw 0
web_slider_pending dw 0
web_slider_start dw 0
