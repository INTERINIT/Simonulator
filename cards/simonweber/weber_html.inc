; SimonWeber's bounded HTML-to-text parser, executed by the Simon 8086/V30.
; No active content is evaluated. All output and link buffers have hard bounds.
; Input: html_buffer, html_length. Output: document_text, document_length,
; link_count and link_urls (up to 8 absolute/relative href strings).
; link_text_start/end are 8 word arrays of half-open document_text byte
; offsets. They exclude the [n] marker and outer whitespace. Empty links
; have start=end=0 and must not become UI hit targets. Reflow rebuilds them.

%define WEB_BODY_MAX 8192
%define WEB_URL_MAX 240
%define WEB_LINK_MAX 8

weber_parse_html:
    mov byte [render_plain], 0
    jmp weber_parse_document

weber_parse_text:
    mov byte [render_plain], 1

weber_parse_document:
    push es
    push ds
    pop es
    cld
%ifdef WEB_HTTP_FORMS
    call web_html_form_reset
%endif
    mov di, link_text_start
    xor ax, ax
    mov cx, WEB_LINK_MAX*2
    rep stosw
    mov byte [active_link], 0ffh
    mov si, html_buffer
    mov ax, [html_length]
    add ax, si
    mov [html_end], ax
    mov di, document_text
    mov byte [link_count], 0
    mov byte [html_skip], 0
    mov byte [html_head], 0
    mov byte [plain_cr], 0
    mov word [text_column], 0
    mov word [text_pixel_width], 0
    mov word [last_space], 0
.next:
    cmp si, [html_end]
    jae .done
    lodsb
    cmp byte [render_plain], 0
    je .html
    cmp byte [plain_cr], 0
    je .plain_character
    mov byte [plain_cr], 0
    cmp al, 10
    je .next
.plain_character:
    cmp al, 13
    jne .plain_lf
    mov byte [plain_cr], 1
    jmp .plain_newline
.plain_lf:
    cmp al, 10
    jne .emit
.plain_newline:
    ; Unlike HTML whitespace, explicit plain-text blank lines matter.
    cmp di, document_text+WEB_BODY_MAX-2
    jae .next
    mov al, 10
    stosb
    mov word [text_column], 0
    mov word [text_pixel_width], 0
    mov word [last_space], 0
    jmp .next
.html:
    cmp al, '<'
    je .tag
    cmp byte [html_skip], 0
    jne .next
    cmp byte [html_head], 0
    jne .next
    cmp al, '&'
    jne .emit
    call html_entity
.emit:
    call html_emit
    jmp .next
.tag:
    ; Script/style and the suppressed RCDATA containers are not ordinary
    ; markup. A comparison '<', fake tag, or '<!--' inside them must not
    ; consume their real closing tag and hide later visible paragraphs.
    ; The opening tag_name remains untouched until its matching end tag.
    cmp byte [html_skip], 0
    je .markup
    call html_rawtext_end
    jc .next
    jmp .read_tag
.markup:
    ; A comment may contain '>' and apparent live tags. Its terminator is
    ; '-->', not the first greater-than sign used by ordinary tag parsing.
    mov ax, [html_end]
    sub ax, si
    cmp ax, 3
    jb .read_tag
    cmp word [si], '!-'
    jne .read_tag
    cmp byte [si+2], '-'
    jne .read_tag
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
    jmp .next
.read_tag:
    call html_read_tag
    call html_apply_tag
    jmp .next
.done:
    mov byte [active_link], 0ffh
    mov byte [di], 0
    sub di, document_text
    mov [document_length], di
    pop es
    ret

; SI follows '<' in a suppressed raw-text/RCDATA container. CF=0 only for
; its own ASCII-case-insensitive end tag, with an HTML tag-name boundary.
; Preserve the source pointer so normal tag collection can consume that
; closing token. No source bytes are interpreted as JS/CSS or executed.
html_rawtext_end:
    push ax
    push bx
    push si
    cmp si, [html_end]
    jae .no
    cmp byte [si], '/'
    jne .no
    inc si
    mov bx, tag_name
.name:
    cmp byte [bx], 0
    je .boundary
    cmp si, [html_end]
    jae .no
    lodsb
    call html_lower
    cmp al, [bx]
    jne .no
    inc bx
    jmp .name
.boundary:
    cmp si, [html_end]
    jae .no
    mov al, [si]
    cmp al, '>'
    je .yes
    cmp al, '/'
    je .yes
    cmp al, ' '
    je .yes
    cmp al, 9
    je .yes
    cmp al, 10
    je .yes
    cmp al, 12
    je .yes
    cmp al, 13
    je .yes
.no:
    stc
    jmp .done
.yes:
    clc
.done:
    pop si
    pop bx
    pop ax
    ret

; Bounded tag collection preserves href case, including query strings.
html_read_tag:
    push di
    mov di, tag_buffer
    mov cx, 255
    xor bx, bx
.next:
    cmp si, [html_end]
    jae .done
    lodsb
    cmp al, '"'
    je .quote
    cmp al, 27h
    je .quote
    cmp al, '>'
    jne .store
    or bl, bl
    jz .done
    jmp .store
.quote:
    or bl, bl
    jnz .close_quote
    mov bl, al
    jmp .store
.close_quote:
    cmp bl, al
    jne .store
    xor bl, bl
.store:
    jcxz .next
    stosb
    dec cx
    jmp .next
.done:
    mov al, 0
    stosb
    pop di
    ret

html_lower:
    cmp al, 'A'
    jb .done
    cmp al, 'Z'
    ja .done
    add al, 32
.done:
    ret

html_apply_tag:
    push si
    mov si, tag_buffer
    cmp byte [si], '!'
    je .done
    cmp byte [si], '/'
    jne .name
    inc si
.name:
    mov bx, tag_name
    mov cx, 15
.name_loop:
    lodsb
    cmp al, ' '
    jbe .name_done
    cmp al, '/'
    je .name_done
    call html_lower
    mov [bx], al
    inc bx
    loop .name_loop
.name_done:
    mov byte [bx], 0
    mov ax, [tag_name]
    cmp ax, 'sc'
    je .script
    cmp ax, 'st'
    je .style
    cmp ax, 'he'
    je .head
    cmp ax, 'te'
    je .textarea
    cmp ax, 'ti'
    je .title
    cmp byte [html_skip], 0
    jne .done
    cmp byte [html_head], 0
    jne .done
%ifdef WEB_HTTP_FORMS
    ; The form adapter owns successful controls/ranges; markup inside
    ; script/style/head is never interactive. Inline fields end any link so
    ; a placeholder cannot accidentally inherit an enclosing anchor target.
    cmp ax, 'in'
    jne .form_tag
    cmp word [tag_name+2], 'pu'
    jne .normal_tag
    cmp word [tag_name+4], 't'
    jne .normal_tag
    jmp .form_control
.form_tag:
    cmp ax, 'fo'
    jne .normal_tag
    cmp word [tag_name+2], 'rm'
    jne .normal_tag
    cmp byte [tag_name+4], 0
    jne .normal_tag
.form_control:
    mov byte [active_link], 0ffh
    call web_html_form_control
    jmp .done
.normal_tag:
%endif
    cmp ax, 'br'
    je .newline
    cmp ax, 'li'
    je .newline
    cmp ax, 'di'
    je .newline
    cmp ax, 'tr'
    je .newline
    cmp ax, 'hr'
    je .newline
    cmp byte [tag_name], 'p'
    je .newline
    cmp byte [tag_name], 'h'
    je .newline
    cmp byte [tag_name], 'a'
    jne .done
    cmp byte [tag_name+1], 0
    jne .done
    ; Nested/malformed anchors implicitly close the previous anchor. Text
    ; in a following <a> without href must not inherit its clickable range.
    mov byte [active_link], 0ffh
    cmp byte [tag_buffer], '/'
    je .done
    call html_extract_link
    jmp .done
.script:
    cmp word [tag_name+2], 'ri'
    jne .done
    cmp word [tag_name+4], 'pt'
    jne .done
    cmp byte [tag_name+6], 0
    jne .done
    mov al, 1
    jmp .skip_tag
.style:
    cmp word [tag_name+2], 'yl'
    jne .done
    cmp word [tag_name+4], 'e'
    jne .done
    mov al, 2
    jmp .skip_tag
.head:
    cmp word [tag_name+2], 'ad'
    jne .done
    cmp byte [tag_name+4], 0
    jne .done
    cmp byte [html_skip], 0
    jne .done                  ; </head> text inside script is not a real end
    mov byte [html_head], 0
    cmp byte [tag_buffer], '/'
    je .done
    mov byte [html_head], 1
    jmp .done
.textarea:
    cmp word [tag_name+2], 'xt'
    jne .done
    cmp word [tag_name+4], 'ar'
    jne .done
    cmp word [tag_name+6], 'ea'
    jne .done
    cmp byte [tag_name+8], 0
    jne .done
    mov al, 4
    jmp .skip_tag
.title:
    cmp word [tag_name+2], 'tl'
    jne .done
    cmp word [tag_name+4], 'e'
    jne .done
    mov al, 5
.skip_tag:
    cmp byte [tag_buffer], '/'
    je .end_skip
    cmp byte [html_skip], 0
    jne .done
    mov [html_skip], al
    jmp .done
.end_skip:
    cmp al, [html_skip]
    jne .done
    mov byte [html_skip], 0
    jmp .done
.newline:
    call html_newline
.done:
    pop si
    ret

html_extract_link:
    cmp byte [link_count], WEB_LINK_MAX
    jae .done
    push di
    mov si, tag_buffer
.skip_name:
    lodsb
    or al, al
    jz .exit
    cmp al, ' '
    ja .skip_name
.attribute:
    mov al, [si]
    or al, al
    jz .exit
    cmp al, '/'
    je .skip_space
    cmp al, 32
    ja .key_start
.skip_space:
    inc si
    jmp .attribute
.key_start:
    mov bx, href_name
    mov byte [href_match], 1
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
    je .key_matched
    mov byte [href_match], 0
.key_matched:
    inc si
    cmp byte [bx], 0
    je .key
    inc bx
    jmp .key
.key_end:
    cmp byte [bx], 0
    je .equals
    mov byte [href_match], 0
.equals:
    mov al, [si]
    or al, al
    jz .exit
    cmp al, 32
    ja .equal_sign
    inc si
    jmp .equals
.equal_sign:
    cmp al, '='
    jne .attribute
    inc si
.value:
    mov al, [si]
    or al, al
    jz .exit
    cmp al, 32
    ja .value_start
    inc si
    jmp .value
.value_start:
    xor dx, dx
    cmp al, '"'
    je .quoted
    cmp al, 27h
    je .quoted
    jmp .choose_value
.quoted:
    mov dl, al
    inc si
.choose_value:
    cmp byte [href_match], 0
    jne .copy_start
.skip_value:
    lodsb
    or al, al
    jz .exit
    or dl, dl
    jz .skip_unquoted
    cmp al, dl
    jne .skip_value
    jmp .attribute
.skip_unquoted:
    cmp al, 32
    ja .skip_value
    jmp .attribute
.copy_start:
    xor ax, ax
    mov al, [link_count]
    mov ah, al
    xor al, al
    add ax, link_urls
    mov di, ax
    mov bx, di
    mov cx, WEB_URL_MAX-1
.copy:
    lodsb
    or al, al
    jz .value_nul
    cmp al, dl
    je .copied
    or dl, dl
    jnz .copy_byte
    cmp al, ' '
    jbe .copied
.copy_byte:
    ; Only ASCII URI bytes are supported by the guest resolver. Reject
    ; controls/space and overflow rather than making a clickable truncation.
    cmp al, 33
    jb .exit
    cmp al, 127
    jae .exit
    jcxz .exit
    stosb
    dec cx
    jmp .copy
.value_nul:
    or dl, dl
    jnz .exit
.copied:
    mov byte [di], 0
    cmp di, bx
    je .exit
    mov si, bx
    call html_link_allowed
    jc .exit
    inc byte [link_count]
    pop di
    mov al, ' '
    call html_emit
    mov al, '['
    call html_emit
    mov al, [link_count]
    add al, '0'
    call html_emit
    mov al, ']'
    call html_emit
    mov al, ' '
    call html_emit
    mov al, [link_count]
    dec al
    mov [active_link], al
    ret
.exit:
    pop di
.done:
    ret

; Reject non-web schemes before exposing a UI hit target. Resolution of
; relative paths/fragments is still performed by the main browser on click.
; Entity-obfuscated schemes are conservatively rejected in the first path
; component; entities in ordinary /paths and ?queries remain supported.
html_link_allowed:
    push ax
    push bx
    push si
    mov bx, si
.scan:
    lodsb
    or al, al
    jz .good
    cmp al, '/'
    je .good
    cmp al, '?'
    je .good
    cmp al, '#'
    je .good
    cmp al, '&'
    je .bad
    cmp al, ':'
    jne .scan
    mov ax, [bx]
    or ax, 2020h
    cmp ax, 'ht'
    jne .bad
    mov ax, [bx+2]
    or ax, 2020h
    cmp ax, 'tp'
    jne .bad
    cmp byte [bx+4], ':'
    je .http
    mov al, [bx+4]
    or al, 20h
    cmp al, 's'
    jne .bad
    cmp byte [bx+5], ':'
    jne .bad
    inc bx
.http:
    cmp word [bx+5], '//'
    jne .bad
    mov al, [bx+7]
    or al, al
    jz .bad
    cmp al, '/'
    je .bad
    cmp al, '?'
    je .bad
    cmp al, '#'
    je .bad
.good:
    clc
    jmp .out
.bad:
    stc
.out:
    pop si
    pop bx
    pop ax
    ret

; Decode common HTML entities. Unknown entities remain visible as '?'.
html_entity:
    push bx
    push cx
    push dx
    push di
    mov bx, si
    mov di, entity_buffer
    mov cx, 12
.read:
    cmp si, [html_end]
    jae .literal
    lodsb
    cmp al, ';'
    je .decode
    cmp al, ' '
    jbe .literal
    cmp al, '<'
    je .literal
    stosb
    loop .read
.literal:
    mov si, bx
    mov al, '&'
    jmp .done
.decode:
    xor al, al
    stosb
    mov al, '?'
    mov dx, [entity_buffer]
    cmp dx, 'am'
    jne .lt
    mov al, '&'
    jmp .done
.lt:
    cmp dx, 'lt'
    jne .gt
    mov al, '<'
    jmp .done
.gt:
    cmp dx, 'gt'
    jne .quot
    mov al, '>'
    jmp .done
.quot:
    cmp dx, 'qu'
    jne .apos
    mov al, '"'
    jmp .done
.apos:
    cmp dx, 'ap'
    jne .nbsp
    mov al, 27h
    jmp .done
.nbsp:
    cmp dx, 'nb'
    jne .number
    mov al, ' '
    jmp .done
.number:
    cmp byte [entity_buffer], '#'
    jne .done
    mov bx, entity_buffer+1
    xor ax, ax
    mov cx, 10
    cmp byte [bx], 'x'
    je .hex
    cmp byte [bx], 'X'
    jne .numeric
.hex:
    inc bx
    mov cx, 16
.numeric:
    mov dl, [bx]
    or dl, dl
    jz .number_done
    sub dl, '0'
    cmp dl, 9
    jbe .digit
    or dl, 20h
    sub dl, 27h
.digit:
    xor dh, dh
    cmp dx, cx
    jae .invalid
    push dx
    mul cx
    pop dx
    add ax, dx
    cmp ax, 126
    ja .invalid
    inc bx
    jmp .numeric
.number_done:
    cmp al, 32
    jae .done
.invalid:
    mov al, '?'
.done:
    pop di
    pop dx
    pop cx
    pop bx
    ret

; Collapse HTML whitespace and wrap whole words at native font pixel advances.
; The host application sets text_pixel_limit and DS:text_width_table (95 byte
; advances for ASCII 32..126).  Either value zero retains text_columns fallback.
; Pixel mode intentionally ignores text_columns: proportional narrow letters
; must fill the same viewport rather than inherit a worst-case character count.
html_emit:
    cmp di, document_text+WEB_BODY_MAX-4
    jae .done
    cmp al, 32
    ja .visible
    mov al, ' '
    cmp word [text_column], 0
    je .done
    cmp byte [di-1], ' '
    je .done
.visible:
    cmp al, 127
    jb .ascii
    mov al, '?'
.ascii:
    call html_glyph_width
    mov [text_glyph_width], dx
.fit:
    cmp word [text_pixel_limit], 0
    je .column_limit
    cmp word [text_width_table], 0
    je .column_limit
    mov cx, [text_pixel_width]
    add cx, [text_glyph_width]
    cmp cx, [text_pixel_limit]
    jbe .store
    jmp .wrap
.column_limit:
    xor bx, bx
    mov bl, [text_columns]
    cmp [text_column], bx
    jb .store
.wrap:
    ; A delimiter falling beyond the right edge is consumed by the newline;
    ; moving the previous complete word would make an unnecessarily short row.
    cmp al, ' '
    jne .wrap_word
    call html_newline
    ret
.wrap_word:
    ; Reuse the last inter-word space as LF. This keeps whole words on the
    ; LCD without inserting bytes or moving the bounded document buffer.
    mov bx, [last_space]
    or bx, bx
    jz .hard_wrap
    mov byte [bx], 10
    mov cx, di
    sub cx, bx
    dec cx
    mov [text_column], cx
    mov word [last_space], 0
    ; The trailing word now begins the next row.  Recompute its native width
    ; without touching SI, which still points into the source HTML/plain text.
    push ax
    push si
    lea si, [bx+1]
    mov word [text_pixel_width], 0
.measure_tail:
    cmp si, di
    jae .tail_done
    lodsb
    call html_glyph_width
    add [text_pixel_width], dx
    jmp .measure_tail
.tail_done:
    pop si
    pop ax
    ; An unbroken word may itself exceed the viewport. Recheck before storing
    ; so the first overflowing character is hard-wrapped, never drawn outside.
    jmp .fit
.hard_wrap:
    push ax
    call html_newline
    pop ax
    cmp al, ' '
    je .done
.store:
    cmp al, ' '
    jne .character
    mov [last_space], di
.character:
    ; Track only actual printable link text. Hard wraps append LF and soft
    ; wraps replace a previous space, so all recorded byte offsets stay valid.
    cmp byte [active_link], 0ffh
    je .emit_character
    cmp al, ' '
    je .emit_character
    push ax
    push bx
    xor bx, bx
    mov bl, [active_link]
    shl bx, 1
    mov ax, di
    sub ax, document_text
    cmp word [link_text_end+bx], 0
    jne .link_end
    mov [link_text_start+bx], ax
.link_end:
    inc ax
    mov [link_text_end+bx], ax
    pop bx
    pop ax
.emit_character:
    stosb
    inc word [text_column]
    mov dx, [text_glyph_width]
    add [text_pixel_width], dx
.done:
    ret

; AL is printable ASCII. Return its unsigned native advance in DX.  Zero
; advances are treated as one pixel so malformed metadata cannot disable the
; document/page bounds or overflow a line counter.  AX and BX are preserved.
html_glyph_width:
    push bx
    mov dx, 1
    mov bx, [text_width_table]
    or bx, bx
    jz .done
    xor dx, dx
    mov dl, al
    sub dx, 32
    add bx, dx
    xor dx, dx
    mov dl, [bx]
    or dx, dx
    jnz .done
    inc dx
.done:
    pop bx
    ret

html_newline:
    cmp word [text_column], 0
    je .done
    cmp di, document_text+WEB_BODY_MAX-4
    jae .done
    mov al, 10
    stosb
    mov word [text_column], 0
    mov word [text_pixel_width], 0
    mov word [last_space], 0
.done:
    ret

; Make one viewport (22 lines) from the document. AX is the byte offset.
; Returns next_page_offset=0 at end, or the next byte offset for pagination.
weber_make_page:
    push es
    push ds
    pop es
    mov si, document_text
    add si, ax
    mov di, weber_page
    xor cx, cx
    mov cl, [page_lines]
    xor bx, bx
    mov word [next_page_offset], 0
.copy:
    cmp di, weber_page+2047
    jb .copy_byte
    ; A viewport must fit the caller-owned 2048-byte string even with narrow
    ; glyphs and many rows. Prefer its last complete row, then resume at exactly
    ; that byte on Next. Only a single pathological >2047-byte row is split.
    or bx, bx
    jz .next_page
    mov si, bx
    mov di, dx
    jmp .next_page
.copy_byte:
    lodsb
    or al, al
    jz .done
    stosb
    cmp al, 10
    jne .copy
    mov bx, si
    mov dx, di
    loop .copy
.next_page:
    cmp byte [si], 0
    je .done
    mov ax, si
    sub ax, document_text
    mov [next_page_offset], ax
.done:
    mov byte [di], 0
    pop es
    ret

html_end dw 0
render_plain db 0
plain_cr db 0
html_skip db 0
html_head db 0
text_column dw 0
text_columns db 24
page_lines db 22
text_pixel_limit dw 0
text_width_table dw 0
text_pixel_width dw 0
text_glyph_width dw 0
last_space dw 0
tag_buffer times 256 db 0
tag_name times 16 db 0
entity_buffer times 16 db 0
href_name db 'href',0
href_match db 0
document_length dw 0
document_text times WEB_BODY_MAX db 0
link_count db 0
active_link db 0ffh
link_text_start times WEB_LINK_MAX dw 0
link_text_end times WEB_LINK_MAX dw 0
link_urls times WEB_LINK_MAX*256 db 0
next_page_offset dw 0
