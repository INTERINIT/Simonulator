; SimonWeber 0.1 - independent IBM Simon Navigator browser card application.
bits 16
cpu 8086
org 0

%define WEB_GO       0064h
%define WEB_URL      0065h
%define WEB_NEXT     0066h
%define WEB_PREV     0067h
%define WEB_LINKS    0068h
%define WEB_SETTINGS 0069h
%define WEB_FULL     006bh
%define WEB_MENU     006fh
%define WEB_ZOOM     0070h
%define WEB_HTTP_PROGRESS 1
%define WEB_HTTP_FORMS 1

start:
    push cs
    pop ds
    push ds
    pop es
    cld
    mov [weber_segment], ds
    ; A removed/full card must return an error, not enter DOS Abort/Retry UI.
    mov dx, web_disk_error
    mov ax, 2524h
    int 21h
    call web_load_url
    call web_load_number
    call web_load_mode
    call web_initial_mode
    call web_set_welcome
    call weber_ui_init
    call web_form_restore
    call web_change_layout
    call web_form_return_scroll
    call web_url_autoload
.events:
    call weber_ui_dispatch
    cmp ax, 80h
    jb .ordinary_event
    cmp ax, 0a0h
    jae .ordinary_event
    call weber_ui_link_index
    jc .events
    cmp dx, 1
    je .inline_field
    cmp dx, 2
    je .submit_form
    cmp al, [link_count]
    jae .events
    mov ah, al
    xor al, al
    add ax, link_urls
    mov si, ax
    mov bx, fetched_url
    mov di, weber_url
    call web_resolve_link
    jc .events
    call web_browse
    jmp .events
.inline_field:
    cmp al, [wf_count]
    jae .events
    mov [wf_current], al
    call wf_record
    call web_form_label
    mov word [wf_return_menu], 0
    jmp .edit_field
.ordinary_event:
    cmp ax, WEB_GO
    jne .url
    call web_browse
    jmp .events
.url:
    cmp ax, WEB_URL
    jne .next
    cmp word [menu_open], 2
    jne .edit_url
    call web_form_next
    call weber_ui_redraw
    jmp .events
.edit_url:
    call web_save_url
    jc .storage_error
    call web_url_mark_edit
    jc .storage_error
    mov word [weber_stage], 6
    call weber_ui_edit_url
    jmp .events
.next:
    cmp ax, WEB_NEXT
    jne .previous
    mov ax, [next_page_offset]
    or ax, ax
    jz .events
    mov bx, [page_index]
    cmp bx, 2046
    jae .events
    add bx, 2
    mov [page_index], bx
    mov [page_history+bx], ax
    call weber_make_page
    call web_update_interactive
    call weber_ui_redraw
    jmp .events
.previous:
    cmp ax, WEB_PREV
    jne .links
    mov bx, [page_index]
    or bx, bx
    jz .events
    sub bx, 2
    mov [page_index], bx
    mov ax, [page_history+bx]
    call weber_make_page
    call web_update_interactive
    call weber_ui_redraw
    jmp .events
.links:
    cmp ax, WEB_LINKS
    jne .settings
    cmp word [menu_open], 2
    jne .select_link
    mov word [wf_return_menu], 2
.edit_field:
    mov ax, [full_screen]
    mov [wf_return_view], ax
    mov ax, [zoom_index]
    mov [wf_return_zoom], ax
    ; The native editor is not a masked password dialog; warn before entry.
    cmp byte [wf_notice_seen], 1
    je .field_notice_done
    mov bx, wf_help_stem
    call weber_ui_message
    mov byte [wf_notice_seen], 1
.field_notice_done:
    call web_form_edit
    jmp .storage_error
.select_link:
    cmp byte [link_count], 0
    je .events
    call web_close_menu
    call web_select_link
    call weber_ui_redraw
    jmp .events
.settings:
    cmp ax, WEB_SETTINGS
    jne .full
    cmp word [menu_open], 2
    jne .connection_settings
.submit_form:
    cmp byte [wf_supported], 1
    jne .events
    call web_form_prepare
    jc .storage_error
    call web_browse
    jmp .events
.connection_settings:
    call web_close_menu
    call weber_ui_redraw
    inc byte [connection_mode]
    cmp byte [connection_mode], 3
    jb .mode_selected
    mov byte [connection_mode], 0
.mode_selected:
    call web_save_mode
    cmp byte [connection_mode], 2
    jne .manual_mode
    mov bx, auto_help_stem
    jmp .mode_info
.manual_mode:
    cmp byte [connection_mode], 0
    jne .wired
    mov bx, amps_help_stem
    jmp .mode_info
.wired:
    mov bx, wired_help_stem
.mode_info:
    call weber_ui_message
    jmp .events
.full:
    cmp ax, WEB_FULL
    jne .menu
    call web_close_menu
    xor word [full_screen], 1
    call web_change_layout
    jmp .events
.menu:
    cmp ax, WEB_MENU
    jne .zoom
    cmp word [menu_open], 2
    jne .menu_toggle
    mov word [menu_open], 1
    jmp .menu_set
.menu_toggle:
    xor word [menu_open], 1
.menu_set:
    mov ax, [menu_open]
    call weber_ui_set_menu
    call weber_ui_redraw
    jmp .events
.zoom:
    cmp ax, WEB_ZOOM
    jne .help
    cmp word [menu_open], 1
    jne .zoom_text
    cmp byte [wf_supported], 1
    jne .no_form
    mov word [menu_open], 2
    mov ax, 2
    call weber_ui_set_menu
    call weber_ui_redraw
    jmp .events
.no_form:
    mov bx, wf_empty_stem
    call weber_ui_message
    jmp .events
.zoom_text:
    ; Large Text is a native two-state button, not a continuous slider.
    xor word [zoom_index], 1
    call web_change_layout
    jmp .events
.normal_view:
    mov word [full_screen], 0
    call web_change_layout
    jmp .events
.help:
    cmp ax, 0ah
    jne .phone
    call web_close_menu
    call weber_ui_redraw
    mov bx, help_stem
    call weber_ui_message
    jmp .events
.phone:
    cmp ax, 0bh
    jne .office
    mov bx, web_phone_command
    jmp weber_ui_launch
.office:
    cmp ax, 0ch
    je .leave
    cmp ax, 0dh
    jne .events
    cmp word [menu_open], 0
    jne .close_menu
    cmp word [full_screen], 0
    jne .normal_view
.leave:
    mov bx, web_office_command
    jmp weber_ui_launch
.close_menu:
    cmp word [menu_open], 2
    jne .leave_menu
    mov word [menu_open], 1
    mov ax, 1
    call weber_ui_set_menu
    call weber_ui_redraw
    jmp .events
.leave_menu:
    call web_close_menu
    call weber_ui_redraw
    jmp .events
.storage_error:
    mov bx, storage_help_stem
    call weber_ui_message
    jmp .events

web_browse:
    call web_close_menu
    mov word [progress_percent], 0
    mov word [progress_tick], 0
    xor ax, ax
    call weber_ui_set_progress
    mov word [weber_error], 0
    call web_validate_url
    jc .bad_url
    mov al, [connection_mode]
    cmp al, 2
    jne .line_selected
    ; A000 resamples the accessory identification pins. Match stock Mail:
    ; connector ID zero selects the onboard modem's RJ11 landline route.
    call weber_modem_connector
    or ax, ax
    mov al, 0
    jnz .line_selected
    mov al, 1
.line_selected:
    mov [active_mode], al
    mov word [connecting_line], 'AM'
    mov word [connecting_line+2], 'PS'
    or al, al
    jz .line_text_ready
    mov word [connecting_line], 'RJ'
    mov word [connecting_line+2], '11'
.line_text_ready:
    mov si, connecting_text
    call web_set_page
    call weber_ui_redraw
    mov word [weber_stage], 1
    cmp byte [active_mode], 0
    jne .modem
    call weber_rf_connect
    or ax, ax
    jnz .failure
.modem:
    mov word [weber_stage], 2
    call web_uart_save
    call weber_modem_prepare
    call web_uart_open
    mov si, reset_command
    call web_modem_command
    jc .modem_error
    mov si, setup_command
    call web_modem_command
    jc .modem_error
    cmp byte [active_mode], 0
    jne .landline
    mov si, cellular_dial
    call web_send_string
    jmp .carrier
.landline:
    mov si, wired_dial
    call web_send_string
    jc .modem_error
    mov si, weber_number
    call web_send_string
    jc .modem_error
    mov si, command_cr
    call web_send_string
.carrier:
    jc .modem_error
    mov cx, 1092
    call web_await_connect
    jc .carrier_error
    mov byte [modem_connected], 1
    mov word [weber_stage], 3
    mov al, [wf_pending]
    cmp byte [wf_is_post], 0
    je .form_method_saved
    shl al, 1                     ; 1=GET query, 2=POST body, 0=plain navigation
.form_method_saved:
    mov [web_form_response], al
    call weber_http_get
    mov [weber_error], ax
    ; A gateway may omit final-address metadata. A form response then belongs
    ; to its action, not the previous page. Select it before clearing private
    ; request buffers; a valid redirect address overrides this fallback.
    mov si, weber_url
    cmp byte [wf_pending], 0
    je .response_base
    mov si, wf_request_url
.response_base:
    cmp byte [http_final_url], 0
    je .have_final_url
    mov si, http_final_url
.have_final_url:
    mov di, fetched_url
    call web_copy_url
    call web_clear_form_request
    call web_modem_hang
    call web_uart_close
    call weber_rf_end
    call weber_modem_restore
    mov ax, [weber_error]
    or ax, ax
    jnz .failure
    cmp byte [web_form_response], 1
    jne .safe_address
    ; A password field may have ANY name. Never rely on a name blacklist to
    ; keep form query values out of the address bar or WEBURL.TXT.
    mov si, fetched_url
.strip_form_query:
    lodsb
    or al, al
    jz .safe_address
    cmp al, '?'
    jne .strip_form_query
    mov byte [si-1], 0
.safe_address:
    mov si, fetched_url
    mov di, weber_url
    call web_copy_url
    call web_forms_scan
    call web_render_document
    mov word [weber_stage], 4
    mov word [progress_percent], 100
    mov ax, 100
    call weber_ui_set_progress
    call web_save_url
    call weber_ui_redraw
    ret

.modem_error:
    mov ax, 4
    jmp .failure
.carrier_error:
    mov ax, 5
    jmp .failure
.bad_url:
    mov ax, 6
.failure:
    call web_clear_form_request
    mov byte [wf_supported], 0
    mov [weber_error], ax
    cmp byte [uart_owned], 0
    je .no_uart
    call web_modem_hang
    call web_uart_close
.no_uart:
    call weber_rf_end
    call weber_modem_restore
    mov word [weber_stage], 5
    mov di, error_digits
    mov ax, [weber_error]
    mov bl, 10
    div bl
    add ax, 3030h
    mov [di], al
    mov [di+1], ah
    mov si, failed_text
    call web_set_page
    call weber_ui_redraw
    ret

; Clear encoded values on EVERY exit, including failure before dialing. A
; failed POST is never retried implicitly; Refresh remains ordinary GET.
web_clear_form_request:
    push ax
    push cx
    push di
    push es
    push ds
    pop es
    xor ax, ax
    mov byte [wf_pending], 0
    mov word [wf_body_length], 0
    mov di, wf_request_url
    mov cx, 1024
    rep stosb
    mov di, wf_request_body
    mov cx, 1024
    rep stosb
    pop es
    pop di
    pop cx
    pop ax
    ret

; Reflow the retained response at a native font/viewport size, not a scaled
; framebuffer. Restart at the first text page so offsets cannot go stale.
web_change_layout:
    mov ax, [full_screen]
    call weber_ui_set_view
    mov ax, [zoom_index]
    call weber_ui_set_zoom
    call weber_ui_metrics
    mov [text_columns], al
    mov [page_lines], bl
    call weber_ui_pixel_metrics
    mov [text_pixel_limit], ax
    mov [text_width_table], bx
    call web_render_document
    call weber_ui_redraw
    ret

web_close_menu:
    mov word [menu_open], 0
    xor ax, ax
    call weber_ui_set_menu
    ret

; True response-body byte progress, not a timer-driven animation.  Drawing is
; rate-limited to at most three updates per second so the original V30 and
; COM2 receive interrupt continue to make progress at 2400 bps.
web_http_progress:
    pushf
    push ax
    push bx
    push cx
    push dx
    push si
    push di
    push es
    call web_ticks
    mov bx, ax
    sub ax, [progress_tick]
    cmp ax, 6
    jae .measure
    mov ax, [html_length]
    cmp ax, [http_length]
    jne .done
.measure:
    mov [progress_tick], bx
    mov bx, [http_length]
    or bx, bx
    jz .empty
    cmp bx, 0ffffh
    je .done
    mov ax, [html_length]
    mov cx, 100
    mul cx
    div bx
    cmp ax, 100
    jbe .update
.empty:
    mov ax, 100
.update:
    cmp ax, [progress_percent]
    je .done
    mov [progress_percent], ax
    call weber_ui_set_progress
.done:
    pop es
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    pop ax
    popf
    ret

web_set_welcome:
    mov si, welcome_html
    mov byte [http_plain], 0
    jmp web_copy_page

web_set_page:
    mov byte [http_plain], 1
web_copy_page:
    mov di, html_buffer
.copy:
    lodsb
    mov [di], al
    inc di
    or al, al
    jnz .copy
    sub di, html_buffer+1
    mov [html_length], di
    jmp web_render_document

web_render_document:
    cmp byte [http_plain], 0
    jne .plain
    call weber_parse_html
    jmp .rendered
.plain:
    call weber_parse_text
.rendered:
    mov byte [selected_link], 0
    mov word [page_index], 0
    mov word [page_history], 0
    xor ax, ax
    call weber_make_page
    call web_update_interactive
    ret

; Native hit regions are rebuilt from the same byte ranges and proportional
; metrics used for the visible page. Reflow/Next/Prev cannot leave stale areas.
web_update_interactive:
    mov bx, [page_index]
    mov ax, [page_history+bx]
    xor cx, cx
    mov cl, [link_count]
    mov si, link_text_start
    mov di, link_text_end
    call weber_ui_set_links
    mov si, field_text_start
    mov di, field_text_end
    mov ax, [submit_text_start]
    mov bx, [submit_text_end]
    call weber_ui_set_forms
    ret

web_validate_url:
    mov si, weber_url
    mov bx, http_prefix
    call web_prefix_nocase
    jnc .characters
    mov si, weber_url
    mov bx, https_prefix
    call web_prefix_nocase
    jc .bad
.characters:
    cmp byte [si], 0
    je .bad
    mov si, weber_url
    mov cx, 240
.next:
    lodsb
    or al, al
    jz .good
    cmp al, 32
    jbe .bad
    cmp al, 127
    jae .bad
    loop .next
.bad:
    stc
    ret
.good:
    clc
    ret

web_load_url:
    mov dx, url_file
    mov ax, 3d00h
    int 21h
    jc .done
    mov bx, ax
    mov dx, url_scratch
    mov cx, 240
    mov ah, 3fh
    int 21h
    pushf
    push ax
    mov ah, 3eh
    int 21h
    pop ax
    popf
    jc .done
    or ax, ax
    jz .done
    mov bx, ax
    mov byte [url_scratch+bx], 0
    mov si, url_scratch
    mov di, weber_url
.copy:
    lodsb
    cmp al, 13
    je .end
    cmp al, 10
    je .end
    mov [di], al
    inc di
    or al, al
    jnz .copy
    ret
.end:
    mov byte [di], 0
.done:
    ret

web_load_number:
    mov dx, number_file
    mov ax, 3d00h
    int 21h
    jc .done
    mov bx, ax
    mov dx, url_scratch
    mov cx, 31
    mov ah, 3fh
    int 21h
    pushf
    push ax
    mov ah, 3eh
    int 21h
    pop cx
    popf
    jc .done
    cmp cx, 31
    ja .done
    jcxz .done
    mov si, url_scratch
    cmp byte [si], '0'
    jb .done
    cmp byte [si], '9'
    ja .done
    mov di, weber_number
.digits:
    lodsb
    cmp al, '0'
    jb .end
    cmp al, '9'
    ja .end
    stosb
    loop .digits
.end:
    mov byte [di], 0
.done:
    ret

web_save_url:
    mov dx, url_file
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc .done
    mov bx, ax
    mov si, weber_url
    xor cx, cx
.length:
    cmp byte [si], 0
    je .write
    inc si
    inc cx
    jmp .length
.write:
    mov dx, weber_url
    mov ah, 40h
    int 21h
    jc .close
    cmp ax, cx
    je .close
    stc
.close:
    pushf
    mov ah, 3eh
    int 21h
    popf
.done:
    ret

web_disk_error:
    mov al, 3
    iret

; PCE replaces this EXE. A one-shot marker makes Done visit the edited address
; after NAV starts us again; delete it BEFORE dialing so failure cannot loop.
web_url_mark_edit:
    mov dx, url_auto_file
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc .done
    mov bx, ax
    mov dx, url_auto_magic
    mov cx, 8
    call wf_write_exact
    pushf
    mov ah, 3eh
    int 21h
    popf
.done:
    ret

web_url_autoload:
    push ds
    pop es
    mov dx, url_auto_file
    mov ax, 3d00h
    int 21h
    jc .done
    mov bx, ax
    mov dx, url_scratch
    mov cx, 8
    call wf_read_exact
    pushf
    mov ah, 3eh
    int 21h
    mov dx, url_auto_file
    mov ah, 41h
    int 21h
    popf
    jc .done
    mov si, url_scratch
    mov di, url_auto_magic
    mov cx, 8
    repe cmpsb
    jne .done
    cmp word [menu_open], 2
    je .done
    call web_browse
.done:
    ret

web_load_mode:
    mov dx, mode_file
    mov ax, 3d00h
    int 21h
    jc .done
    mov bx, ax
    mov dx, url_scratch
    mov cx, 1
    mov ah, 3fh
    int 21h
    pushf
    push ax
    mov ah, 3eh
    int 21h
    pop ax
    popf
    jc .done
    cmp ax, 1
    jne .done
    mov al, [url_scratch]
    sub al, '0'
    cmp al, 2
    ja .done
    mov [connection_mode], al
.done:
    ret

web_initial_mode:
    cmp byte [connection_mode], 2
    je .done
    cmp byte [connection_mode], 0
    jne .wired
    mov word [initial_mode], 'AM'
    mov word [initial_mode+2], 'PS'
    ret
.wired:
    mov word [initial_mode], 'RJ'
    mov word [initial_mode+2], '11'
.done:
    ret

web_save_mode:
    mov dx, mode_file
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc .done
    mov bx, ax
    mov al, [connection_mode]
    add al, '0'
    mov [url_scratch], al
    mov dx, url_scratch
    mov cx, 1
    mov ah, 40h
    int 21h
    mov ah, 3eh
    int 21h
.done:
    ret

web_copy_url:
    mov cx, 240
.copy:
    lodsb
    mov [di], al
    inc di
    or al, al
    jz .done
    loop .copy
    mov byte [di], 0
.done:
    ret

; Select the next numbered link, resolving against the fetched page URL.
web_select_link:
    mov al, [selected_link]
    cmp al, [link_count]
    jb .selected
    xor al, al
.selected:
    mov [selected_link], al
    inc byte [selected_link]
    mov ah, al
    xor al, al
    add ax, link_urls
    mov si, ax
    mov bx, fetched_url
    mov di, weber_url
    call web_resolve_link
    ret

%include "weber_html.inc"
%include "weber_links.inc"
%include "weber_forms.inc"
%include "weber_form_editor.inc"
%include "weber_serial.inc"
%include "weber_http.inc"
%include "weber_rf.inc"

; Passive test marker: tooling only reads these values, never forces success.
weber_marker db 'SIMONWEBER01',0
weber_stage dw 0
weber_error dw 0
weber_segment dw 0
weber_test_metadata dw document_text, document_length, html_buffer, html_length, active_mode
                    dw full_screen, zoom_index, text_columns, page_lines
                    dw menu_open, progress_percent
                    dw web_objects
                    dw web_hit_kind, web_hit_index, web_hit_count
connection_mode db 2             ; 0 force AMPS, 1 force RJ11, 2 native ID auto
active_mode db 0
full_screen dw 0
zoom_index dw 0
menu_open dw 0
progress_percent dw 0
progress_tick dw 0
web_form_response db 0
page_index dw 0
; 1024 positions cover the worst 8191-byte document even at the smallest
; supported 8-line viewport (including documents consisting of blank lines).
page_history times 1024 dw 0
selected_link db 0
weber_number db '5551003',0
    times 24 db 0
weber_url db 'http://simon.local/',0
    times 256-($-weber_url) db 0
fetched_url times 256 db 0
url_scratch times 256 db 0
weber_page times 2048 db 0
welcome_html db '<h1>SimonWeber</h1><p><a href="http://simon.local/directory">Simon Web Directory</a></p>'
           db '<p>MENU opens the address editor and connection settings.</p>'
           db '<p>Refresh dials and loads the selected address.</p><p>Line selection: '
initial_mode db 'Auto.</p><p>Full toggles full screen. Large Text toggles size.</p>',0
weber_status_text times 64 db 0
url_file db 'D:\WEBURL.TXT',0
url_auto_file db 'D:\WEBAUTO.FLG',0
url_auto_magic db 'WEBGO001'
number_file db 'D:\WEBNUM.TXT',0
mode_file db 'D:\WEBMODE.TXT',0
help_stem db 'd:webhe',0
amps_help_stem db 'd:webam',0
auto_help_stem db 'd:webat',0
wired_help_stem db 'd:webwi',0
storage_help_stem db 'd:webdi',0
reset_command db 'ATZ',13,0
setup_command db 'ATE0V1',13,0
cellular_dial db 'ATD',13,0
wired_dial db 'ATDT',0
command_cr db 13,0
http_prefix db 'http://',0
https_prefix db 'https://',0
connecting_text db 'Connecting...',10,10
                db 'Dialling the web gateway.',10
                db 'Line: '
connecting_line db 'AMPS',10
                db '2400 bps: please wait.',10,10
                db 'The call closes after',10,'the page is received.',0
failed_text db 'Could not load page.',10,'Error '
error_digits db '00',10,10
            db 'Check service, gateway',10,'and the selected line.',10
            db 'Edit WEBNUM.TXT on card',10,'for your dial-in number.',0

%include "weber_ui.inc"
