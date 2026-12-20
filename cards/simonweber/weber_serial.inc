; COM2 data path for IBM Simon / Cirrus CL-MD1224.
; Own IRQ3 only for the foreground data transaction. Navigator/BIOS COM1 RF
; handling stays installed. The former vector, PIC mask and UART state are
; restored before returning to the native page. This code uses no host calls.

web_ticks:
    ; Read the standard 18.2065 Hz BIOS tick word without consuming the
    ; midnight flag (INT1A/AH00 clears that flag, which DOS also needs).
    push es
    mov ax, 40h
    mov es, ax
    mov ax, [es:006ch]
    pop es
    ret

web_idle:
    ; IRQs remain enabled so RF, RTC, digitizer and our COM2 RX keep working.
    ; Do not HLT here: the original data modem is an 8250 with a one-byte RBR.
    sti
    ret

; Snapshot BEFORE A00C resets the modem. We temporarily mask IRQ3 and
; replace its vector, but leave the resident INT14 driver's enable flag and
; receive ring untouched. AH81/AH82 are not a lossless save/restore pair:
; AH81 changes the vector/PIC, while AH82 resets baud and framing to defaults.
web_uart_save:
    cmp byte [uart_owned], 0
    jne .already
    push es
    pushf
    cli
    in al, 21h
    mov [old_pic], al
    or al, 8
    out 21h, al
    mov dx, 02fbh
    in al, dx
    mov [old_lcr], al
    and al, 7fh
    out dx, al
    mov dx, 02f9h
    in al, dx
    mov [old_ier], al
    xor al, al
    out dx, al
    mov dx, 02fch
    in al, dx
    mov [old_mcr], al
    mov dx, 02fbh
    mov al, 83h
    out dx, al
    mov dx, 02f8h
    in al, dx
    mov [old_dll], al
    inc dx
    in al, dx
    mov [old_dlm], al
    mov dx, 02fbh
    mov al, [old_lcr]
    out dx, al
    popf
    mov ax, 350bh
    int 21h
    mov [old_irq3], bx
    mov [old_irq3+2], es
    mov ax, 250bh
    mov dx, web_irq3
    int 21h
    mov byte [uart_owned], 1
    pop es
.already:
    ret

web_uart_open:
    call web_uart_save
    pushf
    cli
    mov dx, 02fbh
    mov al, 83h
    out dx, al
    mov dx, 02f8h
    mov al, 48                    ; 115200 / 48 = 2400 baud
    out dx, al
    inc dx
    xor al, al
    out dx, al
    mov dx, 02fbh
    mov al, 3                     ; 8N1, DLAB clear
    out dx, al
    in al, 21h
    and al, 0f7h
    out 21h, al
    mov word [rx_head], 0
    mov word [rx_tail], 0
    mov byte [rx_overflow], 0
    mov dx, 02fch
    mov al, 0bh
    out dx, al
    mov dx, 02f9h
    mov al, 1
    out dx, al
    popf
    ret

web_uart_close:
    cmp byte [uart_owned], 0
    je .done
    pushf
    cli
    mov dx, 02fbh
    in al, dx
    and al, 7fh
    out dx, al
    mov dx, 02f9h
    xor al, al
    out dx, al
    in al, 21h
    or al, 8
    out 21h, al
    popf
    push ds
    mov dx, [old_irq3]
    mov ds, [old_irq3+2]
    mov ax, 250bh
    int 21h
    pop ds
    pushf
    cli
    mov dx, 02fbh
    mov al, 83h
    out dx, al
    mov dx, 02f8h
    mov al, [old_dll]
    out dx, al
    inc dx
    mov al, [old_dlm]
    out dx, al
    mov dx, 02fbh
    mov al, [old_lcr]
    and al, 7fh
    out dx, al
    mov dx, 02fch
    mov al, [old_mcr]
    out dx, al
    mov dx, 02f9h
    mov al, [old_ier]
    out dx, al
    mov dx, 02fbh
    mov al, [old_lcr]              ; also restore the original DLAB state
    out dx, al
    ; Restore IRQ3's original mask bit without changing other live IRQs.
    in al, 21h
    and al, 0f7h
    mov ah, [old_pic]
    and ah, 8
    or al, ah
    out 21h, al
    popf
    mov byte [uart_owned], 0
.done:
    ret

web_irq3:
    push ax
    push bx
    push dx
    push ds
    push cs
    pop ds
.drain:
    mov dx, 02fdh
    in al, dx
    test al, 1
    jz .ack
    mov dx, 02f8h
    in al, dx
    mov bx, [rx_head]
    mov [rx_ring+bx], al
    inc bx
    and bx, 2047
    cmp bx, [rx_tail]
    je .overflow
    mov [rx_head], bx
    jmp .drain
.overflow:
    mov byte [rx_overflow], 1
    jmp .drain
.ack:
    mov al, 20h
    out 20h, al
    pop ds
    pop dx
    pop bx
    pop ax
    iret

; Return AL byte, CF clear, or CF set if no byte (nonblocking).
web_get_byte:
    push bx
    pushf
    cli
    mov bx, [rx_tail]
    cmp bx, [rx_head]
    je .empty
    mov al, [rx_ring+bx]
    inc bx
    and bx, 2047
    mov [rx_tail], bx
    popf
    pop bx
    clc
    ret
.empty:
    popf
    pop bx
    stc
    ret

; AL character, CF on timeout. Honor both THRE and CTS.
web_put_byte:
    push ax
    push bx
    push dx
    mov bl, al
    call web_ticks
    mov [tx_started], ax
.wait:
    mov dx, 02fdh
    in al, dx
    test al, 20h
    jz .timeout_check
    inc dx
    in al, dx
    test al, 10h
    jz .timeout_check
    mov dx, 02f8h
    mov al, bl
    out dx, al
    pop dx
    pop bx
    pop ax
    clc
    ret
.timeout_check:
    call web_idle
    call web_ticks
    sub ax, [tx_started]
    cmp ax, 55
    jb .wait
    pop dx
    pop bx
    pop ax
    stc
    ret

web_send_string:
    lodsb
    or al, al
    jz .done
    call web_put_byte
    jc .done
    jmp web_send_string
.done:
    ret

; Read a nonempty CR/LF-terminated modem response with CX ticks total limit.
web_read_line:
    mov [line_timeout], cx
    call web_ticks
    mov [line_started], ax
    mov di, modem_line
    mov bx, 127
.loop:
    call web_ticks
    sub ax, [line_started]
    cmp ax, [line_timeout]
    jae .timeout
    call web_get_byte
    jc .no_data
    cmp al, 13
    je .eol
    cmp al, 10
    je .eol
    or bx, bx
    jz .loop
    mov [di], al
    inc di
    dec bx
    jmp .loop
.eol:
    cmp di, modem_line
    je .loop
    mov byte [di], 0
    clc
    ret
.no_data:
    call web_idle
    jmp .loop
.timeout:
    mov byte [di], 0
    stc
    ret

web_modem_command:
    call web_send_string
    jc .done
    call web_ticks
    mov [command_started], ax
.next:
    call web_ticks
    sub ax, [command_started]
    cmp ax, 91
    jae .failed
    mov cx, 91
    sub cx, ax
    call web_read_line
    jc .done
    cmp word [modem_line], 'OK'
    jne .numeric
    cmp byte [modem_line+2], 0
    je .ok
.numeric:
    cmp byte [modem_line], '0'
    jne .echo
    cmp byte [modem_line+1], 0
    je .ok
.echo:
    cmp word [modem_line], 'AT'
    je .next
.failed:
    stc
    ret
.ok:
    clc
.done:
    ret

; CX total deadline in BIOS ticks; accept CONNECT, optionally with a speed,
; and skip echoed AT commands without restarting the overall deadline.
web_await_connect:
    mov [connect_timeout], cx
    call web_ticks
    mov [command_started], ax
.next:
    call web_ticks
    sub ax, [command_started]
    cmp ax, [connect_timeout]
    jae .failed
    mov cx, [connect_timeout]
    sub cx, ax
    call web_read_line
    jc .failed
    cmp word [modem_line], 'AT'
    je .next
    cmp word [modem_line], 'CO'
    jne .failed
    cmp word [modem_line+2], 'NN'
    jne .failed
    cmp word [modem_line+4], 'EC'
    jne .failed
    cmp byte [modem_line+6], 'T'
    jne .failed
    cmp byte [modem_line+7], 0
    je .connected
    cmp byte [modem_line+7], ' '
    jne .failed
.connected:
    clc
    ret
.failed:
    stc
    ret

web_delay:
    push ax
    push bx
    call web_ticks
    mov bx, ax
.loop:
    call web_idle
    call web_ticks
    sub ax, bx
    cmp ax, cx
    jb .loop
    pop bx
    pop ax
    ret

web_modem_hang:
    cmp byte [modem_connected], 0
    je .command_mode
    ; Carrier may already have dropped after the HTTP response. In that
    ; case +++ would become a malformed command, so check the real DCD pin.
    mov dx, 02feh
    in al, dx
    test al, 80h
    jz .command_mode
    mov cx, 24
    call web_delay
    mov si, escape_command
    call web_send_string
    mov cx, 24
    call web_delay
    ; Consume the escape OK separately; otherwise it can be mistaken for
    ; ATH0's result and leave the hang-up reply in the restored NAV UART.
    mov cx, 37
    call web_read_line
.command_mode:
    mov si, hang_command
    call web_modem_command
    mov byte [modem_connected], 0
    ret

uart_owned db 0
modem_connected db 0
old_irq3 dw 0,0
old_lcr db 0
old_ier db 0
old_mcr db 0
old_dll db 0
old_dlm db 0
old_pic db 0
rx_head dw 0
rx_tail dw 0
rx_overflow db 0
rx_ring times 2048 db 0
tx_started dw 0
line_started dw 0
line_timeout dw 0
command_started dw 0
connect_timeout dw 0
modem_line times 128 db 0
escape_command db '+++',0
hang_command db 'ATH0',13,0
