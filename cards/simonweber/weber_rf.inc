; IBM Simon native RF/data routing (8086-compatible NASM)
; Proven against original ROM, not guest RAM patches:
; INT15 A000: ES:BX -> status; +1 RF state, +2 bit1 POST/deck ready,
; +4 bit0 NO SERVICE / bit1 registered (not the power switch),
; +0Bh & 7 connector identification (GPIO0/1 and external ID2)
; INT15 A001: dial ASCIIZ ES:BX, DX=1 voice / DX=0 data
; INT15 A003: hang up. A004: phone power on. A008 BX=1: modem route
; INT15 A00C: reset COM2 modem (0172h bit1 pulse and MCR=0Bh)
; ROM F000:B613-B9B3, BA64-BAA5 and C0CB-C0FF
; Stock Mail uses A008/BX=1 then A00C and a 2000ms delay at 5AFFC
; in work/analysis/mail-runtime.bin. MODEMON power gating still needs
; physical-hardware validation; routing/reset alone is not proof of power
;
; Parent provides weber_number ASCIIZ, web_ticks (AX=ticks), web_idle
; Return AX=0 success, 1 busy, 2 registration timeout, 3 call timeout
; DS and all registers except AX are preserved by public entry points

weber_rf_connect:
    push bx
    push cx
    push dx
    push si
    push di
    push es
    push ds
    mov byte [cs:weber_rf_owned], 0
    call weber_rf_status
    mov al, [es:bx+1]
    cmp al, 66h
    je .busy
    cmp al, 6ah
    je .busy
    cmp al, 6bh
    je .busy
    test byte [es:bx+2], 2
    jnz .ready
    mov ax, 0a004h
    int 15h
    jc .registration_error
    ; Original PHONE 59FA4..5A01B waits for status+2 bit1 after A004.
    ; A004 only resets/tests the deck: 7F must then complete power-up.
    call web_ticks
    mov [cs:weber_rf_started], ax
.post_poll:
    call weber_rf_status
    test byte [es:bx+2], 2
    jnz .ready
    call web_idle
    call web_ticks
    sub ax, [cs:weber_rf_started]
    cmp ax, 91
    jb .post_poll
    jmp .registration_error
.ready:
    test byte [es:bx+4], 2
    jnz .wait_registration
    ; PHONE 5BBC1 sends ASCIIZ 7F via 59F84 -> INT15/A010 (5A1E7).
    ; Use that same firmware API, not a host registration shortcut.
    push cs
    pop es
    mov bx, weber_rf_power_command
    mov ax, 0a010h
    int 15h
.wait_registration:
    call web_ticks
    mov [cs:weber_rf_started], ax
.registered_poll:
    call weber_rf_status
    cmp byte [es:bx+1], 64h
    jne .registration_wait
    test byte [es:bx+4], 2
    jnz .dial
.registration_wait:
    call web_idle
    call web_ticks
    sub ax, [cs:weber_rf_started]
    cmp ax, 1092                 ; 60 seconds at standard BIOS tick rate
    jb .registered_poll
.registration_error:
    mov ax, 2
    jmp .done
.dial:
    push ds
    pop es
    mov bx, weber_number
    xor dx, dx                  ; data-call trailer 1Bh
    mov ax, 0a001h
    int 15h
    mov byte [cs:weber_rf_owned], 1
    call web_ticks
    mov [cs:weber_rf_started], ax
.call_poll:
    call weber_rf_status
    cmp byte [es:bx+1], 6bh
    je .connected
    call web_idle
    call web_ticks
    sub ax, [cs:weber_rf_started]
    cmp ax, 1092
    jb .call_poll
    mov ax, 0a003h
    int 15h
    mov byte [cs:weber_rf_owned], 0
    mov ax, 3
    jmp .done
.busy:
    mov ax, 1
    jmp .done
.connected:
    xor ax, ax
.done:
    pop ds
    pop es
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    ret

weber_rf_end:
    push ax
    push bx
    push cx
    push dx
    push es
    push ds
    cmp byte [cs:weber_rf_owned], 0
    je .done
    mov ax, 0a003h
    int 15h
    mov byte [cs:weber_rf_owned], 0
.done:
    pop ds
    pop es
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; Passive diagnostics: ES:BX still returns the ROM-owned status block.
; These application-local observations never alter BIOS RAM or RF state.
weber_rf_status:
    mov ax, 0a000h
    int 15h
    mov [cs:weber_rf_status_pointer], bx
    mov [cs:weber_rf_status_pointer+2], es
    mov al, [es:bx+1]
    mov [cs:weber_rf_last_state], al
    mov ax, [es:bx+2]
    mov [cs:weber_rf_last_flags], ax
    mov ax, [es:bx+4]
    mov [cs:weber_rf_last_service], ax
    ret

; Return AX=connector ID. A stock RJ11 connector has ID 000b; only
; classify by the observed API, never assume an external COM3 modem
weber_modem_connector:
    push bx
    push es
    mov ax, 0a000h
    int 15h
    mov al, [es:bx+0bh]
    and ax, 7
    pop es
    pop bx
    ret

weber_modem_prepare:
    push ax
    push bx
    push cx
    push dx
    push es
    push ds
    push si
    ; A000+0Ah is the BIOS audio-latch shadow (ROM A008 updates both it and
    ; the hardware latch). Derive a restorable native mode only when a
    ; candidate exactly reproduces the original byte. Never guess that
    ; every caller started in BX=0, nor write the firmware shadow directly.
    mov byte [cs:weber_modem_old_mode], 0ffh
    mov ax, 0a000h
    int 15h
    mov al, [es:bx+0ah]
    mov dl, [es:bx+0bh]
    and dl, 7
    xor si, si
    or dl, dl
    jz .find_mode
    mov si, 4
    cmp dl, 1
    je .find_mode
    mov si, 8
.find_mode:
    xor dx, dx
.candidate:
    mov ah, al
    or ah, 2fh
    and ah, [cs:weber_modem_route_masks+si]
    cmp ah, al
    je .save_mode
    inc si
    inc dl
    cmp dl, 4
    jb .candidate
    jmp .route
.save_mode:
    mov [cs:weber_modem_old_mode], dl
.route:
    mov byte [cs:weber_modem_prepared], 1
    mov ax, 0a008h
    mov bx, 1
    int 15h
    mov ax, 0a00ch
    int 15h
    call web_ticks
    mov [cs:weber_rf_started], ax
.settle:
    call web_idle
    call web_ticks
    sub ax, [cs:weber_rf_started]
    cmp ax, 37                  ; match original Mail's two-second settle
    jb .settle
    pop si
    pop ds
    pop es
    pop dx
    pop cx
    pop bx
    pop ax
    ret

weber_modem_restore:
    push ax
    push bx
    push dx
    push es
    push ds
    cmp byte [cs:weber_modem_prepared], 0
    je .done
    mov byte [cs:weber_modem_prepared], 0
    xor bx, bx
    mov bl, [cs:weber_modem_old_mode]
    cmp bl, 4
    jae .done                    ; not representable: do not invent a mode
    mov ax, 0a008h
    int 15h
.done:
    pop ds
    pop es
    pop dx
    pop bx
    pop ax
    ret

weber_rf_owned db 0
weber_rf_started dw 0
weber_rf_power_command db 7fh,0
weber_rf_observer db 'WRF0'
weber_rf_last_state db 0
weber_rf_last_flags dw 0
weber_rf_last_service dw 0
weber_rf_status_pointer dw 0,0
weber_modem_prepared db 0
weber_modem_old_mode db 0ffh
; ROM table F000:B5B2 -> B7CD,B811,B83B,B865; see B7D4..B887.
; For connector ID0, ID1 and all other IDs, ordered native mode 0..3.
weber_modem_route_masks db 0feh,0f7h,0fdh,0f7h
                       db 0dfh,0f7h,0dfh,0efh
                       db 0fbh,0f7h,0fdh,0efh
