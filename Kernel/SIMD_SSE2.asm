
; SIMD_SSE2.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; TODO needs an update

BITS 32

SECTION .text

global simd_sse2_memcpy
global simd_sse2_memset8
global simd_sse2_blit8
global simd_sse2_blit8_key
; TODO simd_blit_sprite8() SEGA MEGA DRIVE style

; ------------------------------------------------------------
; void simd_sse2_memcpy(void *dst, const void *src, size_t bytes)
;
; cdecl
;
; [esp+4]  = dst
; [esp+8]  = src
; [esp+12] = bytes
; ------------------------------------------------------------

simd_sse2_memcpy:

    push esi
    push edi

    mov edi, [esp+12]
    mov esi, [esp+16]
    mov ecx, [esp+20]

    mov edx, ecx
    shr edx, 4

    and ecx, 15

.copy16:

    test edx, edx
    jz .tail

    movdqu xmm0, [esi]
    movdqu [edi], xmm0

    add esi, 16
    add edi, 16

    dec edx
    jnz .copy16

.tail:

    test ecx, ecx
    jz .done

    rep movsb

.done:

    pop edi
    pop esi

    ret

; ------------------------------------------------------------
; void simd_sse2_blit8(...)
;
; Currently identical to memcpy.
; ------------------------------------------------------------

simd_sse2_blit8:

    jmp simd_sse2_memcpy

; ------------------------------------------------------------
; Transparent indexed blit
; ------------------------------------------------------------

simd_sse2_blit8_key:

    push esi
    push edi
    push ebx


    mov edi,[esp+16]
    mov esi,[esp+20]
    movzx ebx,byte [esp+24]
    mov ecx,[esp+28]


    ; transparent byte -> xmm4

    movd xmm4,ebx
    pshufd xmm4,xmm4,0


.loop16:

    cmp ecx,16
    jb .tail


    ; source

    movdqu xmm0,[esi]


    ; compare

    movdqu xmm1,xmm0
    pcmpeqb xmm1,xmm4


    ; destination

    movdqu xmm2,[edi]


    ; transparent bytes:
    ; mask = FF
    ; visible bytes:
    ; mask = 00


    ; destination where transparent

    movdqu xmm3,xmm1
    pand xmm3,xmm2


    ; source where visible

    pandn xmm1,xmm0


    ; combine

    por xmm1,xmm3


    movdqu [edi],xmm1


    add esi,16
    add edi,16
    sub ecx,16

    jmp .loop16



.tail:

    test ecx,ecx
    jz .done


.scalar_tail:

    mov al,[esi]

    cmp al,bl
    je .skip


    mov [edi],al


.skip:

    inc esi
    inc edi

    dec ecx
    jnz .scalar_tail



.done:

    pop ebx
    pop edi
    pop esi

    ret

; ------------------------------------------------------------
; void simd_sse2_memset8(uint8_t *dst,
;                        uint8_t value,
;                        size_t count)
;
; [esp+4]  = dst
; [esp+8]  = value
; [esp+12] = count
; ------------------------------------------------------------

simd_sse2_memset8:

    push edi
    push ebx

    mov edi, [esp+12]

    ; Preserve the original byte for the scalar tail.
    movzx ebx, byte [esp+16]

    mov ecx, [esp+20]

    ; Expand byte -> 0xVVVVVVVV
    mov eax, ebx
    imul eax, 0x01010101

    movd xmm0, eax
    pshufd xmm0, xmm0, 0

.fill16:

    cmp ecx, 16
    jb .fill_tail

    movdqu [edi], xmm0

    add edi, 16
    sub ecx, 16

    jmp .fill16

.fill_tail:

    mov al, bl
    rep stosb

    pop ebx
    pop edi
    ret


;BEGIN MODE-X=================================================
; SSE2 Mode-X presenter
;
; void simd_sse2_modex_present(
;     const uint8_t *src,
;     uint32_t vram_offset);
;
; CDECL:
;
;   [esp+4] = src
;   [esp+8] = vram_offset
;
; Input:
;
;   Linear 320x240x8 framebuffer
;
; Output:
;
;   VGA Mode-X page at A0000 + vram_offset
;
; Strategy:
;
;   1. Read each 16-pixel source block ONCE.
;   2. Extract:
;
;        P0 = p0  p4  p8  p12
;        P1 = p1  p5  p9  p13
;        P2 = p2  p6  p10 p14
;        P3 = p3  p7  p11 p15
;
;   3. Store those 4-byte chunks into a complete
;      planar RAM framebuffer.
;
;   4. Select each VGA plane ONCE.
;
;   5. Copy the complete 19200-byte plane to VGA.
;
; This deliberately keeps the first optimization simple:
;
;       linear framebuffer
;              |
;              | one source load
;              v
;       planar staging buffer
;          /    |    |    \
;         P0   P1   P2    P3
;          \    |    |    /
;              VGA
;
; The staging buffer is 76800 bytes.
;
; SSE2 only.
;
; Preserves:
;   EBX
;   ESI
;   EDI
;   EBP
;
; Clobbers:
;   EAX
;   ECX
;   EDX
;   XMM0-XMM3
;
; ============================================================

BITS 32

global simd_sse2_modex_present

global simd_vga_modex_enable_all_planes

simd_vga_modex_enable_all_planes:

    mov dx, 03C4h
    mov ax, 0F02h
    out dx, ax

    ret

; ------------------------------------------------------------
; Complete planar framebuffer.
;
; 4 planes × 19200 bytes = 76800 bytes.
;
; Layout:
;
;   +00000  Plane 0
;   +19200  Plane 1
;   +38400  Plane 2
;   +57600  Plane 3
;
; All offsets are multiples of 16, and the buffer itself is
; 16-byte aligned, so MOVDQA is safe for staging-buffer access.
; ------------------------------------------------------------

SECTION .bss

align 16

global modex_planar_buffer  ;  Planar pixel buffer, used by presenter
modex_planar_buffer:
    resb 76800              ; = MODEX_BUFFER_SIZE in SIMD.h


SECTION .text

simd_sse2_modex_present:

    ; --------------------------------------------------------
    ; Save C ABI preserved registers.
    ; --------------------------------------------------------

    push ebx
    push esi
    push edi
    push ebp

    ; --------------------------------------------------------
    ; Save arguments.
    ;
    ; After four pushes:
    ;
    ;   [esp+20] = src
    ;   [esp+24] = vram_offset
    ; --------------------------------------------------------

    mov esi, [esp + 20]        ; source framebuffer
    mov ebp, [esp + 24]        ; VGA page offset

    ; --------------------------------------------------------
    ; Source:
    ;
    ;   ESI = beginning of linear framebuffer
    ;
    ; Destination staging:
    ;
    ;   EDI = plane 0
    ;   EBX = plane 1
    ;   EDX = plane 2
    ;
    ; Plane 3 address is calculated from plane 0 position.
    ; --------------------------------------------------------

    mov edi, modex_planar_buffer
    lea ebx, [modex_planar_buffer + 19200]
    lea edx, [modex_planar_buffer + 38400]

    ; --------------------------------------------------------
    ; EBP currently contains vram_offset.
    ;
    ; We need EBP later, so don't use it as a loop counter.
    ;
    ; Use ECX for rows.
    ; --------------------------------------------------------

    mov ecx, 240


; ============================================================
; ROW LOOP
; ============================================================

.row_loop:

    ; --------------------------------------------------------
    ; At the beginning of each row:
    ;
    ; ESI = linear source row
    ;
    ; EDI = plane 0 row
    ; EBX = plane 1 row
    ; EDX = plane 2 row
    ;
    ; Plane 3 is:
    ;
    ;   plane0 + 57600
    ;
    ; plus row offset.
    ;
    ; We calculate it here.
    ; --------------------------------------------------------

    mov eax, edi
    add eax, 57600             ; EAX = plane 3 row

    ; --------------------------------------------------------
    ; 320 pixels / 16 = 20 SIMD blocks.
    ;
    ; ESI advances by 16.
    ; Each plane destination advances by 4.
    ; --------------------------------------------------------

    push ecx                   ; preserve row count

    mov ecx, 20


; ============================================================
; 16-PIXEL BLOCK
;
; Source:
;
;   p0 p1 p2 p3 p4 p5 p6 p7
;   p8 p9 p10 p11 p12 p13 p14 p15
;
; ============================================================

.chunk_loop:

    ; --------------------------------------------------------
    ; ONE source load.
    ;
    ; This is the major difference from the old routine.
    ;
    ; Old:
    ;
    ;   plane 0 -> load
    ;   plane 1 -> load
    ;   plane 2 -> load
    ;   plane 3 -> load
    ;
    ; New:
    ;
    ;   one load
    ;   three register copies
    ; --------------------------------------------------------

    movdqu xmm0, [esi]

    movdqa xmm1, xmm0
    movdqa xmm2, xmm0
    movdqa xmm3, xmm0


    ; ========================================================
    ; PLANE 0
    ;
    ; Want:
    ;
    ;   p0 p4 p8 p12
    ;
    ; Low byte of each dword.
    ; ========================================================

    pand xmm0, [.mask_ff]

    packssdw xmm0, xmm0
    packuswb xmm0, xmm0

    movd [edi], xmm0


    ; ========================================================
    ; PLANE 1
    ;
    ; Want:
    ;
    ;   p1 p5 p9 p13
    ; ========================================================

    psrld xmm1, 8

    pand xmm1, [.mask_ff]

    packssdw xmm1, xmm1
    packuswb xmm1, xmm1

    movd [ebx], xmm1


    ; ========================================================
    ; PLANE 2
    ;
    ; Want:
    ;
    ;   p2 p6 p10 p14
    ; ========================================================

    psrld xmm2, 16

    pand xmm2, [.mask_ff]

    packssdw xmm2, xmm2
    packuswb xmm2, xmm2

    movd [edx], xmm2


    ; ========================================================
    ; PLANE 3
    ;
    ; Want:
    ;
    ;   p3 p7 p11 p15
    ; ========================================================

    psrld xmm3, 24

    pand xmm3, [.mask_ff]

    packssdw xmm3, xmm3
    packuswb xmm3, xmm3

    movd [eax], xmm3


    ; --------------------------------------------------------
    ; Advance.
    ;
    ; 16 source pixels consumed.
    ; 4 bytes added to each plane.
    ; --------------------------------------------------------

    add esi, 16

    add edi, 4
    add ebx, 4
    add edx, 4
    add eax, 4

    dec ecx
    jnz .chunk_loop


    ; --------------------------------------------------------
    ; Advance to next source row.
    ;
    ; IMPORTANT:
    ;
    ; The 20 chunks already advanced ESI by:
    ;
    ;     20 * 16 = 320 bytes
    ;
    ; So ESI is already at the next source scanline.
    ;
    ; Likewise:
    ;
    ;     EDI += 20 * 4 = 80
    ;     EBX += 20 * 4 = 80
    ;     EDX += 20 * 4 = 80
    ;     EAX += 20 * 4 = 80
    ;
    ; --------------------------------------------------------

    pop ecx

    dec ecx
    jnz .row_loop


; ============================================================
; VGA PRESENT
;
; Staging buffer is now:
;
;   P0 = 19200 bytes
;   P1 = 19200 bytes
;   P2 = 19200 bytes
;   P3 = 19200 bytes
;
; Select each VGA plane ONCE and copy it.
;
; SR02 Map Mask:
;
;   01h = plane 0
;   02h = plane 1
;   04h = plane 2
;   08h = plane 3
;
; ============================================================


; ------------------------------------------------------------
; Plane 0
; ------------------------------------------------------------

    mov dx, 03C4h
    mov ax, 0102h
    out dx, ax

    mov esi, modex_planar_buffer
    mov edi, 0A0000h
    add edi, ebp

    mov ecx, 1200             ; 19200 / 16

.p0_copy:

    movdqu xmm0, [esi]
    movdqu [edi], xmm0

    add esi, 16
    add edi, 16

    dec ecx
    jnz .p0_copy


; ------------------------------------------------------------
; Plane 1
; ------------------------------------------------------------

    mov dx, 03C4h
    mov ax, 0202h
    out dx, ax

    mov esi, modex_planar_buffer + 19200
    mov edi, 0A0000h
    add edi, ebp

    mov ecx, 1200

.p1_copy:

    movdqu xmm0, [esi]
    movdqu [edi], xmm0

    add esi, 16
    add edi, 16

    dec ecx
    jnz .p1_copy


; ------------------------------------------------------------
; Plane 2
; ------------------------------------------------------------

    mov dx, 03C4h
    mov ax, 0402h
    out dx, ax

    mov esi, modex_planar_buffer + 38400
    mov edi, 0A0000h
    add edi, ebp

    mov ecx, 1200

.p2_copy:

    movdqu xmm0, [esi]
    movdqu [edi], xmm0

    add esi, 16
    add edi, 16

    dec ecx
    jnz .p2_copy


; ------------------------------------------------------------
; Plane 3
; ------------------------------------------------------------

    mov dx, 03C4h
    mov ax, 0802h
    out dx, ax

    mov esi, modex_planar_buffer + 57600
    mov edi, 0A0000h
    add edi, ebp

    mov ecx, 1200

.p3_copy:

    movdqu xmm0, [esi]
    movdqu [edi], xmm0

    add esi, 16
    add edi, 16

    dec ecx
    jnz .p3_copy


; ============================================================
; Restore all planes enabled.
;
; This leaves VGA in the same predictable state as the
; previous implementation.
; ============================================================

    mov dx, 03C4h
    mov ax, 0F02h
    out dx, ax


; ============================================================
; Done.
; ============================================================

    pop ebp
    pop edi
    pop esi
    pop ebx

    ret


; ============================================================
; Constants
; ============================================================

align 16

.mask_ff:
    times 4 dd 000000FFh

;END============================================================
