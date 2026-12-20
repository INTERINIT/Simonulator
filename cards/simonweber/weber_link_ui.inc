; Inline links and GET/POST fields, using Navigator objects and drawing services.
; Included before the object table: all persistent data must precede NAV's
; post-terminator scratch. No framebuffer writes or replacement input loop.
;
; set_links: AX=viewport byte offset in document_text, CX=0..8 link count,
;            DS:SI=start words, DS:DI=end words, half-open byte ranges.
; set_forms: DS:SI=four start words, DS:DI=four end words,
;            AX=submit start, BX=submit end. Empty ranges are inactive.
; Both setters preserve general registers and copy application metadata.
; link_index: AX=event80h..9Fh -> AX=item index, DX=kind (0=link,1=field,
;             2=submit), CF=0. Invalid/hidden regions return CF=1.
; build/draw are called by weber_ui_redraw. Text currently follows the main
; browser's ASCII formatter; a future UTF-8 renderer must share its advances.

weber_ui_set_links:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    mov [web_hit_page_offset],ax
    cmp cx,8
    jbe .count
    mov cx,8
.count:
    mov [web_hit_link_count],cx
    xor bx,bx
.copy:
    cmp bx,16
    jae .done
    xor ax,ax
    xor dx,dx
    jcxz .store
    mov ax,[si]
    mov dx,[di]
    add si,2
    add di,2
    dec cx
.store:
    mov [web_hit_link_start+bx],ax
    mov [web_hit_link_end+bx],dx
    add bx,2
    jmp .copy
.done:
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

weber_ui_set_forms:
    push ax
    push bx
    push cx
    push si
    push di
    mov [web_hit_submit_start],ax
    mov [web_hit_submit_end],bx
    xor bx,bx
    mov cx,4
.copy:
    mov ax,[si]
    mov [web_hit_field_start+bx],ax
    mov ax,[di]
    mov [web_hit_field_end+bx],ax
    add si,2
    add di,2
    add bx,2
    loop .copy
    pop di
    pop si
    pop cx
    pop bx
    pop ax
    ret

weber_ui_link_index:
    cmp word [web_menu_view],0
    jne .invalid
    sub ax,0080h
    cmp ax,[web_hit_count]
    jae .invalid
    push bx
    mov bx,ax
    xor dx,dx
    mov dl,[web_hit_kind+bx]
    xor ax,ax
    mov al,[web_hit_index+bx]
    pop bx
    clc
    ret
.invalid:
    stc
    ret

weber_ui_build_hit_regions:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    mov word [web_hit_count],0
    mov bx,web_hit_objects
    mov cx,WEB_HIT_REGION_COUNT
.hide:
    call web_hide_object
    add bx,34
    loop .hide
    cmp word [web_menu_view],0
    jne .done
    mov ax,[web_objects+6*34+4]
    add ax,[web_objects+6*34+18]
    mov [web_hit_y],ax
    mov ax,199
    sub ax,[web_objects+6*34+6]
    sub ax,[web_objects+6*34+20]
    mov [web_hit_origin],ax
    mov ax,[web_objects+6*34+22]
    mov [web_hit_line_height],ax
    call weber_ui_line_pixels
    mov [web_hit_pixel_limit],ax
    mov ax,[web_hit_page_offset]
    mov [web_hit_position],ax
    mov word [web_hit_x],0
    mov word [web_hit_run_kind],0ffffh
    mov si,weber_page
.character:
    lodsb
    or al,al
    jz .last
    cmp si,weber_page+2048
    jae .last
    cmp al,10
    je .newline
    mov [web_hit_character],al
    mov ax,[web_hit_position]
    call web_hit_owner
    cmp dx,[web_hit_run_kind]
    jne .new_run
    cmp ax,[web_hit_run_index]
    je .width
.new_run:
    call web_hit_emit
    mov [web_hit_run_kind],dx
    mov [web_hit_run_index],ax
    mov ax,[web_hit_x]
    mov [web_hit_run_x],ax
.width:
    mov al,[web_hit_character]
    call weber_ui_glyph_width
    add ax,[web_hit_x]
    cmp ax,[web_hit_pixel_limit]
    jbe .bounded
    mov ax,[web_hit_pixel_limit]
.bounded:
    mov [web_hit_x],ax
    inc word [web_hit_position]
    jmp .character
.newline:
    call web_hit_emit
    mov word [web_hit_run_kind],0ffffh
    mov word [web_hit_x],0
    mov ax,[web_hit_line_height]
    add [web_hit_y],ax
    inc word [web_hit_position]
    jmp .character
.last:
    call web_hit_emit
.done:
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; AX=document byte offset -> AX=index, DX=kind orFFFFh. Fields have priority
; over anchors; a form placeholder cannot accidentally activate an outer link.
web_hit_owner:
    push bx
    xor bx,bx
    mov dx,1
.field:
    cmp ax,[web_hit_field_start+bx]
    jb .next_field
    cmp ax,[web_hit_field_end+bx]
    jb .found
.next_field:
    add bx,2
    cmp bx,8
    jb .field
    mov dx,2
    cmp ax,[web_hit_submit_start]
    jb .links
    cmp ax,[web_hit_submit_end]
    jb .submit
.links:
    xor bx,bx
    xor dx,dx
.link:
    cmp ax,[web_hit_link_start+bx]
    jb .next_link
    cmp ax,[web_hit_link_end+bx]
    jb .found
.next_link:
    add bx,2
    cmp bx,16
    jb .link
    mov dx,0ffffh
    xor ax,ax
    pop bx
    ret
.found:
    mov ax,bx
    shr ax,1
    pop bx
    ret
.submit:
    xor ax,ax
    pop bx
    ret

; Turn a contiguous same-owner run into an actual native object. Every line
; fragment has its own event and maps back to the same original item index.
web_hit_emit:
    push ax
    push bx
    push cx
    push dx
    push di
    cmp word [web_hit_run_kind],0ffffh
    je .done
    mov bx,[web_hit_count]
    cmp bx,WEB_HIT_REGION_COUNT
    jae .done
    mov cx,[web_hit_x]
    sub cx,[web_hit_run_x]
    jbe .done
    mov ax,[web_hit_y]
    add ax,[web_hit_line_height]
    cmp ax,528
    ja .done
    cmp word [web_full_view],0
    jne .map
    cmp ax,479
    ja .done
.map:
    mov ax,[web_hit_run_kind]
    mov [web_hit_kind+bx],al
    mov ax,[web_hit_run_index]
    mov [web_hit_index+bx],al
    mov ax,bx
    mov dx,34
    mul dx
    mov di,web_hit_objects
    add di,ax
    mov ax,[web_hit_y]
    mov dx,[web_hit_line_height]
    mov bx,[web_hit_run_x]
    add bx,[web_hit_origin]
    mov word [di+2],0020h
    cmp word [web_hit_run_kind],0
    je .geometry
    ; One blank HTML row on each side supplies vertical room for an ordinary
    ; text-field frame. Use NAV's own thin rectangle, not a custom bitmap.
    sub ax,3
    add dx,6
    mov bx,[web_hit_origin]
    inc bx
    mov cx,[web_hit_pixel_limit]
    sub cx,2
    mov word [di+2],0022h
.geometry:
    mov [di+4],ax
    mov ax,199
    sub ax,bx
    mov [di+6],ax
    mov [di+8],dx
    mov [di+10],cx
    inc word [web_hit_count]
.done:
    pop di
    pop dx
    pop cx
    pop bx
    pop ax
    ret

weber_ui_draw_link_lines:
    push ax
    push bx
    push cx
    push si
    cmp word [web_menu_view],0
    jne .done
    mov cx,[web_hit_count]
    jcxz .done
    mov si,web_hit_objects
    xor bx,bx
.region:
    cmp byte [web_hit_kind+bx],0
    jne .next
    mov ax,[si+4]
    add ax,[si+8]
    dec ax
    mov [nav_serv+4],ax
    mov ax,[si+6]
    mov [nav_serv+6],ax
    mov word [nav_serv+8],1
    mov ax,[si+10]
    dec ax
    mov [nav_serv+10],ax
    ; Native AND-clear draws black without XOR-erasing a descender that
    ; already occupies the bottom pixel of this native13/24-pixel line cell.
    mov word [nav_serv+12],1
    mov ax,5
    call web_service
.next:
    add si,34
    inc bx
    loop .region
.done:
    pop si
    pop cx
    pop bx
    pop ax
    ret

web_hit_page_offset dw 0
web_hit_link_count dw 0
web_hit_link_start times 8 dw 0
web_hit_link_end times 8 dw 0
web_hit_field_start times 4 dw 0
web_hit_field_end times 4 dw 0
web_hit_submit_start dw 0
web_hit_submit_end dw 0
web_hit_count dw 0
web_hit_index times WEB_HIT_REGION_COUNT db 0
web_hit_kind times WEB_HIT_REGION_COUNT db 0
web_hit_position dw 0
web_hit_origin dw 0
web_hit_line_height dw 0
web_hit_pixel_limit dw 0
web_hit_x dw 0
web_hit_y dw 0
web_hit_run_kind dw 0ffffh
web_hit_run_index dw 0
web_hit_run_x dw 0
web_hit_character db 0
