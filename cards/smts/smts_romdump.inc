; SMTS ROM dump services, 8086 / ROM-DOS compatible.
;
; Public near calls (CS = DS): smts_dump_bios, smts_dump_flash.
; AX = 0 on success, otherwise a DOS error, FF02h (not enough free space),
; FE01h (unsafe/unavailable mapper), or FE02h (all 000..999 names exist).
; DS, ES, BP and all other
; general registers are preserved.  smts_romdump_result_path points to the
; chosen ASCIIZ pathname; a failed write may leave an incomplete NEW .TMP
; file, but a .BIN name is published only after every byte is written.
;
; No ROM image is embedded here.  Every byte is read by the guest CPU from
; the VG230 ROM0 / ROM1 chip selects.  The 64 KiB reset BIOS alias is not
; sufficient: ROM0 has eight 16 KiB pages, ROM1 has sixty-four.
;
; Only the readable 6Ch mapper selector and 6Eh/6Fh page registers are
; changed.  The unrelated, write-only 26h VG230 selector is never touched.
; A0000h is borrowed under CLI for one 8 KiB copy, then completely restored
; before any DOS call or interrupt.  This avoids the LCD B8000h aperture,
; live NAV BIOS data at EF000h, and CardWare's B0000h / B4000h windows.

smts_dump_bios:
    push bx
    mov bx, 0010h                    ; sixteen 8 KiB pieces = 128 KiB
    mov ax, 00a0h                    ; enable mapping, chip select ROM0
    jmp smts_rd_enter

smts_dump_flash:
    push bx
    mov bx, 0080h                    ; 128 pieces = exactly 1 MiB
    mov ax, 00b0h                    ; enable mapping, chip select ROM1

smts_rd_enter:
    push cx
    push dx
    push si
    push di
    push bp
    push ds
    push es
    pushf
    cld
    mov [smts_rd_type], al
    mov [smts_rd_chunks], bx
    mov word [smts_rd_handle], 0ffffh
    mov word [smts_romdump_result_path], 0
    mov word [smts_rd_failure_detail], 1
    mov ax, cs
    mov [smts_rd_debug_cs], ax
    mov ax, ss
    mov [smts_rd_debug_ss], ax
    mov [smts_rd_debug_sp], sp

    ; This module's instructions and copy buffer must be in permanently
    ; mapped low RAM.  Refuse to borrow an aperture occupied by our stack.
    mov ax, smts_rd_end
    add ax, 15
    jc .unsafe
    mov cl, 4
    shr ax, cl
    mov cx, cs
    add ax, cx
    jc .unsafe
    cmp ax, 8000h
    ja .unsafe
    mov word [smts_rd_failure_detail], 2
    mov ax, ss
    cmp ax, 9000h                    ; conservative whole-stack-segment test
    jb .layout_ok
    cmp ax, 0a400h
    jb .unsafe
.layout_ok:
    mov word [smts_rd_failure_detail], 0
    call smts_rd_check_mapper
    or ax, ax
    jnz .finish

    ; Check free clusters before creating a file.  This keeps the official
    ; 1.8 MB card usable and does not silently truncate a full Flash dump.
    call smts_rd_check_space
    or ax, ax
    jnz .finish
    call smts_rd_make_directory
    or ax, ax
    jnz .finish

    mov dx, smts_rd_bios_path
    mov di, smts_rd_bios_digits
    cmp byte [smts_rd_type], 0a0h
    je .have_name
    mov dx, smts_rd_flash_path
    mov di, smts_rd_flash_digits
.have_name:
    mov [smts_romdump_result_path], dx
    mov byte [di], '0'
    mov byte [di+1], '0'
    mov byte [di+2], '0'
.create:
    ; Reserve a new basename only if neither its completed .BIN nor .TMP
    ; file exists.  Completed images are published by DOS rename below.
    push dx
    push di
    mov si, dx
    mov di, smts_rd_final_path
    push ds
    pop es
.copy_name:
    lodsb
    stosb
    or al, al
    jnz .copy_name
    mov byte [di-4], 'B'
    mov byte [di-3], 'I'
    mov byte [di-2], 'N'
    pop di
    mov dx, smts_rd_final_path
    mov ax, 4300h
    int 21h
    pop dx
    jnc .next_name
    cmp ax, 2                       ; file not found
    je .create_tmp
    cmp ax, 3                       ; path not found, let create report it
    jne .finish
.create_tmp:
    ; DOS 5Bh creates only if the name does not already exist.  Never use
    ; truncating 3Ch here: dumps may be the user's only physical-machine ROM.
    mov ax, 5b00h
    xor cx, cx
    int 21h
    jnc .created
    cmp ax, 80                       ; ERROR_FILE_EXISTS
    jne .finish
.next_name:
    inc byte [di+2]
    cmp byte [di+2], '9'
    jbe .create
    mov byte [di+2], '0'
    inc byte [di+1]
    cmp byte [di+1], '9'
    jbe .create
    mov byte [di+1], '0'
    inc byte [di]
    cmp byte [di], '9'
    jbe .create
    mov ax, 0fe02h
    jmp .finish
.created:
    mov [smts_rd_handle], ax
    mov word [smts_rd_piece], 0
.next_piece:
    call smts_rd_copy_piece
    mov bx, [smts_rd_handle]
    mov dx, smts_rd_buffer
    mov cx, 2000h
    mov ah, 40h
    int 21h
    jc .write_failed
    cmp ax, 2000h
    jne .disk_full
    inc word [smts_rd_piece]
    mov ax, [smts_rd_piece]
    cmp ax, [smts_rd_chunks]
    jb .next_piece
    mov bx, [smts_rd_handle]
    mov ah, 3eh
    int 21h
    jc .close_failed
    mov dx, [smts_romdump_result_path]
    mov di, smts_rd_final_path
    push ds
    pop es
    mov ah, 56h                     ; no-overwrite rename TMP -> BIN
    int 21h
    jc .finish
    mov word [smts_romdump_result_path], smts_rd_final_path
    xor ax, ax
    jmp .finish
.disk_full:
    mov ax, 0ff02h                   ; full card (also DOS short writes)
.write_failed:
    push ax
    mov bx, [smts_rd_handle]
    mov ah, 3eh
    int 21h
    jnc .closed_error
    ; A critical-error "Fail" can abort a close before DOS releases the
    ; handle.  Try once more so a later card removal is not held open.
    mov bx, [smts_rd_handle]
    mov ah, 3eh
    int 21h
.closed_error:
    pop ax                          ; preserve the original write error
    jmp .finish
.close_failed:
    push ax
    mov bx, [smts_rd_handle]
    mov ah, 3eh
    int 21h
    pop ax                          ; report the first close error, keep TMP
    jmp .finish
.unsafe:
    mov ax, 0fe01h
.finish:
    popf
    pop es
    pop ds
    pop bp
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    ret

smts_rd_check_space:
    mov dl, 4                       ; D: PC Card, independent of current drive
    mov ah, 36h
    int 21h
    cmp ax, 0ffffh
    je .bad_drive
    or ax, ax
    jz .bad_geometry
    or cx, cx
    jz .bad_geometry
    mul cx                          ; DX:AX = bytes per cluster
    or dx, dx
    jnz .large_cluster
    mov cx, ax
    mov dx, [smts_rd_chunks]
    shr dx, 1
    shr dx, 1
    shr dx, 1                       ; exact length in 64 KiB units
    xor ax, ax
    dec cx
    add ax, cx
    adc dx, 0                       ; ceil(length / cluster_bytes)
    inc cx
    cmp dx, cx                      ; protect DIV from quotient overflow
    jae .full
    div cx
    add ax, 2                       ; new DUMP directory + directory growth
    jc .full
    cmp bx, ax
    jb .full
    xor ax, ax
    ret
.large_cluster:
    ; 64 KiB clusters are legal on some DOS volumes, though never needed
    ; by an official Simon card.  Reject other implausible DOS geometries.
    cmp dx, 1
    jne .bad_geometry
    or ax, ax
    jnz .bad_geometry
    mov ax, [smts_rd_chunks]
    shr ax, 1
    shr ax, 1
    shr ax, 1
    add ax, 2                       ; same conservative directory reserve
    cmp bx, ax
    jb .full
    xor ax, ax
    ret
.bad_geometry:
    mov ax, 13                      ; ERROR_INVALID_DATA
    ret
.bad_drive:
    mov ax, 0ff05h                   ; invalid D: PC Card drive
    ret
.full:
    mov ax, 0ff02h
    ret

smts_rd_make_directory:
    mov dx, smts_rd_directory
    mov ah, 39h
    int 21h
    jnc .ok
    ; An existing directory commonly reports access denied, not a special
    ; already-exists error.  Accept it only after checking its attributes.
    push ax
    mov ax, 4300h
    int 21h
    jc .restore_error
    test cx, 10h
    jz .restore_error
    pop ax
.ok:
    xor ax, ax
    ret
.restore_error:
    pop ax
    ret

; Save a single aperture.  Caller holds interrupts disabled until restore.
smts_rd_save_map:
    in al, 6ch
    mov [smts_rd_saved_index], al
    mov al, 0a0h
    out 6ch, al
    in al, 6eh
    mov [smts_rd_saved_low], al
    in al, 6fh
    mov [smts_rd_saved_high], al
    ret

smts_rd_restore_map:
    mov al, 0a0h
    out 6ch, al
    mov al, [smts_rd_saved_low]
    out 6eh, al
    mov al, [smts_rd_saved_high]
    out 6fh, al
    mov al, [smts_rd_saved_index]
    out 6ch, al
    ret

; Verify that the global mapper is actually enabled without changing or
; guessing the unreadable 26h index.  Clone the running BIOS F0000h ROM0
; alias (or its RAM shadow) into the aperture and compare 32 bytes.  Simon's
; POST leaves the F0000h mapper entry disabled: this is the fixed hardware
; reset alias of ROM0 page zero, not a disabled global mapper.  The alias must
; contain something other than FFh, so an unmapped bus cannot pass the test.
smts_rd_check_mapper:
    pushf
    cli
    call smts_rd_save_map
    mov al, 0f0h
    out 6ch, al
    in al, 6eh
    mov bl, al
    in al, 6fh
    mov bh, al
    mov [smts_rd_debug_f0_low], bl
    mov [smts_rd_debug_f0_high], bh
    mov word [smts_rd_failure_detail], 3
    test al, 80h
    jnz .mapped_bios
    mov bx, 0a000h                   ; fixed reset alias: ROM0, physical zero
    jmp .alias_known
.mapped_bios:
    and al, 0f0h
    cmp al, 0a0h
    je .alias_known
    cmp al, 90h                     ; accept a legitimate BIOS RAM shadow
    jne .bad
.alias_known:
    mov al, 0a0h
    out 6ch, al
    mov al, bl
    out 6eh, al
    mov al, bh
    out 6fh, al
    push ds
    mov ax, 0f000h
    mov ds, ax
    mov ax, 0a000h
    mov es, ax
    xor si, si
    xor di, di
    mov cx, 32
    xor bx, bx
    mov word [cs:smts_rd_failure_detail], 4
.compare:
    lodsb
    mov [cs:smts_rd_debug_f0_byte], al
    mov ah, [es:di]
    mov [cs:smts_rd_debug_a0_byte], ah
    cmp al, [es:di]
    jne .unequal
    cmp al, 0ffh
    je .ff
    inc bx
.ff:
    inc di
    loop .compare
    pop ds
    mov word [smts_rd_failure_detail], 5
    or bx, bx
    jz .bad
    call smts_rd_restore_map
    mov word [smts_rd_failure_detail], 0
    popf
    xor ax, ax
    ret
.unequal:
    pop ds
.bad:
    call smts_rd_restore_map
    popf
    mov ax, 0fe01h
    ret

smts_rd_copy_piece:
    pushf
    cli
    call smts_rd_save_map
    mov ax, [smts_rd_piece]
    shr ax, 1                       ; physical ROM address, units of 16 KiB
    out 6eh, al
    mov al, [smts_rd_type]
    out 6fh, al
    mov si, [smts_rd_piece]
    and si, 1
    mov cl, 13
    shl si, cl                      ; first or second 8 KiB half of the page
    push ds
    push ds
    pop es                          ; permanently mapped destination segment
    mov ax, 0a000h
    mov ds, ax
    mov di, smts_rd_buffer
    mov cx, 1000h
    rep movsw
    pop ds
    call smts_rd_restore_map
    popf
    ret

smts_romdump_result_path dw 0
smts_rd_debug_magic db 'SMTSROMD'
smts_rd_failure_detail dw 0
smts_rd_debug_cs dw 0
smts_rd_debug_ss dw 0
smts_rd_debug_sp dw 0
smts_rd_debug_f0_low db 0
smts_rd_debug_f0_high db 0
smts_rd_debug_f0_byte db 0
smts_rd_debug_a0_byte db 0
smts_rd_handle dw 0ffffh
smts_rd_chunks dw 0
smts_rd_piece dw 0
smts_rd_type db 0
smts_rd_saved_index db 0
smts_rd_saved_low db 0
smts_rd_saved_high db 0
smts_rd_directory db 'D:\DUMP',0
smts_rd_bios_path db 'D:\DUMP\BIOS'
smts_rd_bios_digits db '000.TMP',0
smts_rd_flash_path db 'D:\DUMP\FLASH'
smts_rd_flash_digits db '000.TMP',0
smts_rd_final_path times 32 db 0
align 2
smts_rd_buffer times 2000h db 0
smts_rd_end:
