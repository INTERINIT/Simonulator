; Small GET/POST form adapter for the stock NAV/PCE editor. Only explicit
; application/x-www-form-urlencoded submissions; no JavaScript or background
; transactions. Values stay in RAM except while
; PCE replaces the foreground process: WEBSTATE.BIN / WEBEDIT.TXT are temporary
; clear-text files on the card, removed on return. PCE does NOT mask passwords.
%define WF_FIELDS 4
%define WF_RECORD 130
%define WF_VALUE 34

web_forms_scan:
    push ds
    pop es
    mov di, wf_state
    xor ax, ax
    mov cx, wf_state_end-wf_state
    rep stosb
    mov word [wf_raw_end], 0
    mov byte [wf_parse_error], 0
    mov byte [wf_in_head], 0
%ifdef WEB_HTTP_FORMS
    ; JSON/plain-text error bodies are never active HTML forms, even when
    ; their literal text happens to contain angle-bracket markup.
    cmp byte [http_plain], 0
    jne .done
%endif
    mov si, html_buffer
    mov ax, [html_length]
    add ax, si
    mov [html_end], ax
.scan:
    cmp si, [html_end]
    jae .done
    lodsb
    cmp al, '<'
    jne .scan
    ; html_read_tag ends at the first '>', whereas an HTML comment ends at
    ; '-->'. Skip comments from the original bounded document, not the tag
    ; buffer, so fake inputs after a '>' inside a comment remain inert.
    mov ax, [html_end]
    sub ax, si
    cmp ax, 3
    jb .tag
    cmp word [si], '!-'
    jne .tag
    cmp byte [si+2], '-'
    jne .tag
    add si, 3
.comment:
    mov ax, [html_end]
    sub ax, si
    cmp ax, 3
    jb .done
    cmp word [si], '--'
    jne .comment_next
    cmp byte [si+2], '>'
    je .comment_end
.comment_next:
    inc si
    jmp .comment
.comment_end:
    add si, 3
    jmp .scan
.tag:
    call html_read_tag
    push si
    ; A clipped tag could conceal an unsupported method/disabled after its visible
    ; prefix. This small browser fails closed instead of guessing its tail.
    mov di, tag_buffer
    mov cx, 255
    xor al, al
    repne scasb
    je .raw_state
    mov byte [wf_parse_error], 1
    jmp .unsupported
.raw_state:
    mov bx, [wf_raw_end]
    or bx, bx
    jz .raw_begin
    mov si, tag_buffer
    call wf_tag_is
    jc .continue
    mov word [wf_raw_end], 0
    jmp .continue
.raw_begin:
    mov si, tag_buffer
    mov bx, wf_script_tag
    call wf_tag_is
    jc .style
    mov word [wf_raw_end], wf_script_end
    jmp .continue
.style:
    mov bx, wf_style_tag
    call wf_tag_is
    jc .textarea
    mov word [wf_raw_end], wf_style_end
    jmp .continue
.textarea:
    mov bx, wf_textarea_tag
    call wf_tag_is
    jc .head
    mov word [wf_raw_end], wf_textarea_end
    jmp .continue
.head:
    mov bx, wf_head_tag
    call wf_tag_is
    jc .head_close
    mov byte [wf_in_head], 1
    jmp .continue
.head_close:
    mov bx, wf_head_end
    call wf_tag_is
    jc .form
    mov byte [wf_in_head], 0
    jmp .continue
.form:
    cmp byte [wf_in_head], 0
    jne .continue
    mov si, tag_buffer
    mov bx, wf_form_tag
    call wf_tag_is
    jc .input
    cmp byte [wf_active], 0
    jne .stop
    mov byte [wf_active], 1
    mov si, wf_method
    call wf_attribute
    jc .encoding
    cmp byte [wf_attribute_value], 0
    je .encoding                ; omitted/empty method uses HTML's GET default
    mov si, wf_attribute_value
    mov bx, wf_get
    call web_prefix_nocase
    jc .post_form
    cmp byte [si], 0
    jne .unsupported
    jmp .encoding
.post_form:
    mov si, wf_attribute_value
    mov bx, wf_post
    call web_prefix_nocase
    jc .unsupported
    cmp byte [si], 0
    jne .unsupported
    mov byte [wf_is_post], 1
.encoding:
    mov si, wf_enctype
    call wf_attribute
    jc .get_form
    cmp byte [wf_attribute_value], 0
    je .get_form                ; default encoding for both GET and POST
    mov si, wf_attribute_value
    mov bx, wf_urlencoded
    call web_prefix_nocase
    jc .unsupported
    cmp byte [si], 0
    jne .unsupported
.get_form:
    mov si, wf_action
    call wf_attribute
    jnc .action
    mov byte [wf_attribute_value], 0
.action:
    mov si, wf_attribute_value
    mov bx, fetched_url
    mov di, wf_action_url
    call web_resolve_link
    jc .unsupported
    jmp .continue
.unsupported:
    mov byte [wf_supported], 0
    jmp .stop
.input:
    cmp byte [wf_active], 0
    je .continue
    mov si, tag_buffer
    mov bx, wf_close_tag
    call wf_tag_is
    jnc .stop
    mov si, tag_buffer
    mov bx, wf_input_tag
    call wf_tag_is
    jc .continue
    mov si, wf_disabled
    call wf_attribute
    jnc .continue               ; disabled controls are not successful fields
    mov byte [wf_field_type], 0
    mov si, wf_type
    call wf_attribute
    jc .text
    mov si, wf_attribute_value
    mov bx, wf_text
    call wf_tag_is
    jnc .text
    mov si, wf_attribute_value
    mov bx, wf_password
    call wf_tag_is
    jnc .password
    mov si, wf_attribute_value
    mov bx, wf_hidden
    call wf_tag_is
    jc .continue                 ; submit/reset/button have no editable value
    mov byte [wf_field_type], 2
    jmp .name
.password:
    mov byte [wf_field_type], 1
.text:
.name:
    mov si, wf_name
    call wf_attribute
    jc .continue
    cmp byte [wf_attribute_value], 0
    je .continue
    ; Ignore nameless/submit/disabled controls before applying our capacity;
    ; four editable fields plus a normal Submit button is a valid form.
    cmp byte [wf_count], WF_FIELDS
    jae .unsupported
    mov al, [wf_count]
    call wf_record
    mov [wf_record_ptr], di
    mov al, [wf_field_type]
    mov [di], al
    add di, 2
    mov cx, 32
    call wf_copy_attribute
    jc .unsupported
    mov si, wf_value
    call wf_attribute
    jc .accepted
    mov di, [wf_record_ptr]
    add di, WF_VALUE
    mov cx, 96
    call wf_copy_attribute
    jc .unsupported
.accepted:
    inc byte [wf_count]
    mov byte [wf_supported], 1
.continue:
    cmp byte [wf_parse_error], 0
    jne .unsupported
    pop si
    jmp .scan
.stop:
    pop si
.done:
    cmp byte [wf_parse_error], 0
    je .select
    mov byte [wf_supported], 0
.select:
    mov byte [wf_current], 0ffh
    call web_form_next
    ret

; SI=tag spelling, BX=lowercase expected name. Exact, case insensitive.
wf_tag_is:
    push si
    push bx
.next:
    mov al, [si]
    call html_lower
    cmp byte [bx], 0
    je .end
    cmp al, [bx]
    jne .bad
    inc si
    inc bx
    jmp .next
.end:
    cmp al, 32
    jbe .good
    cmp al, '/'
    je .good
.bad:
    stc
    jmp .out
.good:
    clc
.out:
    pop bx
    pop si
    ret

; SI=attribute name; scan quote-aware bounded tag_buffer (255 bytes).
; Returned wf_attribute_value is at most 239 bytes, CF=set absent/overflow.
wf_attribute:
    push bx
    push cx
    push dx
    push di
    push si
    mov [wf_attr_name], si
    mov si, tag_buffer
.skip_name:
    lodsb
    or al, al
    jz .bad
    cmp al, 32
    ja .skip_name
.attribute:
    mov al, [si]
    or al, al
    jz .bad
    cmp al, '/'
    je .skip_space
    cmp al, 32
    ja .begin
.skip_space:
    inc si
    jmp .attribute
.begin:
    mov bx, [wf_attr_name]
    mov dl, 1
.key:
    mov al, [si]
    cmp al, '='
    je .key_end
    cmp al, 32
    jbe .key_end
    cmp al, '/'
    je .key_end
    call html_lower
    cmp al, [bx]
    je .matched
    mov dl, 0
.matched:
    inc si
    cmp byte [bx], 0
    je .key
    inc bx
    jmp .key
.key_end:
    cmp byte [bx], 0
    je .equal
    mov dl, 0
.equal:
    mov al, [si]
    or al, al
    jz .boolean
    cmp al, 32
    ja .equal_sign
    inc si
    jmp .equal
.equal_sign:
    cmp al, '='
    jne .boolean
    inc si
.before_value:
    mov al, [si]
    or al, al
    jz .boolean
    cmp al, 32
    ja .value_start
    inc si
    jmp .before_value
.value_start:
    xor dh, dh
    cmp al, 22h
    je .quoted
    cmp al, 27h
    jne .value_begin
.quoted:
    mov dh, al
    inc si
.value_begin:
    mov di, wf_attribute_value
    mov cx, 239
.value:
    mov al, [si]
    or al, al
    jz .value_nul
    or dh, dh
    jz .unquoted
    cmp al, dh
    je .quote_end
    jmp .store
.unquoted:
    cmp al, 32
    jbe .value_end
.store:
    jcxz .overflow
    stosb
    dec cx
    inc si
    jmp .value
.quote_end:
    inc si
    jmp .value_end
.value_nul:
    or dh, dh
    jnz .overflow              ; malformed/unclosed quoted attribute
.value_end:
    mov byte [di], 0
    or dl, dl
    jnz .good
    jmp .attribute
.boolean:
    ; Boolean attributes have no '='; do not eat the first character of the
    ; next key. Presence alone is enough for 'disabled', even disabled=false.
    or dl, dl
    jz .attribute
    mov byte [wf_attribute_value], 0
    jmp .good
.overflow:
    mov byte [wf_parse_error], 1
.bad:
    stc
    jmp .out
.good:
    clc
.out:
    pop si
    pop di
    pop dx
    pop cx
    pop bx
    ret

wf_copy_attribute:
    mov si, wf_attribute_value
.copy:
    lodsb
    cmp al, '&'
    jne .store
    ; Input names/values, like href/action, contain HTML character references.
    ; Decode common named/ASCII numeric references before form URL encoding;
    ; otherwise a hidden token A&amp;B would incorrectly be sent as A&amp;B.
    push bx
    push cx
    push dx
    mov byte [wl_entity_bad], 0
    call wl_entity
    pop dx
    pop cx
    pop bx
    jnc .entity
    cmp byte [wl_entity_bad], 0
    jne .bad
    mov al, '&'                 ; unknown named references remain literal
    jmp .store
.entity:
    cmp al, 32
    jb .bad
    cmp al, 127
    jae .bad                    ; not a UTF-8 scalar; fail rather than mangle
.store:
    stosb
    or al, al
    jz .ok
    loop .copy
    mov byte [di-1], 0
.bad:
    stc
    ret
.ok:
    clc
    ret

; AL=index -> DI=record. Each field type byte + reserved + 32 name + 96 value.
wf_record:
    xor ah, ah
    mov di, WF_RECORD
    mul di
    mov di, ax
    add di, wf_fields
    ret

web_form_next:
    cmp byte [wf_count], 0
    je .empty
    mov cx, WF_FIELDS
.next:
    inc byte [wf_current]
    mov al, [wf_current]
    cmp al, [wf_count]
    jb .record
    mov byte [wf_current], 0
    xor al, al
.record:
    call wf_record
    cmp byte [di], 2
    jne web_form_label
    loop .next
.empty:
    mov byte [wf_supported], 0
    ret

web_form_label:
    mov si, di
    add si, 2
    mov bx, di
    mov di, weber_form_label
    mov cx, 22
.name:
    lodsb
    or al, al
    jz .value
    stosb
    loop .name
.value:
    mov al, 10
    stosb
    mov si, bx
    add si, WF_VALUE
    cmp byte [si], 0
    jne .nonempty
    mov si, wf_empty
    jmp .copy
.nonempty:
    cmp byte [bx], 1
    jne .copy
    mov si, wf_mask
.copy:
    mov cx, 22
.loop:
    lodsb
    stosb
    or al, al
    jz .done
    loop .loop
    mov byte [di], 0
.done:
    ret

; Explicit Submit prepares a private URL and, for POST, a separate body. They
; are never displayed/saved to WEBURL.TXT. POST retains the action query, GET
; replaces it. UTF-8 bytes are encoded; CR/LF cannot become HTTP headers.
web_form_prepare:
    mov byte [wf_pending], 0
    mov word [wf_body_length], 0
    mov byte [wf_request_url], 0
    mov byte [wf_request_body], 0
    cmp byte [wf_supported], 1
    jne .bad
    cmp byte [wf_count], 1
    jb .bad
    cmp byte [wf_count], WF_FIELDS
    ja .bad
    mov word [wf_encode_limit], wf_request_url+1018
    mov di, wf_request_url
    mov si, wf_action_url
.action:
    lodsb
    cmp al, '?'
    jne .fragment
    cmp byte [wf_is_post], 0
    je .query                    ; GET replaces action query per HTML
.fragment:
    cmp al, '#'
    je .query
    or al, al
    jz .query
    stosb
    jmp .action
.query:
    cmp byte [wf_is_post], 0
    jne .body
    mov al, '?'
    stosb
    jmp .build
.body:
    mov byte [di], 0
    mov di, wf_request_body
    mov word [wf_encode_limit], wf_request_body+1018
.build:
    mov [wf_output], di
    mov byte [wf_build_index], 0
.field:
    mov al, [wf_build_index]
    call wf_record
    mov si, di
    mov di, [wf_output]
    ; Save output separately because wf_record returns its pointer in DI.
    add si, 2
    call wf_encode
    jc .bad
    cmp di, [wf_encode_limit]
    jae .bad
    mov al, '='
    stosb
    mov al, [wf_build_index]
    push di
    call wf_record
    mov si, di
    add si, WF_VALUE
    pop di
    call wf_encode
    jc .bad
    inc byte [wf_build_index]
    mov al, [wf_build_index]
    cmp al, [wf_count]
    jae .done
    cmp di, [wf_encode_limit]
    jae .bad
    mov al, '&'
    stosb
    mov [wf_output], di
    jmp .field
.done:
    mov byte [di], 0
    cmp byte [wf_is_post], 0
    je .ready
    sub di, wf_request_body
    mov [wf_body_length], di
.ready:
    mov byte [wf_pending], 1
    clc
    ret
.bad:
    ; A caller cannot accidentally reuse a previous completed transaction.
    mov byte [wf_request_url], 0
    mov byte [wf_request_body], 0
    stc
    ret

wf_encode:
    lodsb
    or al, al
    jz .done
    cmp al, 'a'
    jb .upper
    cmp al, 'z'
    jbe .literal
.upper:
    cmp al, 'A'
    jb .digit
    cmp al, 'Z'
    jbe .literal
.digit:
    cmp al, '0'
    jb .other
    cmp al, '9'
    jbe .literal
.other:
    cmp al, '-'
    je .literal
    cmp al, '_'
    je .literal
    cmp al, '.'
    je .literal
    cmp al, '*'
    je .literal
    cmp al, ' '
    jne .escape
    mov al, '+'
    jmp .literal
.escape:
    push bx
    mov bx, di
    add bx, 3
    cmp bx, [wf_encode_limit]
    pop bx
    ja .bad
    mov ah, al
    mov al, '%'
    stosb
    mov al, ah
    mov cl, 4
    shr al, cl
    call wf_hex
    stosb
    mov al, ah
    and al, 15
    call wf_hex
    stosb
    jmp wf_encode
.literal:
    cmp di, [wf_encode_limit]
    jae .bad
    stosb
    jmp wf_encode
.done:
    clc
    ret
.bad:
    stc
    ret
wf_hex:
    add al, '0'
    cmp al, '9'
    jbe .done
    add al, 7
.done:
    ret

; HTML controls remain inert outside the first supported form. The parser
; calls this hook for FORM and INPUT tags; it uses native text metrics so a
; field is exactly one text row, with blank rows reserved for its frame.
web_html_form_reset:
    push ax
    push cx
    push di
    xor ax, ax
    mov di, field_text_start
    mov cx, 10
    rep stosw
    mov byte [wf_render_seen], 0
    mov byte [wf_render_active], 0
    pop di
    pop cx
    pop ax
    ret

web_html_form_control:
    push ax
    push bx
    push cx
    push dx
    push si
    cmp byte [wf_supported], 1
    jne .done
    mov si, tag_buffer
    mov bx, wf_form_tag
    call wf_tag_is
    jc .close
    mov byte [wf_render_active], 0
    cmp byte [wf_render_seen], 0
    jne .done
    mov byte [wf_render_seen], 1 ; saturate: form 257 must not wrap to first
    mov byte [wf_render_active], 1
    jmp .done
.close:
    mov bx, wf_close_tag
    call wf_tag_is
    jc .input
    mov byte [wf_render_active], 0
    jmp .done
.input:
    cmp byte [wf_render_active], 1
    jne .done
    mov bx, wf_input_tag
    call wf_tag_is
    jc .done
    mov si, wf_disabled
    call wf_attribute
    jnc .done
    mov si, wf_type
    call wf_attribute
    jc .name
    mov si, wf_attribute_value
    mov bx, wf_submit
    call wf_tag_is
    jnc .submit
    mov bx, wf_text
    call wf_tag_is
    jnc .name
    mov bx, wf_password
    call wf_tag_is
    jc .done                   ; hidden/checkbox/etc cannot alias a text name
.name:
    mov si, wf_name
    call wf_attribute
    jc .done
    push di
    mov di, wf_inline_name
    mov cx, 32
    call wf_copy_attribute
    pop di
    jc .done
    xor cx, cx
.find:
    cmp cl, [wf_count]
    jae .done
    push di
    mov al, cl
    call wf_record
    cmp byte [di], 2
    je .next
    mov bx, di
    add bx, 2
    mov si, wf_inline_name
.compare:
    lodsb
    cmp al, [bx]
    jne .next
    inc bx
    or al, al
    jnz .compare
    mov bx, cx
    shl bx, 1
    cmp word [field_text_end+bx], 0
    jne .next                  ; duplicate names map to their next record
    mov bx, di
    mov si, di
    add si, WF_VALUE
    cmp byte [si], 0
    jne .nonempty
    mov si, wf_empty
    jmp .field
.nonempty:
    cmp byte [bx], 1
    jne .field
    mov si, wf_mask
.field:
    mov bx, cx
    shl bx, 1
    pop di
    push bx
    call wf_inline_text
    pop bx
    mov [field_text_start+bx], ax
    mov [field_text_end+bx], dx
    jmp .done
.next:
    pop di
    inc cx
    jmp .find
.submit:
    mov si, wf_submit_label
    cmp byte [wf_is_post], 0
    je .submit_label
    mov si, wf_send_label
.submit_label:
    call wf_inline_text
    mov [submit_text_start], ax
    mov [submit_text_end], dx
.done:
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    ret

; SI label -> AX/DX document half-open range. Includes a one-space native
; inset; truncates using actual glyph widths instead of wrapping the frame.
wf_inline_text:
    call html_newline
    cmp di, document_text+WEB_BODY_MAX-128
    jae .full
    mov al, 10
    stosb
    mov [wf_inline_start], di
    mov al, ' '
    stosb
    mov word [text_column], 1
    call html_glyph_width
    mov [text_pixel_width], dx
    mov word [last_space], 0
.label:
    lodsb
    or al, al
    jz .end
    cmp al, 32
    jb .end
    cmp al, 127
    jb .width
    mov al, '?'
.width:
    call html_glyph_width
    add dx, [text_pixel_width]
    mov bx, [text_pixel_limit]
    sub bx, 6
    cmp dx, bx
    ja .end
    mov [text_pixel_width], dx
    stosb
    inc word [text_column]
    jmp .label
.end:
    mov dx, di
    sub dx, document_text
    mov ax, [wf_inline_start]
    sub ax, document_text
    push ax
    push dx
    call html_newline
    mov al, 10
    stosb
    pop dx
    pop ax
    ret
.full:
    xor ax, ax
    xor dx, dx
    ret

field_text_start times 4 dw 0
field_text_end times 4 dw 0
submit_text_start dw 0
submit_text_end dw 0
wf_render_seen db 0
wf_render_active db 0
wf_inline_start dw 0
wf_inline_name times 32 db 0
wf_submit db 'submit',0
wf_submit_label db 'Submit',0
wf_send_label db 'Send',0
wf_form_tag db 'form',0
wf_close_tag db '/form',0
wf_input_tag db 'input',0
wf_script_tag db 'script',0
wf_script_end db '/script',0
wf_style_tag db 'style',0
wf_style_end db '/style',0
wf_textarea_tag db 'textarea',0
wf_textarea_end db '/textarea',0
wf_head_tag db 'head',0
wf_head_end db '/head',0
wf_method db 'method',0
wf_enctype db 'enctype',0
wf_action db 'action',0
wf_name db 'name',0
wf_value db 'value',0
wf_type db 'type',0
wf_disabled db 'disabled',0
wf_get db 'get',0
wf_post db 'post',0
wf_urlencoded db 'application/x-www-form-urlencoded',0
wf_text db 'text',0
wf_password db 'password',0
wf_hidden db 'hidden',0
wf_empty db '(empty)',0
wf_mask db '********',0
wf_attr_name dw 0
wf_record_ptr dw 0
wf_output dw 0
wf_encode_limit dw 0
wf_build_index db 0
wf_field_type db 0
wf_parse_error db 0
wf_in_head db 0
wf_raw_end dw 0
wf_pending db 0
wf_attribute_value times 240 db 0
wf_request_url times 1024 db 0
wf_request_body times 1024 db 0
wf_body_length dw 0
weber_form_label times 64 db 0
wf_state:
wf_supported db 0
wf_count db 0
wf_current db 0
wf_active db 0
wf_notice_seen db 0
wf_return_menu dw 0
wf_return_view dw 0
wf_return_zoom dw 0
wf_action_url times 256 db 0
wf_fields times WF_FIELDS*WF_RECORD db 0
; Appended rather than inserted so the existing field-record offsets stay
; stable. The caller persists this byte across the external PCE editor.
wf_is_post db 0
wf_state_end:
