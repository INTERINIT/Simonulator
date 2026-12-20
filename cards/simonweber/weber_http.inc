; HTTP/1.0 request/response over a dialled serial web gateway.
; The server terminates Internet HTTP(S); Simon runs this parser and renderer.
; No PPP/TCP or TLS capability is implied by this serial transport.

weber_http_get:
    mov word [html_length], 0
    mov word [http_length], 0ffffh
    mov word [http_status], 0
    mov byte [http_plain], 0
    mov byte [http_final_url], 0
    mov byte [http_header_lines], 0
    mov byte [http_header_cr], 0
    cmp byte [rx_overflow], 0
    jne .receive_error
    mov si, http_get
%ifdef WEB_HTTP_FORMS
    cmp byte [wf_pending], 0
    je .send_method
    cmp byte [wf_is_post], 1
    ja .protocol_error
    jne .send_method
    ; POST is an explicit form action. Check its bounded encoded payload
    ; before putting any request on the wire; never send a partial length.
    mov cx, [wf_body_length]
    cmp cx, 1018
    ja .protocol_error
    mov si, wf_request_body
    jcxz .body_checked
.check_body:
    lodsb
    or al, al
    jz .protocol_error
    loop .check_body
.body_checked:
    cmp byte [si], 0
    jne .protocol_error
    mov si, http_post
.send_method:
%endif
    call web_send_string
    jc .send_error
%ifdef WEB_HTTP_FORMS
    cmp byte [wf_pending], 0
    je .normal_url
    mov si, wf_request_url
    jmp .send_url
.normal_url:
%endif
    ; URI fragments are local navigation hints, never part of an HTTP target.
    mov si, weber_url
    mov di, http_request_url
    mov cx, 240
.url_copy:
    lodsb
    cmp al, '#'
    je .url_end
    or al, al
    jz .url_end
    mov [di], al
    inc di
    loop .url_copy
.url_end:
    mov byte [di], 0
    mov si, http_request_url
%ifdef WEB_HTTP_FORMS
.send_url:
%endif
    call web_send_string
    jc .send_error
    mov si, http_tail
    call web_send_string
    jc .send_error
%ifdef WEB_HTTP_FORMS
    cmp byte [wf_pending], 0
    je .finish_headers
    cmp byte [wf_is_post], 0
    je .finish_headers
    mov si, http_post_headers
    call web_send_string
    jc .send_error
    mov ax, [wf_body_length]
    mov di, http_length_digits+5
    mov byte [di], 0
    mov bx, 10
.length_digit:
    xor dx, dx
    div bx
    add dl, '0'
    dec di
    mov [di], dl
    or ax, ax
    jnz .length_digit
    mov si, di
    call web_send_string
    jc .send_error
    mov si, http_header_end
    call web_send_string
    jc .send_error
.finish_headers:
%endif
    mov si, http_header_end
    call web_send_string
    jc .send_error
%ifdef WEB_HTTP_FORMS
    cmp byte [wf_pending], 0
    je .receive_status
    cmp byte [wf_is_post], 0
    je .receive_status
    mov si, wf_request_body
    call web_send_string
    jc .send_error
.receive_status:
%endif
    mov cx, 1092
    call web_read_line
    jc .receive_error
    cmp byte [rx_overflow], 0
    jne .receive_error
    ; Validate the complete HTTP/1.x prefix and exactly three status digits.
    ; A stray modem line beginning with HT must not be treated as a response.
    cmp word [modem_line], 'HT'
    jne .protocol_error
    cmp word [modem_line+2], 'TP'
    jne .protocol_error
    cmp word [modem_line+4], '/1'
    jne .protocol_error
    cmp byte [modem_line+6], '.'
    jne .protocol_error
    cmp byte [modem_line+7], '0'
    je .status_version
    cmp byte [modem_line+7], '1'
    jne .protocol_error
.status_version:
    cmp byte [modem_line+8], ' '
    jne .protocol_error
    mov si, modem_line+9
    call web_parse_decimal
    jc .protocol_error
    cmp cx, 3
    jne .protocol_error
    cmp ax, 200
    jb .protocol_error          ; interim 1xx is outside the gateway contract
    cmp ax, 599
    ja .protocol_error
    cmp byte [si], 0
    je .status_valid
    cmp byte [si], ' '
    jne .protocol_error
.status_valid:
    mov [http_status], ax
    mov byte [http_first_lf], 1
    call web_ticks
    mov [http_started], ax
    mov di, header_line
    mov word [header_line_length], 0
.headers:
    cmp byte [rx_overflow], 0
    jne .receive_error
    call web_get_byte
    jc .header_wait
    cmp byte [http_first_lf], 0
    je .header_char
    mov byte [http_first_lf], 0
    cmp al, 10
    je .headers
.header_char:
    cmp byte [http_header_cr], 0
    je .header_not_cr
    mov byte [http_header_cr], 0
    cmp al, 10
    jne .protocol_error
    jmp .header_end
.header_not_cr:
    cmp al, 13
    jne .header_not_lf
    mov byte [http_header_cr], 1
    jmp .headers
.header_not_lf:
    cmp al, 10
    je .header_end
    cmp al, 9
    je .header_store
    cmp al, 32
    jb .protocol_error          ; reject NUL and other control characters
    cmp al, 127
    jae .protocol_error
.header_store:
    cmp word [header_line_length], 255
    jae .protocol_error
    mov [di], al
    inc di
    inc word [header_line_length]
    jmp .headers
.header_end:
    mov byte [di], 0
    cmp word [header_line_length], 0
    je .body_start
    inc byte [http_header_lines]
    cmp byte [http_header_lines], 32
    ja .protocol_error
    ; Unknown fields can be ignored, but must still be valid field lines.
    ; Header folding is deliberately unsupported by the serial gateway.
    cmp byte [header_line], ':'
    je .protocol_error
    mov si, header_line
.field_name:
    lodsb
    cmp al, ':'
    je .field_valid
    cmp al, 33
    jb .protocol_error
    jmp .field_name
.field_valid:
    mov si, header_line
    mov bx, content_length_name
    call web_prefix_nocase
    jc .other_header
.spaces:
    cmp byte [si], ' '
    je .skip_space
    cmp byte [si], 9
    jne .length
.skip_space:
    inc si
    jmp .spaces
.length:
    call web_parse_decimal
    jc .protocol_error
    cmp ax, WEB_BODY_MAX
    ja .too_large
    ; Only optional whitespace may follow the decimal. Reject a second,
    ; conflicting length rather than leaving body bytes on the next request.
.length_tail:
    cmp byte [si], ' '
    je .skip_tail
    cmp byte [si], 9
    jne .length_end
.skip_tail:
    inc si
    jmp .length_tail
.length_end:
    cmp byte [si], 0
    jne .protocol_error
    cmp word [http_length], 0ffffh
    je .store_length
    cmp ax, [http_length]
    jne .protocol_error
.store_length:
    mov [http_length], ax
    jmp .next_header
.other_header:
    mov si, header_line
    mov bx, final_url_name
    call web_prefix_nocase
    jc .framing_header
.final_spaces:
    cmp byte [si], ' '
    jne .final_copy
    inc si
    jmp .final_spaces
.final_copy:
    mov di, http_final_url
    mov cx, 239
.final_char:
    lodsb
    mov [di], al
    inc di
    or al, al
    jz .next_header
    loop .final_char
    mov byte [http_final_url], 0 ; never use a truncated redirect base
    jmp .next_header
.framing_header:
    mov si, header_line
    mov bx, transfer_encoding_name
    call web_prefix_nocase
    jnc .protocol_error        ; no chunked/encoded framing on this bearer
    mov si, header_line
    mov bx, content_type_name
    call web_prefix_nocase
    jc .next_header
.type_spaces:
    lodsb
    cmp al, ' '
    je .type_spaces
    cmp al, 9
    je .type_spaces
    dec si
    mov bx, plain_type_name
    call web_prefix_nocase
    jc .next_header
    mov byte [http_plain], 1
.next_header:
    mov di, header_line
    mov word [header_line_length], 0
    jmp .headers
.header_wait:
    call web_idle
    call web_ticks
    sub ax, [http_started]
    cmp ax, 546
    jb .headers
    jmp .receive_error
.body_start:
    cmp word [http_length], 0ffffh
    je .protocol_error
    mov di, html_buffer
    call web_ticks
    mov [http_started], ax
.body:
    cmp byte [rx_overflow], 0
    jne .receive_error
    mov ax, [html_length]
    cmp ax, [http_length]
    jae .success
    call web_get_byte
    jc .body_wait
    mov [di], al
    inc di
    inc word [html_length]
%ifdef WEB_HTTP_PROGRESS
    call web_http_progress
%endif
    call web_ticks
    mov [http_started], ax
    cmp byte [rx_overflow], 0
    jne .receive_error
    jmp .body
.body_wait:
    call web_idle
    call web_ticks
    sub ax, [http_started]
    cmp ax, 364
    jb .body
    jmp .receive_error
.success:
    mov byte [di], 0
%ifdef WEB_HTTP_PROGRESS
    call web_http_progress
%endif
    xor ax, ax
    ret
.send_error:
    mov ax, 10
    ret
.receive_error:
    mov ax, 11
    ret
.protocol_error:
    mov ax, 12
    ret
.too_large:
    mov ax, 13
    ret

; SI ascii decimal, AX result; reject overflow / no digits.
web_parse_decimal:
    xor ax, ax
    xor cx, cx
.next:
    mov dl, [si]
    cmp dl, '0'
    jb .done
    cmp dl, '9'
    ja .done
    cmp ax, 6553
    ja .error
    mov bx, 10
    mul bx
    mov dl, [si]
    sub dl, '0'
    xor dh, dh
    add ax, dx
    jc .error
    inc si
    inc cx
    jmp .next
.done:
    jcxz .error
    clc
    ret
.error:
    stc
    ret

; SI candidate, BX lowercase prefix. Advance SI after matched prefix.
web_prefix_nocase:
    push ax
.loop:
    cmp byte [bx], 0
    je .matched
    lodsb
    call html_lower
    cmp al, [bx]
    jne .failed
    inc bx
    jmp .loop
.matched:
    pop ax
    clc
    ret
.failed:
    pop ax
    stc
    ret

http_get db 'GET ',0
http_tail db ' HTTP/1.0',13,10,'User-Agent: SimonWeber/0.1',13,10
          db 'Accept: text/html, text/plain',13,10
          db 'X-Simon-Max-Bytes: 8192',13,10,0
http_header_end db 13,10,0
%ifdef WEB_HTTP_FORMS
http_post db 'POST ',0
http_post_headers db 'Content-Type: application/x-www-form-urlencoded',13,10
                  db 'Content-Length: ',0
http_length_digits times 6 db 0
%endif
content_length_name db 'content-length:',0
transfer_encoding_name db 'transfer-encoding:',0
content_type_name db 'content-type:',0
final_url_name db 'x-simon-final-url:',0
plain_type_name db 'text/plain',0
http_plain db 0
http_request_url times 241 db 0
http_final_url times 240 db 0
http_length dw 0
http_status dw 0
http_started dw 0
http_header_lines db 0
http_first_lf db 0
http_header_cr db 0
header_line_length dw 0
header_line times 256 db 0
html_length dw 0
html_buffer times WEB_BODY_MAX+1 db 0
