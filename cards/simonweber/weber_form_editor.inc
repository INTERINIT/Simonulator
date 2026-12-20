; Stock PCE is a separate foreground DOS process. A bounded, versioned card
; handoff resumes the form without re-fetching the page or auto-submitting it.
; The temp files are plaintext (including passwords) until return/cleanup.
web_form_edit:
    mov al, [wf_current]
    call wf_record
    mov dx, wf_edit_file
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc .failed
    mov bx, ax
    mov dx, di
    add dx, WF_VALUE
    mov si, dx
    xor cx, cx
.length:
    cmp byte [si], 0
    je .write
    inc si
    inc cx
    cmp cx, 95
    jb .length
.write:
    ; PCE builds editable body nodes from file lines. A zero-byte file creates
    ; only its protected heading/separator, so every key gives a reject beep.
    ; Supply an empty DOS text line, not placeholder text or a ROM patch.
    ; Restore already removes CR/LF, preserving an untouched field as empty.
    or cx, cx
    jnz .write_line
    mov dx, wf_empty_line
    mov cx, 2
.write_line:
    call wf_write_exact
    pushf
    mov ah, 3eh
    int 21h
    popf
    jc .failed
    mov dx, wf_state_file
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc .failed
    mov bx, ax
    mov dx, wf_signature
    mov cx, 8
    call wf_write_exact
    jc .close_failed
    mov dx, wf_state
    mov cx, wf_state_end-wf_state
    call wf_write_exact
    jc .close_failed
    mov dx, html_length
    mov cx, 2
    call wf_write_exact
    jc .close_failed
    mov dx, html_buffer
    mov cx, [html_length]
    call wf_write_exact
    jc .close_failed
    mov dx, fetched_url
    mov cx, 256
    call wf_write_exact
    jc .close_failed
    mov ah, 3eh
    int 21h
    jc .failed
    mov bx, wf_edit_command
    jmp weber_ui_launch
.close_failed:
    mov ah, 3eh
    int 21h
.failed:
    call web_form_clean
    stc
    ret

wf_write_exact:
    mov ah, 40h
    int 21h
    jc .done
    cmp ax, cx
    je .done
    stc
.done:
    ret
wf_read_exact:
    mov ah, 3fh
    int 21h
    jc .done
    cmp ax, cx
    je .done
    stc
.done:
    ret

web_form_restore:
    push ds
    pop es
    mov dx, wf_state_file
    mov ax, 3d00h
    int 21h
    jc .absent
    mov bx, ax
    mov dx, wf_restore_magic
    mov cx, 8
    call wf_read_exact
    jc .invalid
    mov si, wf_signature
    mov di, wf_restore_magic
    repe cmpsb
    jne .invalid
    mov dx, wf_state
    mov cx, wf_state_end-wf_state
    call wf_read_exact
    jc .invalid
    cmp byte [wf_supported], 1
    jne .invalid
    cmp byte [wf_is_post], 1
    ja .invalid
    cmp byte [wf_count], 1
    jb .invalid
    cmp byte [wf_count], WF_FIELDS
    ja .invalid
    mov al, [wf_current]
    cmp al, [wf_count]
    jae .invalid
    mov byte [wf_action_url+255], 0
    mov dx, html_length
    mov cx, 2
    call wf_read_exact
    jc .invalid
    cmp word [html_length], WEB_BODY_MAX
    ja .invalid
    mov dx, html_buffer
    mov cx, [html_length]
    call wf_read_exact
    jc .invalid
    mov di, html_buffer
    add di, [html_length]
    mov byte [di], 0
    mov dx, fetched_url
    mov cx, 256
    call wf_read_exact
    jc .invalid
    mov byte [fetched_url+255], 0
    mov ah, 3eh
    int 21h
    ; Make every card-provided field safe to traverse even after corruption.
    xor cx, cx
.bound:
    mov al, cl
    call wf_record
    mov byte [di+33], 0
    mov byte [di+WF_RECORD-1], 0
    inc cx
    cmp cx, WF_FIELDS
    jb .bound
    mov dx, wf_edit_file
    mov ax, 3d00h
    int 21h
    jc .restored
    mov bx, ax
    mov al, [wf_current]
    call wf_record
    add di, WF_VALUE
    mov dx, di
    mov cx, 95
    mov ah, 3fh
    int 21h
    jc .close_edit
    add di, ax
    mov byte [di], 0
    mov si, dx
.trim:
    lodsb
    or al, al
    jz .close_edit
    cmp al, 32
    jae .trim
    mov byte [si-1], 0           ; line terminators never become field bytes
.close_edit:
    mov ah, 3eh
    int 21h
.restored:
    call web_form_clean
    mov al, [wf_current]
    call wf_record
    call web_form_label
    mov si, fetched_url
    mov di, weber_url
    call web_copy_url
    mov byte [http_plain], 0
    mov word [weber_stage], 4
    mov byte [wf_restored], 1
    mov ax, [wf_return_view]
    and ax, 1
    mov [full_screen], ax
    mov ax, [wf_return_zoom]
    and ax, 1
    mov [zoom_index], ax
    mov ax, [wf_return_menu]
    cmp ax, 2
    je .menu_valid
    xor ax, ax
.menu_valid:
    mov [menu_open], ax
    call weber_ui_set_menu
    ret
.invalid:
    mov ah, 3eh
    int 21h
    mov byte [wf_supported], 0
    call web_form_clean
    call web_set_welcome
.absent:
    ret

; A field on a later text page must remain visible after PCE returns. Reflow
; first, then locate its NEW range, rather than reuse a stale byte offset.
web_form_return_scroll:
    cmp byte [wf_restored], 1
    jne .done
    mov byte [wf_restored], 0
    cmp word [menu_open], 0
    jne .done
    xor bx, bx
    mov bl, [wf_current]
    shl bx, 1
    mov ax, [field_text_start+bx]
    mov [wf_return_target], ax
.page:
    mov ax, [next_page_offset]
    or ax, ax
    jz .draw
    cmp ax, [wf_return_target]
    ja .draw
    mov bx, [page_index]
    cmp bx, 2046
    jae .draw
    add bx, 2
    mov [page_index], bx
    mov [page_history+bx], ax
    call weber_make_page
    call web_update_interactive
    jmp .page
.draw:
    call weber_ui_redraw
.done:
    ret

web_form_clean:
    mov dx, wf_state_file
    mov ah, 41h
    int 21h
    mov dx, wf_edit_file
    mov ah, 41h
    int 21h
    ret

wf_signature db 'SWFORM04'
wf_restored db 0
wf_return_target dw 0
wf_restore_magic times 8 db 0
wf_empty_line db 13,10
wf_edit_file db 'D:\WEBEDIT.TXT',0
wf_state_file db 'D:\WEBSTATE.BIN',0
wf_edit_command db 'C:\PCE.EXE D:\WEBEDIT.TXT Field_value /M96',0
wf_help_stem db 'd:webfo',0
wf_empty_stem db 'd:webnf',0
