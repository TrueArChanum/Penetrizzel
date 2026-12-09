;VGA_Mode_X.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; WARNING BITS 16 is important here!
; ============================================================
; VGA MODE X 320x240
;
; DEBUG VERSION
;
; DS = 0
; Real mode
;
; Markers:
;
;   A = entered routine
;   B = sequencer programmed
;   C = CRTC programmed
;   D = graphics controller programmed
;   E = attribute controller programmed
;   F = sequencer released
;   G = returned normally
;
; Clobbers:
;    AX
;    DX
;
; Preserves:
;    BX
;    CX
;    SI
;    DI
;    BP
;    DS
;    ES
;    FLAGS
; ============================================================

vga_mode_x_320x240:

    ; Preserve everything we promise to preserve.
    pushf
    push bx
    push cx
    push si
    push di
    push bp
    push ds
    push es
    ; AX and DX are allowed to be clobbered

    ;cld ;?

    ; --------------------------------------------------------
    ; MISC OUTPUT
    ; --------------------------------------------------------

    mov dx,03C2h
    mov al,0E3h
    out dx,al


    ; --------------------------------------------------------
    ; SEQUENCER RESET
    ; --------------------------------------------------------

    mov dx,03C4h
    mov ax,0100h                    ; SR00 = 01h
    out dx,ax

    mov ax,2101h                    ; SR01 = 21h
    out dx,ax

    mov ax,0F02h                    ; SR02 = 0Fh
    out dx,ax

    mov ax,0003h                    ; SR03 = 00h
    out dx,ax

    mov ax,0604h                    ; SR04 = 06h
    out dx,ax


    ; --------------------------------------------------------
    ; CRTC UNLOCK
    ; --------------------------------------------------------

    mov dx,03D4h
    mov al,11h
    out dx,al

    inc dx                           ; 03D5h
    in  al,dx
    and al,7Fh
    out dx,al


    ; --------------------------------------------------------
    ; CRTC TABLE
    ;
    ; CX = 24 registers
    ; SI = table
    ; --------------------------------------------------------

    mov dx,03D4h
    mov si,vga_crtc_320x240
    xor cx,cx

.crtc_loop:

    mov al,cl
    out dx,al

    inc dx                           ; 03D5h
    mov al,[si]
    out dx,al

    dec dx                           ; 03D4h

    inc si
    inc cx

    cmp cx,18h
    jb .crtc_loop


    ; --------------------------------------------------------
    ; GRAPHICS CONTROLLER
    ; --------------------------------------------------------

    mov dx,03CEh
    mov si,vga_gfx_320x240
    xor cx,cx

.gfx_loop:

    mov al,cl
    out dx,al

    inc dx                           ; 03CFh
    mov al,[si]
    out dx,al

    dec dx                           ; 03CEh

    inc si
    inc cx

    cmp cx,09h
    jb .gfx_loop

    ; --------------------------------------------------------
    ; ATTRIBUTE CONTROLLER
    ; --------------------------------------------------------

    mov si,vga_attr_320x240
    xor cx,cx

.attr_loop:

    ; Reset AC flip-flop.
    mov dx,03DAh
    in  al,dx

    ; AC index + video enable.
    mov dx,03C0h
    mov al,cl
    or  al,20h
    out dx,al

    ; AC data.
    mov al,[si]
    out dx,al

    inc si
    inc cx

    cmp cx,15h
    jb .attr_loop


    ; --------------------------------------------------------
    ; RELEASE SEQUENCER
    ; --------------------------------------------------------

    mov dx,03C4h

    mov ax,0300h                    ; SR00 = 03h
    out dx,ax


    ; --------------------------------------------------------
    ; SR01 = normal clocking / display enabled
    ; --------------------------------------------------------

    mov ax,0101h                    ; SR01 = 01h
    out dx,ax

    ; --------------------------------------------------------
    ; restore preserved registers
    ; --------------------------------------------------------

    pop es
    pop ds
    pop bp
    pop di
    pop si
    pop cx
    pop bx
    popf

    ret


; ============================================================
; 320x240 CRTC
; ============================================================

vga_crtc_320x240:

    db 05Fh       ; 00 Horizontal Total
    db 04Fh       ; 01 Horizontal Display Enable End
    db 050h       ; 02 Start Horizontal Blanking
    db 082h       ; 03 End Horizontal Blanking
    db 054h       ; 04 Start Horizontal Retrace
    db 080h       ; 05 End Horizontal Retrace

    db 00Dh       ; 06 Vertical Total
    db 03Eh       ; 07 Overflow

    db 000h       ; 08 Preset Row Scan
    db 041h       ; 09 Maximum Scan Line

    db 000h       ; 0A Cursor Start
    db 000h       ; 0B Cursor End

    db 000h       ; 0C Start Address High
    db 000h       ; 0D Start Address Low

    db 000h       ; 0E Cursor Location High
    db 000h       ; 0F Cursor Location Low

    db 0EAh       ; 10 Vertical Retrace Start
    db 0ACh       ; 11 Vertical Retrace End

    db 0DFh       ; 12 Vertical Display Enable End
    db 028h       ; 13 Offset

    db 000h       ; 14 Underline Location
    db 0E7h       ; 15 Start Vertical Blank
    db 006h       ; 16 End Vertical Blank

    db 0E3h       ; 17 Mode Control


; ============================================================
; GRAPHICS CONTROLLER
; ============================================================

vga_gfx_320x240:

    db 000h       ; 00 Set/Reset
    db 000h       ; 01 Enable Set/Reset
    db 000h       ; 02 Color Compare
    db 000h       ; 03 Data Rotate
    db 000h       ; 04 Read Map Select
    db 040h       ; 05 Graphics Mode
    db 005h       ; 06 Miscellaneous
    db 00Fh       ; 07 Color Don't Care
    db 0FFh       ; 08 Bit Mask


; ============================================================
; ATTRIBUTE CONTROLLER
; ============================================================

vga_attr_320x240:

    db 000h
    db 001h
    db 002h
    db 003h
    db 004h
    db 005h
    db 006h
    db 007h
    db 008h
    db 009h
    db 00Ah
    db 00Bh
    db 00Ch
    db 00Dh
    db 00Eh
    db 00Fh

    db 041h       ; 10 Attribute Mode Control
    db 000h       ; 11 Overscan
    db 00Fh       ; 12 Color Plane Enable
    db 000h       ; 13 Horizontal Pixel Panning
    db 000h       ; 14 Color Select

; END
