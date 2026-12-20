; SMTS Copy Disk: DOS 3.x / 8086 implementation, no emulator shortcuts.
; Entry: AL = source drive 0 (A), 1 (B), or 2 (C).
; Exit: AX = 0, a DOS error, or CD_ERR_* below; DS/ES/BP preserved.
; Destination is always D:\DUMP\<drive>. Existing destination is refused.
; Call with CS = DS, DF clear. All writable storage lives in this segment.
;
; The first pass counts allocation units before creating anything. It includes
; subdirectory entry allocation and a conservative two-cluster reserve for
; DUMP and its growth. Every file is then created with DOS create-new (5Bh).
; A second-pass I/O failure can leave a partial tree, which is NOT overwritten
; by another attempt. File attributes and DOS timestamps are preserved;
; DOS 3.x has no supported API for setting directory timestamps.

%define CD_ERR_EXISTS       0ff01h
%define CD_ERR_SPACE        0ff02h
%define CD_ERR_PATH         0ff03h
%define CD_ERR_DEPTH        0ff04h
%define CD_ERR_DRIVE        0ff05h
%define CD_ERR_SHORT_WRITE  0ff06h
%define CD_MAX_DEPTH        16
%define CD_PATH_BYTES       128
%define CD_DTA_BYTES        43
%define CD_BUFFER_BYTES     4096

smts_copy_disk:
    push bx
    push cx
    push dx
    push si
    push di
    push ds
    push es
    push bp
    push cs
    pop ds
    mov [cd_drive], al
    mov word [cd_copied_files], 0
    mov word [cd_scanned_files], 0
    mov word [cd_needed_kb], 0
    mov word [cd_required_clusters], 2
    mov word [cd_read_handle], 0ffffh
    mov word [cd_write_handle], 0ffffh
    mov byte [cd_depth], 0
    mov byte [cd_phase], 0
    mov byte [cd_hooks_installed], 0
    cmp al, 2
    jbe .valid_drive
    mov ax, CD_ERR_DRIVE
    jmp .finish
.valid_drive:
    add al, 'A'
    mov [cd_src_path], al
    mov [cd_dst_path + 8], al
    mov byte [cd_src_path + 3], 0
    mov byte [cd_dst_path + 9], 0
    mov word [cd_src_len], 3
    mov word [cd_dst_len], 10

    ; Return Fail on removable-media errors instead of a hidden Abort/Retry
    ; DOS console prompt behind Navigator. Restore both vectors on every exit.
    mov ax, 3524h
    int 21h
    mov [cd_old_int24], bx
    mov [cd_old_int24 + 2], es
    mov dx, cd_critical_error
    mov ax, 2524h
    int 21h
    mov ah, 2fh
    int 21h
    mov [cd_old_dta], bx
    mov [cd_old_dta + 2], es
    mov byte [cd_hooks_installed], 1
    push ds
    pop es

    mov dx, cd_dst_path
    mov ax, 4300h
    int 21h
    jc .target_absent
    mov ax, CD_ERR_EXISTS
    jmp .finish
.target_absent:
    cmp ax, 2
    je .get_space
    cmp ax, 3
    je .get_space
    jmp .finish
.get_space:
    mov dl, 4
    mov ah, 36h
    int 21h
    cmp ax, 0ffffh
    jne .space_returned
    mov ax, CD_ERR_DRIVE
    jmp .finish
.space_returned:
    mov [cd_free_clusters], bx
    mul cx
    or dx, dx
    jnz .bad_cluster
    cmp ax, 32
    jb .bad_cluster
    mov [cd_cluster_bytes], ax
    mov cl, 5
    shr ax, cl
    mov [cd_dir_entries_per_cluster], ax
    mov dl, [cd_drive]
    inc dl
    mov ah, 36h
    int 21h
    cmp ax, 0ffffh
    jne .scan
.bad_cluster:
    mov ax, CD_ERR_DRIVE
    jmp .finish
.scan:
    mov byte [cd_dst_path + 9], '\'
    mov byte [cd_dst_path + 10], 0
    call cd_walk
    or ax, ax
    jz .scan_done
    jmp .finish
.scan_done:
    ; Export rounded KiB for a native UI diagnostic if desired.
    mov ax, [cd_required_clusters]
    mul word [cd_cluster_bytes]
    add ax, 1023
    adc dx, 0
    mov cx, 1024
    cmp dx, cx
    jae .size_saturated
    div cx
    mov [cd_needed_kb], ax
    jmp .space_check
.size_saturated:
    mov word [cd_needed_kb], 0ffffh
.space_check:
    mov ax, [cd_required_clusters]
    cmp ax, [cd_free_clusters]
    jbe .make_dump
    mov ax, CD_ERR_SPACE
    jmp .finish
.make_dump:
    mov dx, cd_dump_path
    mov ax, 4300h
    int 21h
    jc .new_dump
    test cx, 10h
    jnz .make_target
    mov ax, 5
    jmp .finish
.new_dump:
    cmp ax, 2
    je .mkdir_dump
    cmp ax, 3
    je .mkdir_dump
    jmp .finish
.mkdir_dump:
    mov dx, cd_dump_path
    mov ah, 39h
    int 21h
    jnc .make_target
    jmp .finish
.make_target:
    mov byte [cd_dst_path + 9], 0
    mov dx, cd_dst_path
    mov ah, 39h
    int 21h
    jnc .copy
    jmp .finish
.copy:
    mov byte [cd_dst_path + 9], '\'
    mov byte [cd_dst_path + 10], 0
    mov byte [cd_phase], 1
    call cd_walk
.finish:
    mov [cd_result], ax
    call cd_close_handles
    cmp byte [cd_hooks_installed], 0
    je .restored
    lds dx, [cd_old_dta]
    mov ah, 1ah
    int 21h
    push cs
    pop ds
    lds dx, [cd_old_int24]
    mov ax, 2524h
    int 21h
    push cs
    pop ds
.restored:
    mov ax, [cd_result]
    pop bp
    pop es
    pop ds
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    ret

cd_critical_error:
    mov al, 3
    iret

; Recursive directory visitor. Per-level DTA prevents child FindFirst from
; destroying the parent's FindNext cursor. Paths are restored on all exits.
; Frame: -2 source length, -4 destination length, -6 DTA, -8 entry count.
cd_walk:
    push bp
    mov bp, sp
    sub sp, 8
    mov ax, [cd_src_len]
    mov [bp - 2], ax
    mov ax, [cd_dst_len]
    mov [bp - 4], ax
    mov word [bp - 8], 2
    xor ax, ax
    mov al, [cd_depth]
    cmp ax, CD_MAX_DEPTH
    jb .depth_ok
    mov ax, CD_ERR_DEPTH
    jmp .early_return
.depth_ok:
    inc byte [cd_depth]
    mov cx, CD_DTA_BYTES
    mul cx
    add ax, cd_dtas
    mov [bp - 6], ax
    mov dx, ax
    mov ah, 1ah
    int 21h

    mov bx, [cd_src_len]
    cmp bx, CD_PATH_BYTES - 4
    jbe .pattern_fits
    mov ax, CD_ERR_PATH
    jmp .return
.pattern_fits:
    mov word [cd_src_path + bx], '*.'
    mov word [cd_src_path + bx + 2], '*'
    mov dx, cd_src_path
    mov cx, 37h
    mov ah, 4eh
    int 21h
    jnc .entry
    ; DOS variants report either file-not-found (2) or no-more-files (18)
    ; for an empty wildcard search. A missing directory is error 3.
    cmp ax, 2
    je .done
    cmp ax, 18
    je .done
    jmp .return
.entry:
    mov si, [bp - 6]
    test byte [si + 15h], 08h
    jnz .next
    cmp byte [si + 1eh], '.'
    jne .not_dot
    cmp byte [si + 1fh], 0
    je .next
    cmp word [si + 1fh], '.'
    je .next
.not_dot:
    inc word [bp - 8]
    jnz .entry_count_ok
    mov ax, CD_ERR_SPACE
    jmp .return
.entry_count_ok:
    add si, 1eh
    call cd_append_name
    or ax, ax
    jz .name_ready
    jmp .return
.name_ready:
    mov si, [bp - 6]
    test byte [si + 15h], 10h
    jnz .directory
    cmp byte [cd_phase], 0
    jne .copy_file
    inc word [cd_scanned_files]
    mov ax, [si + 1ah]
    mov dx, [si + 1ch]
    ; A quotient >= 65536 cannot possibly fit this FAT12 card.
    cmp dx, [cd_cluster_bytes]
    jb .file_size_ok
    mov ax, CD_ERR_SPACE
    jmp .return
.file_size_ok:
    div word [cd_cluster_bytes]
    or dx, dx
    jz .file_clusters
    inc ax
    jnz .file_clusters
    mov ax, CD_ERR_SPACE
    jmp .return
.file_clusters:
    call cd_add_clusters
    jmp .result
.copy_file:
    call cd_copy_file
    jmp .result
.directory:
    cmp byte [cd_phase], 0
    je .descend
    mov dx, cd_dst_path
    mov ah, 39h
    int 21h
    jnc .descend
    jmp .return
.descend:
    ; cd_append_name exported the full name length for both path buffers.
    mov bx, [cd_src_full_len]
    mov word [cd_src_path + bx], '\'
    inc bx
    mov [cd_src_len], bx
    mov bx, [cd_dst_full_len]
    mov word [cd_dst_path + bx], '\'
    inc bx
    mov [cd_dst_len], bx
    call cd_walk
    ; Child has restored paths to its directory prefix; terminate at the
    ; slash to apply this directory's attributes after writing its contents.
    mov bx, [cd_dst_len]
    dec bx
    mov byte [cd_dst_path + bx], 0
    mov bx, [bp - 2]
    mov [cd_src_len], bx
    mov bx, [bp - 4]
    mov [cd_dst_len], bx
    or ax, ax
    jnz .return
    cmp byte [cd_phase], 0
    je .next
    mov si, [bp - 6]
    xor cx, cx
    mov cl, [si + 15h]
    ; Directory/volume bits are DOS-owned. Set only mutable attribute bits;
    ; DOS retains the directory bit already installed by MKDIR.
    and cx, 27h
    mov dx, cd_dst_path
    mov ax, 4301h
    int 21h
    jnc .next
    jmp .return
.result:
    or ax, ax
    jnz .return
.next:
    mov dx, [bp - 6]
    mov ah, 1ah
    int 21h
    mov ah, 4fh
    int 21h
    jnc .entry
    cmp ax, 18
    je .done
    jmp .return
.done:
    xor ax, ax
    cmp byte [cd_phase], 0
    jne .return
    mov ax, [bp - 8]
    xor dx, dx
    div word [cd_dir_entries_per_cluster]
    or dx, dx
    jz .dir_clusters
    inc ax
.dir_clusters:
    call cd_add_clusters
.return:
    dec byte [cd_depth]
.early_return:
    mov bx, [bp - 2]
    mov [cd_src_len], bx
    mov byte [cd_src_path + bx], 0
    mov bx, [bp - 4]
    mov [cd_dst_len], bx
    mov byte [cd_dst_path + bx], 0
    mov sp, bp
    pop bp
    ret

; Append the DTA's NUL-terminated 8.3 name to both directory prefixes. Reserve
; one extra character for the directory slash: never silently truncate.
cd_append_name:
    mov bx, si
    xor cx, cx
.count:
    cmp byte [si], 0
    je .counted
    inc si
    inc cx
    cmp cx, 12
    jbe .count
    mov ax, CD_ERR_PATH
    ret
.counted:
    mov ax, [cd_src_len]
    add ax, cx
    cmp ax, CD_PATH_BYTES - 2
    ja .too_long
    mov [cd_src_full_len], ax
    mov ax, [cd_dst_len]
    add ax, cx
    cmp ax, CD_PATH_BYTES - 2
    ja .too_long
    mov [cd_dst_full_len], ax
    inc cx
    push cx
    mov si, bx
    mov di, cd_src_path
    add di, [cd_src_len]
    rep movsb
    pop cx
    mov si, bx
    mov di, cd_dst_path
    add di, [cd_dst_len]
    rep movsb
    xor ax, ax
    ret
.too_long:
    mov ax, CD_ERR_PATH
    ret

cd_add_clusters:
    add [cd_required_clusters], ax
    jc .too_big
    xor ax, ax
    ret
.too_big:
    mov ax, CD_ERR_SPACE
    ret

; SI identifies the current DTA. Keep its address because DOS is allowed to
; change ordinary scratch registers. Only a verified successful close counts
; as a completed file. A short write is surfaced as an explicit error.
cd_copy_file:
    mov [cd_file_dta], si
    mov ax, 3d00h
    mov dx, cd_src_path
    int 21h
    jnc .source_open
    ret
.source_open:
    mov [cd_read_handle], ax
    mov ax, 5b00h
    xor cx, cx
    mov dx, cd_dst_path
    int 21h
    jnc .target_open
    ret
.target_open:
    mov [cd_write_handle], ax
.read:
    mov bx, [cd_read_handle]
    mov cx, CD_BUFFER_BYTES
    mov dx, cd_buffer
    mov ah, 3fh
    int 21h
    jnc .read_ok
    ret
.read_ok:
    or ax, ax
    jz .stamp
    mov [cd_write_size], ax
    mov cx, ax
    mov bx, [cd_write_handle]
    mov dx, cd_buffer
    mov ah, 40h
    int 21h
    jnc .write_ok
    ret
.write_ok:
    cmp ax, [cd_write_size]
    je .read
    mov ax, CD_ERR_SHORT_WRITE
    ret
.stamp:
    mov si, [cd_file_dta]
    mov cx, [si + 16h]
    mov dx, [si + 18h]
    mov bx, [cd_write_handle]
    mov ax, 5701h
    int 21h
    jnc .close_read
    ret
.close_read:
    mov bx, [cd_read_handle]
    mov ah, 3eh
    int 21h
    jnc .read_closed
    ret
.read_closed:
    mov word [cd_read_handle], 0ffffh
    mov bx, [cd_write_handle]
    mov ah, 3eh
    int 21h
    jnc .write_closed
    ret
.write_closed:
    mov word [cd_write_handle], 0ffffh
    mov si, [cd_file_dta]
    xor cx, cx
    mov cl, [si + 15h]
    and cx, 27h
    mov dx, cd_dst_path
    mov ax, 4301h
    int 21h
    jnc .attributes_done
    ret
.attributes_done:
    inc word [cd_copied_files]
    xor ax, ax
    ret

cd_close_handles:
    mov bx, [cd_read_handle]
    cmp bx, 0ffffh
    je .write
    mov ah, 3eh
    int 21h
    mov word [cd_read_handle], 0ffffh
.write:
    mov bx, [cd_write_handle]
    cmp bx, 0ffffh
    je .done
    mov ah, 3eh
    int 21h
    mov word [cd_write_handle], 0ffffh
.done:
    ret

align 2
cd_copied_files dw 0
cd_scanned_files dw 0
cd_needed_kb dw 0
cd_required_clusters dw 0
cd_free_clusters dw 0
cd_cluster_bytes dw 0
cd_dir_entries_per_cluster dw 0
cd_result dw 0
cd_read_handle dw 0ffffh
cd_write_handle dw 0ffffh
cd_write_size dw 0
cd_file_dta dw 0
cd_src_len dw 3
cd_dst_len dw 10
cd_src_full_len dw 0
cd_dst_full_len dw 0
cd_old_dta dw 0, 0
cd_old_int24 dw 0, 0
cd_drive db 0
cd_depth db 0
cd_phase db 0
cd_hooks_installed db 0
cd_dump_path db 'D:\DUMP',0
cd_src_path db 'A:\',0
    times CD_PATH_BYTES - 4 db 0
cd_dst_path db 'D:\DUMP\A\',0
    times CD_PATH_BYTES - 11 db 0
cd_dtas times CD_MAX_DEPTH * CD_DTA_BYTES db 0
cd_buffer times CD_BUFFER_BYTES db 0
