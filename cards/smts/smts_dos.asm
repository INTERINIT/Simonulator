; SMTS DOS launcher.
;
; Navigator service 22h only switches to .EXE applications.  This tiny native
; DOS client is therefore the target of Exit NAV; once Navigator has yielded
; to it, it replaces itself with ROM-DOS COMMAND.COM /P.

bits 16
cpu 8086
org 0

start:
    mov [cs:psp_segment], ds
    push cs
    pop ds

    ; Navigator uses the LCD in 640x200 APA mode.  Select the Simon BIOS'
    ; native 80x25 ROM-DOS console before COMMAND.COM starts; MAME renders
    ; this genuine CGA text buffer with the font stored in Simon's own BIOS.
    mov ax, 0003h
    int 10h

    ; Navigator leaves the Simon BIOS' display-redirection flag set.  With no
    ; Navigator window active, INT 10h/AH=0Eh intentionally discards output
    ; while EF00:0FD7 remains 1.  Detach that redirect so ROM-DOS characters
    ; reach the freshly selected hardware text buffer.
    push ds
    mov ax, 0ef00h
    mov ds, ax
    mov byte [0fd7h], 0
    pop ds

    mov [exec_block + 4], ds
    mov ax, [psp_segment]
    mov [exec_block + 8], ax
    mov [exec_block + 12], ax

    mov dx, command_path
    mov bx, exec_block
    mov ax, 4b00h
    int 21h

    ; Return to Navigator if COMMAND.COM cannot be started.
    mov ax, 4c01h
    int 21h

psp_segment dw 0
command_path db 'A:\COMMAND.COM',0
command_tail db 3,' /P',0dh

align 2
exec_block:
    dw 0
    dw command_tail, 0
    dw 005ch, 0
    dw 006ch, 0
