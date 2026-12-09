; boot_splash.inc
;
; Part of Penetrizzel
; Copyright (c) 2026 ArChanum
;
; Penetrizzel - Static Mode-X boot splash
;
; Requirements:
;   - 16-bit real mode
;   - VGA Mode-X 320x240 already initialized
;   - DS = 0
;
; Uses:
;   A000:0000 Mode-X framebuffer
;   Four VGA memory planes
;   Custom 8x8 bitmap font
;
; No BIOS font dependency.
; No animation.
; No external dependencies.
;
; Palette:
;   4  = red background
;   12 = dark red
;   14 = warm accent
;   15 = white
;
; IMPORTANT:
;   The segmented loading bar is decorative.
;   It does not represent actual disk-loading progress.

BITS 16

; ============================================================
; INITIALIZATION
; ============================================================

boot_splash_init:

pushf
pusha
push ds
push es

cld

xor ax, ax
mov ds, ax

; --------------------------------------------------------
; Configure palette.
; VGA DAC values are 0..63.
; --------------------------------------------------------

; Background red: palette index 4.

mov dx, 03C8h
mov al, 4
out dx, al

mov dx, 03C9h
mov al, 63
out dx, al
xor al, al
out dx, al
out dx, al

; Dark red: palette index 12.

mov dx, 03C8h
mov al, 12
out dx, al

mov dx, 03C9h
mov al, 30
out dx, al
xor al, al
out dx, al
out dx, al

; Warm accent: palette index 14.

mov dx, 03C8h
mov al, 14
out dx, al

mov dx, 03C9h
mov al, 63
out dx, al
mov al, 24
out dx, al
xor al, al
out dx, al

; White: palette index 15.

mov dx, 03C8h
mov al, 15
out dx, al

mov dx, 03C9h
mov al, 63
out dx, al
out dx, al
out dx, al

; --------------------------------------------------------
; Clear the entire Mode-X framebuffer to red.
;
; 320 / 4 = 80 bytes per scanline per plane.
; 80 * 240 = 19200 bytes per plane.
;
; Map mask = 0Fh enables all four planes.
; --------------------------------------------------------

mov dx, 03C4h
mov ax, 0F02h
out dx, ax

mov ax, 0A000h
mov es, ax

xor di, di
mov al, 4
mov cx, 19200
rep stosb

; ========================================================
; OUTER FRAME
; ========================================================
;
; A thin dark-red frame around the screen.
; Coordinates are inclusive of the starting pixel;
; width/height specify the number of pixels drawn.
; ========================================================

; Top edge.

mov cx, 12
mov dx, 12
mov bx, 296
mov al, 12
call splash_hline

; Bottom edge.

mov cx, 12
mov dx, 227
mov bx, 296
mov al, 12
call splash_hline

; Left edge.

mov cx, 12
mov dx, 12
mov bx, 216
mov al, 12
call splash_vline

; Right edge.

mov cx, 307
mov dx, 12
mov bx, 216
mov al, 12
call splash_vline

; ========================================================
; INNER PANEL
; ========================================================

mov cx, 32
mov dx, 56
mov bx, 256
mov al, 12
call splash_hline

mov cx, 32
mov dx, 171
mov bx, 256
mov al, 12
call splash_hline

mov cx, 32
mov dx, 56
mov bx, 116
mov al, 12
call splash_vline

mov cx, 287
mov dx, 56
mov bx, 116
mov al, 12
call splash_vline

; Warm accent line above the title.

mov cx, 96
mov dx, 68
mov bx, 128
mov al, 14
call splash_hline

; ========================================================
; TITLE
; ========================================================

mov si, splash_title
mov word [splash_x], 116
mov word [splash_y], 82
mov byte [splash_color], 15
call splash_draw_string

; Small warm accent beneath the title.

mov cx, 136
mov dx, 96
mov bx, 48
mov al, 14
call splash_hline

; ========================================================
; SUBTITLE
; ========================================================

mov si, splash_subtitle
mov word [splash_x], 116
mov word [splash_y], 104
mov byte [splash_color], 15
call splash_draw_string

; ========================================================
; LOADING STATUS
; ========================================================

mov si, splash_loading
mov word [splash_x], 124
mov word [splash_y], 124
mov byte [splash_color], 15
call splash_draw_string

; ========================================================
; SEGMENTED LOADING INDICATOR
; ========================================================
;
; Outer dark-red border, warm end caps and six illuminated
; white segments.
;
; This is a static visual indicator, not a percentage.
; ========================================================

; Top border.

mov cx, 60
mov dx, 146
mov bx, 200
mov al, 12
call splash_hline

; Bottom border.

mov cx, 60
mov dx, 159
mov bx, 200
mov al, 12
call splash_hline

; Left border.

mov cx, 60
mov dx, 146
mov bx, 14
mov al, 12
call splash_vline

; Right border.

mov cx, 259
mov dx, 146
mov bx, 14
mov al, 12
call splash_vline

; Warm end caps.

mov cx, 62
mov dx, 149
mov bx, 2
mov al, 14
call splash_vline

mov cx, 257
mov dx, 149
mov bx, 2
mov al, 14
call splash_vline

; --------------------------------------------------------
; Draw six white segments.
;
; Each segment is 24 pixels wide, with 5-pixel gaps.
; Segment starts: 68, 97, 126, 155, 184, 213.
; Each segment is 3 pixels tall.
; --------------------------------------------------------

mov byte [splash_segment_count], 6
mov word [splash_segment_x], 68

.segment_loop:

; Draw three horizontal rows for each segment.

mov cx, [splash_segment_x]
mov dx, 150
mov bx, 24
mov al, 15
call splash_hline

mov cx, [splash_segment_x]
mov dx, 151
mov bx, 24
mov al, 15
call splash_hline

mov cx, [splash_segment_x]
mov dx, 152
mov bx, 24
mov al, 15
call splash_hline

add word [splash_segment_x], 29

dec byte [splash_segment_count]
jnz .segment_loop

; ========================================================
; PIXEL-ART CORNER DECORATIONS
; ========================================================
;
; Small geometric clusters give the screen a more
; deliberate retro-computer appearance.
; ========================================================

; Upper-left cluster.

mov cx, 24
mov dx, 28
mov al, 14
call splash_pixel

mov cx, 28
mov dx, 28
mov al, 14
call splash_pixel

mov cx, 24
mov dx, 32
mov al, 15
call splash_pixel

mov cx, 28
mov dx, 32
mov al, 15
call splash_pixel

mov cx, 32
mov dx, 32
mov al, 14
call splash_pixel

; Upper-right cluster.

mov cx, 288
mov dx, 28
mov al, 14
call splash_pixel

mov cx, 292
mov dx, 28
mov al, 15
call splash_pixel

mov cx, 296
mov dx, 28
mov al, 14
call splash_pixel

mov cx, 292
mov dx, 32
mov al, 14
call splash_pixel

; Lower-left cluster.

mov cx, 24
mov dx, 204
mov al, 14
call splash_pixel

mov cx, 28
mov dx, 204
mov al, 15
call splash_pixel

mov cx, 32
mov dx, 204
mov al, 14
call splash_pixel

mov cx, 28
mov dx, 208
mov al, 14
call splash_pixel

; Lower-right cluster.

mov cx, 288
mov dx, 204
mov al, 14
call splash_pixel

mov cx, 292
mov dx, 204
mov al, 15
call splash_pixel

mov cx, 296
mov dx, 204
mov al, 14
call splash_pixel

mov cx, 292
mov dx, 208
mov al, 14
call splash_pixel

; ========================================================
; FOOTER ACCENT
; ========================================================

mov cx, 88
mov dx, 185
mov bx, 144
mov al, 12
call splash_hline

; Small warm center marker.

mov cx, 158
mov dx, 184
mov bx, 4
mov al, 14
call splash_hline

; --------------------------------------------------------
; Restore all four writable VGA planes.
; --------------------------------------------------------

mov dx, 03C4h
mov ax, 0F02h
out dx, ax

pop es
pop ds
popa
popf

ret


; ============================================================
; HORIZONTAL LINE
;
; Input:
;   CX = starting X
;   DX = Y
;   BX = width in pixels
;   AL = palette index
;
; Preserves all registers.
; ============================================================

splash_hline:

push ax
push bx
push cx
push dx

mov [splash_line_color], al

.hloop:

test bx, bx
jz .hdone

mov al, [splash_line_color]
call splash_pixel

inc cx
dec bx
jmp .hloop

.hdone:

pop dx
pop cx
pop bx
pop ax

ret


; ============================================================
; VERTICAL LINE
;
; Input:
;   CX = X
;   DX = starting Y
;   BX = height in pixels
;   AL = palette index
;
; Preserves all registers.
; ============================================================

splash_vline:

push ax
push bx
push cx
push dx

mov [splash_line_color], al

.vloop:

test bx, bx
jz .vdone

mov al, [splash_line_color]
call splash_pixel

inc dx
dec bx
jmp .vloop

.vdone:

pop dx
pop cx
pop bx
pop ax

ret


; ============================================================
; DRAW A ZERO-TERMINATED STRING
;
; Input:
;   DS:SI = string
;   splash_x
;   splash_y
;   splash_color
;
; Uses custom 8x8 glyphs.
; ============================================================

splash_draw_string:

push ax
push bx
push cx
push dx
push si
push di
push es

.next_char:

lodsb
test al, al
jz .done

call splash_get_glyph

mov di, splash_glyph
mov byte [splash_row], 0

.next_row:

mov al, [di]
mov [splash_bits], al
inc di

mov byte [splash_col], 0

.next_pixel:

shl byte [splash_bits], 1
jnc .skip_pixel

xor cx, cx
mov cl, [splash_col]
add cx, [splash_x]

xor dx, dx
mov dl, [splash_row]
add dx, [splash_y]

mov al, [splash_color]
call splash_pixel

.skip_pixel:

inc byte [splash_col]
cmp byte [splash_col], 8
jb .next_pixel

inc byte [splash_row]
cmp byte [splash_row], 8
jb .next_row

add word [splash_x], 8
jmp .next_char

.done:

pop es
pop di
pop si
pop dx
pop cx
pop bx
pop ax

ret


; ============================================================
; GET GLYPH
;
; Input:
;   AL = ASCII character
;
; Copies an 8-byte glyph into splash_glyph.
; Supports A-Z, a-z, period, and space.
; Unknown characters use the fallback glyph.
; ============================================================

splash_get_glyph:

push ax
push bx
push cx
push dx
push si
push di
push es

xor ah, ah

mov si, splash_font_data

cmp al, 'A'
jb .check_lower
cmp al, 'Z'
ja .check_lower

sub al, 'A'
jmp .lookup

.check_lower:

cmp al, 'a'
jb .check_dot
cmp al, 'z'
ja .check_dot

sub al, 'a'
jmp .lookup

.check_dot:

cmp al, '.'
jne .check_space

mov si, splash_glyph_dot
jmp .copy

.check_space:

cmp al, ' '
jne .unknown

mov si, splash_glyph_space
jmp .copy

.unknown:

mov si, splash_glyph_unknown
jmp .copy

.lookup:

xor ah, ah
mov bx, ax
shl bx, 3
add si, bx

.copy:

push ds
pop es

mov di, splash_glyph
mov cx, 8
cld
rep movsb

pop es
pop di
pop si
pop dx
pop cx
pop bx
pop ax

ret


; ============================================================
; PLOT ONE PIXEL IN MODE-X
;
; Input:
;   CX = X coordinate
;   DX = Y coordinate
;   AL = palette index
;
; Preserves all general registers and ES.
;
; Assumes coordinates are within 320x240.
; ============================================================

splash_pixel:

push ax
push bx
push cx
push dx
push di
push es

mov [splash_pixel_color], al

; DI = Y * 80 + X / 4.

mov di, dx
shl di, 4

mov bx, dx
shl bx, 6

add di, bx

mov bx, cx
shr bx, 2
add di, bx

; Plane = X & 3.

mov bx, cx
and bx, 3

mov cl, bl
mov al, 1
shl al, cl

; Select the destination plane.

mov dx, 03C4h
mov ah, al
mov al, 02h
out dx, ax

; Write pixel.

mov ax, 0A000h
mov es, ax

mov al, [splash_pixel_color]
mov [es:di], al

; Restore write access to all planes.

mov dx, 03C4h
mov ax, 0F02h
out dx, ax

pop es
pop di
pop dx
pop cx
pop bx
pop ax

ret


; ============================================================
; SPLASH DATA
; ============================================================

splash_title:
db "PENETRIZZEL", 0

splash_subtitle:
db "SYSTEM BOOT", 0

splash_loading:
db "LOADING...", 0


; ============================================================
; CUSTOM 8x8 FONT
;
; Letters A-Z in alphabetical order.
; Each glyph is 8 bytes.
; ============================================================

splash_font_data:

db 038h,044h,044h,07Ch,044h,044h,044h,000h ; A
db 078h,044h,044h,078h,044h,044h,078h,000h ; B
db 038h,044h,040h,040h,040h,044h,038h,000h ; C
db 078h,044h,044h,044h,044h,044h,078h,000h ; D
db 07Ch,040h,040h,078h,040h,040h,07Ch,000h ; E
db 07Ch,040h,040h,078h,040h,040h,040h,000h ; F
db 038h,044h,040h,04Ch,044h,044h,038h,000h ; G
db 044h,044h,044h,07Ch,044h,044h,044h,000h ; H
db 038h,010h,010h,010h,010h,010h,038h,000h ; I
db 01Ch,008h,008h,008h,008h,048h,030h,000h ; J
db 044h,048h,050h,060h,050h,048h,044h,000h ; K
db 040h,040h,040h,040h,040h,040h,07Ch,000h ; L
db 044h,06Ch,054h,054h,044h,044h,044h,000h ; M
db 044h,064h,054h,04Ch,044h,044h,044h,000h ; N
db 038h,044h,044h,044h,044h,044h,038h,000h ; O
db 078h,044h,044h,078h,040h,040h,040h,000h ; P
db 038h,044h,044h,044h,054h,048h,034h,000h ; Q
db 078h,044h,044h,078h,050h,048h,044h,000h ; R
db 038h,044h,040h,038h,004h,044h,038h,000h ; S
db 07Ch,010h,010h,010h,010h,010h,010h,000h ; T
db 044h,044h,044h,044h,044h,044h,038h,000h ; U
db 044h,044h,044h,044h,044h,028h,010h,000h ; V
db 044h,044h,044h,054h,054h,06Ch,044h,000h ; W
db 044h,044h,028h,010h,028h,044h,044h,000h ; X
db 044h,044h,028h,010h,010h,010h,010h,000h ; Y
db 07Ch,004h,008h,010h,020h,040h,07Ch,000h ; Z


; ============================================================
; SPECIAL GLYPHS
; ============================================================

splash_glyph_dot:
db 000h,000h,000h,000h,000h,018h,018h,000h

splash_glyph_space:
db 000h,000h,000h,000h,000h,000h,000h,000h

splash_glyph_unknown:
db 07Ch,044h,054h,054h,054h,044h,07Ch,000h


; ============================================================
; WORKING STORAGE
; ============================================================

splash_glyph:
times 8 db 0

splash_x:
dw 0

splash_y:
dw 0

splash_color:
db 0

splash_pixel_color:
db 0

splash_line_color:
db 0

splash_bits:
db 0

splash_row:
db 0

splash_col:
db 0

splash_segment_x:
dw 0

splash_segment_count:
db 0

; END boot_splash.inc
