; Optional, 8086-only Unicode helpers. Not enabled by the ASCII browser yet.
; Chinese glyphs remain on the PC card; NAV itself paints each glyph through
; its original INT 99h / 0Bh bitmap service. No framebuffer or firmware patch.
; Requires nav_serv, web_service, web_zoom and weber_ui_glyph_width in CS=DS,
; with DF clear (the browser's existing entry convention).
;
; decode: DS:SI input, BX exclusive end -> AX BMP scalar, SI advanced, CF=0.
;         CF=1 only at end. Bad/non-BMP input becomes U+FFFD, never overreads.
; encode: AX BMP scalar, DS:DI output (at least 3 free bytes) -> CX byte count,
;         DI advanced. It does not append NUL. Surrogates become U+FFFD.
; width:  AX scalar -> AX native ASCII advance or 16/32 pixels for non-ASCII.
; open:   AX=0 on success, 1 on failure; safe to repeat. close releases handle.
; glyph:  AX scalar -> DS:SI 32-byte, NAV-oriented 16x16 ink mask. Missing
;         font/glyph gives a box. AX,BX,CX,DX,DI are preserved; SI is temporary.
; draw:   AX non-ASCII scalar, BX portrait left, CX portrait top -> paints
;         16/32px according to web_zoom. Out-of-panel geometry is rejected.
;         Preserves all general registers. ASCII text stays with NAV 13h.
;
; Font file is produced by build_unicode_font.py. Its fixed ranges and header
; are validated; reads are bounded. See UNICODE_NOTES.txt for integration.

%define SW_UNICODE_CACHE_COUNT 32
%define SW_UNICODE_CACHE_ENTRY 34

weber_utf8_decode:
    cmp si,bx
    jb .available
    stc
    ret
.available:
    push cx
    push dx
    push di
    xor ax,ax
    lodsb
    cmp al,80h
    jb .ok
    cmp al,0c2h
    jb .bad
    cmp al,0e0h
    jb .two
    cmp al,0f0h
    jb .three
    cmp al,0f4h
    ja .bad
    ; Validate a four-byte scalar, but use the visible unsupported-glyph box.
    mov di,si
    add di,3
    jc .bad
    cmp di,bx
    ja .bad
    mov dl,[si]
    cmp dl,80h
    jb .bad
    cmp dl,0bfh
    ja .bad
    cmp al,0f0h
    jne .four_max
    cmp dl,90h
    jb .bad
.four_max:
    cmp al,0f4h
    jne .four_tail
    cmp dl,8fh
    ja .bad
.four_tail:
    mov dl,[si+1]
    and dl,0c0h
    cmp dl,80h
    jne .bad
    mov dl,[si+2]
    and dl,0c0h
    cmp dl,80h
    jne .bad
    add si,3
    jmp .bad
.two:
    mov cx,1
    and ax,1fh
    jmp .continuations
.three:
    cmp si,bx
    jae .bad
    mov dl,[si]
    cmp al,0e0h
    jne .surrogate
    cmp dl,0a0h
    jb .bad
.surrogate:
    cmp al,0edh
    jne .three_mask
    cmp dl,09fh
    ja .bad
.three_mask:
    mov cx,2
    and ax,0fh
.continuations:
    mov di,si
    add di,cx
    jc .bad
    cmp di,bx
    ja .bad
.next:
    mov dl,[si]
    and dl,0c0h
    cmp dl,80h
    jne .bad
    mov dl,[si]
    and dx,3fh
    shl ax,1
    shl ax,1
    shl ax,1
    shl ax,1
    shl ax,1
    shl ax,1
    or ax,dx
    inc si
    loop .next
    jmp .ok
.bad:
    mov ax,0fffdh
.ok:
    pop di
    pop dx
    pop cx
    clc
    ret

weber_utf8_encode:
    push ax
    push bx
    push dx
    cmp ax,0d800h
    jb .valid
    cmp ax,0dfffh
    ja .valid
    mov ax,0fffdh
.valid:
    mov dx,ax
    mov cx,1
    cmp ax,80h
    jb .last
    mov cx,2
    cmp ax,800h
    jb .two
    mov cx,3
    mov al,dh
    shr al,1
    shr al,1
    shr al,1
    shr al,1
    or al,0e0h
    mov [di],al
    inc di
    mov ax,dx
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    and al,3fh
    or al,80h
    jmp .prefix
.two:
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    shr ax,1
    or al,0c0h
.prefix:
    mov [di],al
    inc di
    mov al,dl
    and al,3fh
    or al,80h
.last:
    mov [di],al
    inc di
    pop dx
    pop bx
    pop ax
    ret

weber_unicode_width:
    cmp ax,32
    jb .replacement
    cmp ax,126
    jbe .ascii
    mov ax,16
    cmp word [web_zoom],0
    je .done
    mov ax,32
.done:
    ret
.replacement:
    mov ax,'?'
.ascii:
    jmp weber_ui_glyph_width

weber_unicode_open:
    push bx
    push cx
    push dx
    cmp word [sw_font_handle],0ffffh
    jne .success
    mov byte [sw_font_attempted],1
    mov ax,3d00h
    mov dx,sw_font_name
    int 21h
    jc .error
    mov [sw_font_handle],ax
    mov bx,ax
    mov dx,sw_font_header
    mov cx,16
    mov ah,3fh
    int 21h
    jc .invalid
    cmp ax,16
    jne .invalid
    cmp word [sw_font_header],'SW'
    jne .invalid
    cmp word [sw_font_header+2],'U1'
    jne .invalid
    cmp word [sw_font_header+4],1
    jne .invalid
    cmp word [sw_font_header+6],32
    jne .invalid
    cmp word [sw_font_header+8],6
    jne .invalid
    cmp word [sw_font_header+12],64
    jne .invalid
    cmp word [sw_font_header+14],0
    jne .invalid
    ; Invalidate cached codepoints when a font is reopened after card change.
    mov bx,sw_font_cache
    mov cx,SW_UNICODE_CACHE_COUNT
.invalidate:
    mov word [bx],0ffffh
    add bx,SW_UNICODE_CACHE_ENTRY
    loop .invalidate
.success:
    xor ax,ax
    jmp .done
.invalid:
    mov bx,[sw_font_handle]
    mov ah,3eh
    int 21h
    mov word [sw_font_handle],0ffffh
.error:
    mov ax,1
.done:
    pop dx
    pop cx
    pop bx
    ret

weber_unicode_close:
    push ax
    push bx
    mov bx,[sw_font_handle]
    cmp bx,0ffffh
    je .done
    mov ah,3eh
    int 21h
.done:
    mov word [sw_font_handle],0ffffh
    mov byte [sw_font_attempted],0
    ; A cached glyph is fine until explicitly reopened, which invalidates it.
    pop bx
    pop ax
    ret

weber_unicode_glyph:
    push ax
    push bx
    push cx
    push dx
    push di
    mov [sw_glyph_code],ax
    mov si,sw_font_ranges
    mov cx,6
.range:
    cmp ax,[si]
    jb .next_range
    cmp ax,[si+2]
    jbe .found
.next_range:
    add si,8
    loop .range
    jmp .missing
.found:
    ; Fixed32-byte slots use a32-bit DOS seek; no64KB file-offset truncation.
    sub ax,[si]
    mov dx,32
    mul dx
    add ax,[si+4]
    adc dx,[si+6]
    mov [sw_seek_low],ax
    mov [sw_seek_high],dx
    cmp byte [sw_font_attempted],0
    jne .opened
    call weber_unicode_open
.opened:
    cmp word [sw_font_handle],0ffffh
    je .missing
    mov ax,[sw_glyph_code]
    and ax,SW_UNICODE_CACHE_COUNT-1
    mov dx,SW_UNICODE_CACHE_ENTRY
    mul dx
    mov di,sw_font_cache
    add di,ax
    mov ax,[sw_glyph_code]
    cmp [di],ax
    je .cached
    mov word [di],0ffffh
    mov bx,[sw_font_handle]
    mov cx,[sw_seek_high]
    mov dx,[sw_seek_low]
    mov ax,4200h
    int 21h
    jc .io_error
    lea dx,[di+2]
    mov cx,32
    mov ah,3fh
    int 21h
    jc .io_error
    cmp ax,32
    jne .io_error
    mov ax,[sw_glyph_code]
    mov [di],ax
.cached:
    lea si,[di+2]
    jmp .done
.io_error:
    ; A removed/bad card should not trigger another failing DOS read for every
    ; character. Explicit close/open after reinsertion retries and clears cache.
    mov bx,[sw_font_handle]
    mov ah,3eh
    int 21h
    mov word [sw_font_handle],0ffffh
.missing:
    mov si,sw_missing_glyph
.done:
    pop di
    pop dx
    pop cx
    pop bx
    pop ax
    ret

weber_unicode_draw:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    push es
    mov dx,16
    cmp word [web_zoom],0
    je .bounds
    mov dx,32
.bounds:
    mov di,200
    sub di,dx
    cmp bx,di
    ja .done
    mov di,640
    sub di,dx
    cmp cx,di
    ja .done
    mov [sw_draw_x],bx
    mov [sw_draw_y],cx
    mov [sw_draw_size],dx
    call weber_unicode_glyph
    push ds
    pop es
    cld
    mov di,sw_bitmap+5
    cmp word [sw_draw_size],32
    je .large
    mov word [sw_bitmap],2
    mov word [sw_bitmap+2],16
    mov cx,16
    rep movsw
    jmp .paint
.large:
    mov word [sw_bitmap],4
    mov word [sw_bitmap+2],32
    mov cx,16
.row:
    ; Expand each source bit to two adjacent ink bits; duplicate each row.
    lodsb
    call sw_expand_byte
    mov [di],dh
    mov [di+1],dl
    mov [di+4],dh
    mov [di+5],dl
    lodsb
    call sw_expand_byte
    mov [di+2],dh
    mov [di+3],dl
    mov [di+6],dh
    mov [di+7],dl
    add di,8
    loop .row
.paint:
    mov ax,[sw_draw_y]
    mov [nav_serv+4],ax
    mov ax,200
    sub ax,[sw_draw_x]
    sub ax,[sw_draw_size]
    mov [nav_serv+6],ax
    mov [nav_serv+8],ds
    mov word [nav_serv+10],sw_bitmap
    mov word [nav_serv+12],1
    mov ax,0bh
    call web_service
.done:
    pop es
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; AL eight bits -> DX sixteen doubled bits. Preserve the row-loop CX.
sw_expand_byte:
    push cx
    xor dx,dx
    mov cx,8
.bit:
    shl dx,1
    shl dx,1
    shl al,1
    jnc .zero
    or dl,3
.zero:
    loop .bit
    pop cx
    ret

sw_font_name db 'D:\SWCJK16.FNT',0
sw_font_handle dw 0ffffh
sw_font_attempted db 0
sw_font_header times 16 db 0
sw_glyph_code dw 0
sw_seek_low dw 0
sw_seek_high dw 0
sw_draw_x dw 0
sw_draw_y dw 0
sw_draw_size dw 0
; File header16bytes + six8byte directory entries =64bytes.
sw_font_ranges:
    dw 2000h,206fh
    dd 64
    dw 3000h,303fh
    dd 3648
    dw 3400h,4dbfh
    dd 5696
    dw 4e00h,9fffh
    dd 216640
    dw 0f900h,0faffh
    dd 888384
    dw 0ff00h,0ffefh
    dd 904768
; A plain, locally created outline denotes missing/unsupported characters.
sw_missing_glyph:
    db 0,0,07fh,0feh
    times 12 db 040h,02h
    db 07fh,0feh,0,0
sw_bitmap dw 2,16
          db 0
          times 128 db 0
sw_font_cache times SW_UNICODE_CACHE_COUNT*SW_UNICODE_CACHE_ENTRY db 0ffh
