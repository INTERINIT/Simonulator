; RFC 3986-style HTTP(S) reference resolution for the native 8086 browser.
; Public ABI: DS:SI href, DS:BX absolute base URL, DS:DI output (256 bytes).
; CF clear on success, set on invalid/overlong input. All registers preserved.
; Output is <=239 ASCII bytes plus NUL and is unchanged on failure. Temporary
; buffers permit output to alias href/base. This foreground helper is not TSR
; reentrant. URL path/query case and literal '+' bytes are never folded.

web_resolve_link:
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    push bp
    cld
    mov [wl_target], di
    mov [wl_base_source], bx
    mov di, wl_raw
    mov cx, 255
    call wl_copy_input
    jc .failed
    mov si, wl_raw
    mov di, wl_href
    mov byte [wl_entity_bad], 0
.decode:
    lodsb
    or al, al
    jz .decoded
    cmp al, '&'
    jne .decoded_char
    call wl_entity
    jnc .decoded_char
    cmp byte [wl_entity_bad], 0
    jne .failed
    mov al, '&'                 ; unknown named entities stay literal
.decoded_char:
    call wl_valid_char
    jc .failed
    cmp di, wl_href+255
    jae .failed
    mov [di], al
    inc di
    jmp .decode
.decoded:
    mov byte [di], 0
    mov word [wl_limit], wl_candidate+511
    mov di, wl_candidate
    ; A colon before the first path/query/fragment delimiter denotes a scheme.
    ; Only HTTP(S) is accepted, including an entity-obfuscated scheme spelling.
    mov si, wl_href
.scheme_scan:
    lodsb
    or al, al
    jz .relative
    cmp al, ':'
    je .absolute
    cmp al, '/'
    je .relative
    cmp al, '?'
    je .relative
    cmp al, '#'
    je .relative
    jmp .scheme_scan
.absolute:
    mov si, wl_href
    call wl_parse_absolute
    jc .failed
    mov si, wl_href
    call wl_append_z
    jc .failed
    jmp .normalize
.relative:
    mov si, [wl_base_source]
    mov di, wl_base
    mov cx, 239
    call wl_copy_input
    jc .failed
    mov si, wl_base
    call wl_parse_absolute
    jc .failed
    mov [wl_scheme_length], ax
    mov [wl_authority_end], dx
    mov [wl_directory_end], dx
    mov si, dx
.base_path:
    mov al, [si]
    or al, al
    jz .base_path_end
    cmp al, '?'
    je .base_path_end
    cmp al, '#'
    je .base_path_end
    inc si
    cmp al, '/'
    jne .base_path
    mov [wl_directory_end], si
    jmp .base_path
.base_path_end:
    mov [wl_path_end], si
.base_fragment:
    mov al, [si]
    or al, al
    jz .base_fragment_end
    cmp al, '#'
    je .base_fragment_end
    inc si
    jmp .base_fragment
.base_fragment_end:
    mov [wl_fragment], si
    mov si, wl_base
    mov di, wl_candidate
    cmp word [wl_href], '//'
    je .network_path
    cmp byte [wl_href], '/'
    je .root_path
    cmp byte [wl_href], '?'
    je .query
    cmp byte [wl_href], '#'
    je .fragment
    cmp byte [wl_href], 0
    je .fragment
    mov dx, [wl_directory_end]
    call wl_append_range
    jc .failed
    mov ax, [wl_directory_end]
    cmp ax, [wl_authority_end]
    jne .append_reference
    mov al, '/'
    call wl_put
    jc .failed
    jmp .append_reference
.network_path:
    mov dx, wl_base
    add dx, [wl_scheme_length]
    sub dx, 2                 ; retain scheme colon, borrow href's //
    jmp .base_prefix
.root_path:
    mov dx, [wl_authority_end]
    jmp .base_prefix
.query:
    mov dx, [wl_path_end]
    jmp .base_prefix
.fragment:
    mov dx, [wl_fragment]
.base_prefix:
    call wl_append_range
    jc .failed
.append_reference:
    mov si, wl_href
    call wl_append_z
    jc .failed
.normalize:
    mov si, wl_candidate
    call wl_parse_absolute
    jc .failed
    mov word [wl_limit], wl_result+511
    mov di, wl_result
    mov si, wl_candidate
    call wl_append_range
    jc .failed
    mov [wl_path_floor], di
    ; An authority without an explicit path is normalized to a root path.
    cmp byte [si], '/'
    je .path
    mov al, '/'
    call wl_put
    jc .failed
    jmp .suffix
.path:
    mov al, [si]
    or al, al
    jz .suffix
    cmp al, '?'
    je .suffix
    cmp al, '#'
    je .suffix
    ; Remove only literal dot path segments. Percent-encoded octets, query
    ; parameters and fragments are copied unchanged, not decoded a second time.
    cmp byte [si], '/'
    jne .segment
    cmp byte [si+1], '.'
    jne .segment
    cmp byte [si+2], '/'
    je .dot_slash
    mov al, [si+2]
    call wl_path_ended
    jnc .dot_end
    cmp byte [si+2], '.'
    jne .segment
    cmp byte [si+3], '/'
    je .parent_slash
    mov al, [si+3]
    call wl_path_ended
    jnc .parent_end
    jmp .segment
.dot_slash:
    add si, 2
    jmp .path
.dot_end:
    add si, 2
    jmp .trailing_slash
.parent_slash:
    add si, 3
    call wl_pop_segment
    jmp .path
.parent_end:
    add si, 3
    call wl_pop_segment
.trailing_slash:
    mov al, '/'
    call wl_put
    jc .failed
    jmp .suffix
.segment:
    ; Move one complete path segment, including its leading slash. Empty
    ; segments are retained, so an intentional double slash is not collapsed.
    mov al, [si]
    call wl_put
    jc .failed
    inc si
.segment_chars:
    mov al, [si]
    cmp al, '/'
    je .path
    call wl_path_ended
    jnc .suffix
    call wl_put
    jc .failed
    inc si
    jmp .segment_chars
.suffix:
    call wl_append_z
    jc .failed
    mov ax, di
    sub ax, wl_result
    cmp ax, 239
    ja .failed
    ; Commit only after full validation, allowing callers to retain the old
    ; URL if a link is unsupported or exceeds the firmware-sized URL field.
    mov si, wl_result
    mov di, [wl_target]
.commit:
    lodsb
    mov [di], al
    inc di
    or al, al
    jnz .commit
    pop bp
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    clc
    ret
.failed:
    pop bp
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    stc
    ret

; Copy a bounded, printable source C string. CX excludes the terminal NUL.
wl_copy_input:
    lodsb
    or al, al
    jz .end
    jcxz .bad
    call wl_valid_char
    jc .bad
    mov [di], al
    inc di
    dec cx
    jmp wl_copy_input
.end:
    mov byte [di], 0
    clc
    ret
.bad:
    stc
    ret

wl_valid_char:
    cmp al, 32
    jbe .bad
    cmp al, 127
    jae .bad
    cmp al, '\'
    je .bad
    cmp al, '"'
    je .bad
    cmp al, '<'
    je .bad
    cmp al, '>'
    je .bad
    cmp al, '`'
    je .bad
    clc
    ret
.bad:
    stc
    ret

; SI absolute URL -> AX length of scheme://, DX first path/query/fragment.
; Case-insensitive scheme comparison never changes bytes in the input.
wl_parse_absolute:
    mov ax, [si]
    or ax, 2020h
    cmp ax, 'ht'
    jne .bad
    mov ax, [si+2]
    or ax, 2020h
    cmp ax, 'tp'
    jne .bad
    mov bp, 4
    mov al, [si+4]
    or al, 20h
    cmp al, 's'
    jne .colon
    inc bp
.colon:
    cmp byte [ds:si+bp], ':'
    jne .bad
    cmp word [ds:si+bp+1], '//'
    jne .bad
    add bp, 3
    mov ax, bp
    add bp, si
    mov dx, bp
.host:
    mov bl, [ds:bp]
    or bl, bl
    jz .end
    cmp bl, '/'
    je .end
    cmp bl, '?'
    je .end
    cmp bl, '#'
    je .end
    cmp bl, '@'                ; credentials are unsupported by the gateway
    je .bad
    inc bp
    jmp .host
.end:
    cmp bp, dx
    je .bad
    mov dx, bp
    clc
    ret
.bad:
    stc
    ret

; DS:SI..DX exclusive -> DS:DI, with shared candidate/result byte limit.
wl_append_range:
    cmp si, dx
    jae .done
    lodsb
    call wl_put
    jc .done
    jmp wl_append_range
.done:
    ret

wl_append_z:
    lodsb
    or al, al
    jz .end
    call wl_put
    jc .done
    jmp wl_append_z
.end:
    mov byte [di], 0
    clc
.done:
    ret

wl_put:
    cmp di, [wl_limit]
    jae .bad
    mov [di], al
    inc di
    clc
    ret
.bad:
    stc
    ret

wl_path_ended:
    or al, al
    jz .yes
    cmp al, '?'
    je .yes
    cmp al, '#'
    je .yes
    stc
    ret
.yes:
    clc
    ret

wl_pop_segment:
    cmp di, [wl_path_floor]
    jbe .done
    dec di
    cmp byte [di], '/'
    jne wl_pop_segment
.done:
    ret

; SI after '&'. CF clear yields decoded AL and advances SI after ';'.
; CF set preserves SI for a literal unknown entity. Numeric entities that
; cannot be represented safely in an ASCII URL reject the complete link.
wl_entity:
    mov [wl_entity_start], si
    cmp byte [si], '#'
    je .numeric
    mov bx, wl_amp
    call wl_entity_match
    jc .quot
    mov al, '&'
    ret
.quot:
    mov bx, wl_quot
    call wl_entity_match
    jc .apos
    mov al, '"'
    ret
.apos:
    mov bx, wl_apos
    call wl_entity_match
    jc .lt
    mov al, 27h
    ret
.lt:
    mov bx, wl_lt
    call wl_entity_match
    jc .gt
    mov al, '<'
    ret
.gt:
    mov bx, wl_gt
    call wl_entity_match
    jc .unknown
    mov al, '>'
    ret
.numeric:
    inc si
    mov bx, 10
    mov al, [si]
    or al, 20h
    cmp al, 'x'
    jne .number
    inc si
    mov bx, 16
.number:
    xor ax, ax
    xor cx, cx
.digit:
    xor dx, dx
    mov dl, [si]
    cmp dl, ';'
    je .number_end
    cmp dl, '0'
    jb .unknown
    cmp dl, '9'
    jbe .decimal
    or dl, 20h
    cmp dl, 'a'
    jb .unknown
    cmp dl, 'f'
    ja .unknown
    sub dl, 'a'-10
    jmp .accumulate
.decimal:
    sub dl, '0'
.accumulate:
    cmp dx, bx
    jae .unknown
    push dx
    mul bx
    pop dx
    add ax, dx
    cmp ax, 255
    ja .fatal
    inc cx
    inc si
    jmp .digit
.number_end:
    jcxz .unknown
    inc si
    clc
    ret
.fatal:
    mov byte [wl_entity_bad], 1
.unknown:
    mov si, [wl_entity_start]
    stc
    ret

wl_entity_match:
    push si
.next:
    mov al, [bx]
    or al, al
    jz .yes
    cmp al, [si]
    jne .no
    inc bx
    inc si
    jmp .next
.yes:
    add sp, 2
    clc
    ret
.no:
    pop si
    stc
    ret

wl_amp db 'amp;',0
wl_quot db 'quot;',0
wl_apos db 'apos;',0
wl_lt db 'lt;',0
wl_gt db 'gt;',0
wl_target dw 0
wl_base_source dw 0
wl_entity_start dw 0
wl_limit dw 0
wl_scheme_length dw 0
wl_authority_end dw 0
wl_directory_end dw 0
wl_path_end dw 0
wl_fragment dw 0
wl_path_floor dw 0
wl_entity_bad db 0
wl_raw times 256 db 0
wl_href times 256 db 0
wl_base times 256 db 0
wl_candidate times 512 db 0
wl_result times 512 db 0
