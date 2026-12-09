
;SIMD_AVX2.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; TEST CPU load measurement:
; Baseline; conversion + VGA copy    = 21%
; VGA copy disabled; conversion only =  7%
; Conversion disabled; VGA copy only = 16%
; Current copy loop performs four passes, each copying 19,200 bytes:
;  mov ecx, 600
;  .p0_copy:
;  ...
; The same operation repeats for all four VGA planes, for a total of 76,800 bytes per frame.
; WARNING: destination is not ordinary RAM: mov edi, 0A0000h
; It's the VGA memory aperture -> Expensive! TODO
; It seems that "320×240 = 76,800×60 = 4.608 MB/s" is pretty hard on "VGA memory aperture" at 0xA0000, accessed through the VGA device's legacy interface.


BITS 32

global simd_avx2_modex_present

extern modex_planar_buffer ; in SIMD_SSE2.asm

; ============================================================
; SIMD_AVX2.asm
;
; BITS 32
;
; Generic AVX2 memory primitives + MODE-X presenter.
; ============================================================

BITS 32

SECTION .text

global simd_avx2_memcpy
global simd_avx2_memset8
global simd_avx2_blit8
global simd_avx2_blit8_key
global simd_avx2_palette_expand
global simd_avx2_modex_present

extern modex_planar_buffer


; ============================================================
; AVX2 MEMCPY
;
; void simd_avx2_memcpy(
;     void *dst,
;     const void *src,
;     size_t bytes);
;
; CDECL:
;
;   [esp+4]  = dst
;   [esp+8]  = src
;   [esp+12] = bytes
;
; Semantics:
;
;   Same as memcpy().
;
; Does NOT support overlapping buffers.
;
; Preserves:
;
;   ESI
;   EDI
;
; Clobbers:
;
;   EAX
;   ECX
;   EDX
;   YMM0
; ============================================================

simd_avx2_memcpy:

    push esi
    push edi

    mov edi, [esp + 12]        ; dst
    mov esi, [esp + 16]        ; src
    mov ecx, [esp + 20]        ; bytes

    ; Number of complete 32-byte blocks.
    mov edx, ecx
    shr ecx, 5

    jz .tail

.loop32:

    vmovdqu ymm0, [esi]         ; Read 32 bytes from ordinary RAM
    vmovdqu [edi], ymm0         ; Write 32 bytes to VGA memory; expensive? TODO Memory-system batching -> write-combining (WC)?

    add esi, 32
    add edi, 32

    dec ecx
    jnz .loop32


.tail:

    ; Remaining 0..31 bytes.
    mov ecx, edx
    and ecx, 31

    jz .done


.tail_loop:

    mov al, [esi]
    mov [edi], al

    inc esi
    inc edi

    dec ecx
    jnz .tail_loop


.done:

    vzeroupper

    pop edi
    pop esi

    ret


; ============================================================
; void simd_avx2_memset8(
;     uint8_t *dst,
;     uint8_t value,
;     size_t count);
;
; cdecl:
;
;   [esp+4]  = dst
;   [esp+8]  = value
;   [esp+12] = count
;
; Preserves:
;   EDI
;
; Clobbers:
;   EAX, ECX, EDX, YMM0
; ============================================================

simd_avx2_memset8:

    push edi

    mov edi, [esp + 8]          ; dst
    movzx eax, byte [esp + 12]   ; value
    mov ecx, [esp + 16]          ; count

    ; --------------------------------------------------------
    ; Build 0xVVVVVVVV.
    ;
    ; Example:
    ;
    ;   value = 5Ah
    ;
    ;   eax = 0000005Ah
    ;   eax * 01010101h
    ;       = 5A5A5A5Ah
    ; --------------------------------------------------------

    imul eax, 01010101h

    ; Broadcast 32-bit value across YMM0.
    ;
    ; vmovd:
    ;   xmm0 = 5A5A5A5A
    ;
    ; vpbroadcastd:
    ;   ymm0 = 5A5A5A5A 5A5A5A5A
    ;

    vmovd xmm0, eax
    vpbroadcastd ymm0, xmm0

    ; --------------------------------------------------------
    ; 32-byte AVX2 loop.
    ; --------------------------------------------------------

.loop32:

    cmp ecx, 32
    jb .tail

    vmovdqu [edi], ymm0

    add edi, 32
    sub ecx, 32

    jmp .loop32


.tail:

    ; --------------------------------------------------------
    ; Remaining 0..31 bytes.
    ; --------------------------------------------------------

    test ecx, ecx
    jz .done

    ; AL still contains the original value.
    ;
    ; imul changed EAX to:
    ;
    ;   0xVVVVVVVV
    ;
    ; therefore AL is still VV.
    ;

.tail_loop:

    mov [edi], al

    inc edi

    dec ecx
    jnz .tail_loop


.done:

    vzeroupper

    pop edi

    ret

; ============================================================
; AVX2 BLIT8
;
; void simd_avx2_blit8(
;     uint8_t *dst,
;     const uint8_t *src,
;     size_t pixels);
;
; For an 8-bit framebuffer this is simply a byte copy.
;
; Semantics are equivalent to memcpy() for the requested range.
;
; CDECL:
;
;   [esp+4]  = dst
;   [esp+8]  = src
;   [esp+12] = pixels
;
; Preserves:
;
;   ESI
;   EDI
;
; Clobbers:
;
;   EAX
;   ECX
;   EDX
;   YMM0
; ============================================================

simd_avx2_blit8:

    push esi
    push edi

    mov edi, [esp + 12]
    mov esi, [esp + 16]
    mov ecx, [esp + 20]

    mov edx, ecx
    shr ecx, 5

    jz .tail

.loop32:

    vmovdqu ymm0, [esi]
    vmovdqu [edi], ymm0

    add esi, 32
    add edi, 32

    dec ecx
    jnz .loop32


.tail:

    mov ecx, edx
    and ecx, 31

    jz .done


.tail_loop:

    mov al, [esi]
    mov [edi], al

    inc esi
    inc edi

    dec ecx
    jnz .tail_loop


.done:

    vzeroupper

    pop edi
    pop esi

    ret


; ============================================================
; AVX2 PALETTE EXPAND
;
; void simd_avx2_palette_expand(
;     uint32_t *dst,
;     const uint8_t *indices,
;     const uint32_t *palette,
;     size_t pixels);
;
; Expands 8 indexed pixels at a time using AVX2 gathers.
; ============================================================

simd_avx2_palette_expand:

    push esi
    push edi

    mov edi, [esp + 12]        ; dst
    mov esi, [esp + 16]        ; indices
    mov edx, [esp + 20]        ; palette
    mov ecx, [esp + 24]        ; pixels

.loop16:
    cmp ecx, 16
    jb .tail

    ; Load 16 indexed bytes as two independent groups of eight.
    vpmovzxbd ymm0, [esi]
    vpmovzxbd ymm3, [esi + 8]

    ; VPGATHERDD consumes and clears its mask operand, so each gather
    ; gets a fresh all-ones mask.  The two gathers are independent and
    ; keep both AVX2 execution paths busy on real hardware.
    vpcmpeqd ymm2, ymm2, ymm2
    vpcmpeqd ymm4, ymm4, ymm4
    vpgatherdd ymm1, [edx + ymm0 * 4], ymm2
    vpgatherdd ymm5, [edx + ymm3 * 4], ymm4

    vmovdqu [edi], ymm1
    vmovdqu [edi + 32], ymm5

    add esi, 16
    add edi, 64
    sub ecx, 16
    jmp .loop16

.tail:
    test ecx, ecx
    jz .done

.tail_loop:
    movzx eax, byte [esi]
    mov eax, [edx + eax * 4]
    mov [edi], eax
    inc esi
    add edi, 4
    dec ecx
    jnz .tail_loop

.done:
    vzeroupper
    pop edi
    pop esi
    ret

; ============================================================
; AVX2 GOP 2X PRESENTER
;
; void simd_avx2_gop_present(
;     volatile uint32_t *dst,
;     const uint8_t *src,
;     const uint32_t *palette,
;     uint32_t pitch);
;
; CDECL:
;
;   [esp+4]  = dst
;   [esp+8]  = src
;   [esp+12] = palette
;   [esp+16] = pitch (pixels, not bytes)
;
; Input:
;
;   320x240 indexed 8-bit framebuffer
;
; Output:
;
;   640x480 32-bit GOP framebuffer
;
; Processing:
;
;   8 indexed pixels
;       |
;   AVX2 palette gather
;       |
;   8 x 32-bit RGB pixels
;       |
;   AVX2 unpack + lane permutation
;       |
;   16 x 32-bit RGB pixels
;       |
;   Write row 0
;   Write row 1
;
; No intermediate framebuffer.
; No scanline allocation.
;
; Preserves:
;
;   EBX, ESI, EDI, EBP
;
; ============================================================

global simd_avx2_gop_present

simd_avx2_gop_present:

    push ebx
    push esi
    push edi
    push ebp

    ; Arguments
    mov edi, [esp + 20]
    mov esi, [esp + 24]
    mov edx, [esp + 28]
    mov ebp, [esp + 32]

    ; Convert pitch from pixels to bytes.
    shl ebp, 2

    ; 240 source scanlines.
    mov ecx, 240

.row_loop:

    ; Second destination scanline.
    lea ebx, [edi + ebp]

    ; 320 source pixels / 8 = 40 iterations.
    mov eax, 40

.pixel_loop:

    ; Load eight indexed pixels.
    vpmovzxbd ymm1, qword [esi]

    ; Initialize gather mask.
    vpcmpeqd ymm7, ymm7, ymm7

    ; Eight parallel palette lookups.
    vpgatherdd ymm0, [edx + ymm1 * 4], ymm7

    ; --------------------------------------------------------
    ; Horizontal duplication.
    ;
    ; ymm3:
    ;   c0 c0 c1 c1 | c4 c4 c5 c5
    ;
    ; ymm4:
    ;   c2 c2 c3 c3 | c6 c6 c7 c7
    ; --------------------------------------------------------

    vpunpckldq ymm3, ymm0, ymm0
    vpunpckhdq ymm4, ymm0, ymm0

    ; --------------------------------------------------------
    ; Rearrange the 128-bit lanes.
    ;
    ; ymm5:
    ;   c0 c0 c1 c1 c2 c2 c3 c3
    ;
    ; ymm6:
    ;   c4 c4 c5 c5 c6 c6 c7 c7
    ;
    ; Result: 16 consecutive output pixels.
    ; --------------------------------------------------------

    vperm2i128 ymm5, ymm3, ymm4, 020h
    vperm2i128 ymm6, ymm3, ymm4, 031h

    ; --------------------------------------------------------
    ; Vertical duplication.
    ;
    ; Write the generated scanline directly twice.
    ; Each iteration writes 16 output pixels per row.
    ; --------------------------------------------------------

    vmovdqu [edi], ymm5
    vmovdqu [edi + 32], ymm6

    vmovdqu [ebx], ymm5
    vmovdqu [ebx + 32], ymm6

    ; Advance.
    add esi, 8
    add edi, 64
    add ebx, 64

    dec eax
    jnz .pixel_loop

    ; EDI currently points 2560 bytes beyond row start.
    ; Advance to the next pair of GOP scanlines.
    add edi, ebp
    add edi, ebp
    sub edi, 2560

    dec ecx
    jnz .row_loop

    vzeroupper

    pop ebp
    pop edi
    pop esi
    pop ebx

    ret

; ============================================================
; AVX2 TRANSPARENT BLIT
;
; void simd_avx2_blit8_key(
;     uint8_t *dst,
;     const uint8_t *src,
;     uint8_t transparent,
;     size_t pixels);
;
; For each byte:
;
;   if (src[i] != transparent)
;       dst[i] = src[i];
;
;   else
;       dst[i] remains unchanged.
;
; CDECL:
;
;   [esp+4]  = dst
;   [esp+8]  = src
;   [esp+12] = transparent
;   [esp+16] = pixels
;
; Preserves:
;
;   ESI
;   EDI
;   EBX
;
; Clobbers:
;
;   EAX
;   ECX
;   YMM0-YMM3
; ============================================================

simd_avx2_blit8_key:

    push esi
    push edi
    push ebx

    mov edi, [esp + 16]        ; dst
    mov esi, [esp + 20]        ; src
    movzx ebx, byte [esp + 24] ; transparent
    mov ecx, [esp + 28]        ; pixels

    ; --------------------------------------------------------
    ; Broadcast transparent byte to all 32 bytes.
    ; --------------------------------------------------------

    movd xmm3, ebx
    vpbroadcastb ymm3, xmm3


.loop32:

    cmp ecx, 32
    jb .tail


    ; --------------------------------------------------------
    ; Load source.
    ; --------------------------------------------------------

    vmovdqu ymm0, [esi]


    ; --------------------------------------------------------
    ; Compare:
    ;
    ; ymm1 = FF where source == transparent
    ;        00 otherwise
    ; --------------------------------------------------------

    vpcmpeqb ymm1, ymm0, ymm3


    ; --------------------------------------------------------
    ; Load existing destination.
    ; --------------------------------------------------------

    vmovdqu ymm2, [edi]


    ; --------------------------------------------------------
    ; Keep destination where transparent:
    ;
    ;   ymm2 & mask
    ; --------------------------------------------------------

    vpand ymm2, ymm2, ymm1


    ; --------------------------------------------------------
    ; Keep source where visible:
    ;
    ;   source & ~mask
    ;
    ; vpandn:
    ;
    ;   ~src1 & src2
    ;
    ; Therefore:
    ;
    ;   ~mask & source
    ; --------------------------------------------------------

    vpandn ymm1, ymm1, ymm0


    ; --------------------------------------------------------
    ; Combine:
    ;
    ; destination = visible source
    ;             | old destination where transparent
    ; --------------------------------------------------------

    vpor ymm1, ymm1, ymm2

    vmovdqu [edi], ymm1


    add esi, 32
    add edi, 32
    sub ecx, 32

    jmp .loop32


.tail:

    test ecx, ecx
    jz .done


.tail_loop:

    mov al, [esi]

    cmp al, bl
    je .skip

    mov [edi], al

.skip:

    inc esi
    inc edi

    dec ecx
    jnz .tail_loop


.done:

    vzeroupper

    pop ebx
    pop edi
    pop esi

    ret

; ============================================================

; NOTE: Do not use XMM/YMM registers inside interrupt handlers unless you save/restore the corresponding state.

; ============================================================
; AVX2 MODE-X PRESENTER
;
; void simd_avx2_modex_present(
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
;   VGA MODE-X page at A0000 + vram_offset
;
; Conversion:
;
;   32 source pixels are loaded at once.
;
;   Source:
;
;       p0 p1 p2 p3 p4 p5 ... p28 p29 p30 p31
;
;   Output:
;
;       P0 = p0  p4  p8  p12 p16 p20 p24 p28
;       P1 = p1  p5  p9  p13 p17 p21 p25 p29
;       P2 = p2  p6  p10 p14 p18 p22 p26 p30
;       P3 = p3  p7  p11 p15 p19 p23 p27 p31
;
; VPSHUFB operates independently on each 128-bit lane.
;
; Each 256-bit shuffle therefore produces:
;
;       low lane  = 4 plane bytes
;       high lane = 4 plane bytes
;
; giving 8 output bytes per plane.
;
; 320 pixels / 32 = 10 AVX2 chunks per scanline.
;
; Staging buffer:
;
;   Plane 0 = +00000
;   Plane 1 = +19200
;   Plane 2 = +38400
;   Plane 3 = +57600
;
; Preserves:
;
;   EBX
;   ESI
;   EDI
;   EBP
;
; Clobbers:
;
;   EAX
;   ECX
;   EDX
;   YMM0-YMM4
;
; ============================================================


SECTION .text


simd_avx2_modex_present:

    ; --------------------------------------------------------
    ; Preserve C ABI preserved registers.
    ; --------------------------------------------------------

    push ebx
    push esi
    push edi
    push ebp


    ; --------------------------------------------------------
    ; Arguments after four pushes:
    ;
    ;   [esp+20] = src
    ;   [esp+24] = vram_offset
    ; --------------------------------------------------------

    mov esi, [esp + 20]
    mov ebp, [esp + 24]


    ; --------------------------------------------------------
    ; Destination staging buffers.
    ;
    ; EDI = plane 0
    ; EBX = plane 1
    ; EDX = plane 2
    ;
    ; Plane 3 is calculated from plane 0.
    ; --------------------------------------------------------

    mov edi, modex_planar_buffer

    lea ebx, [modex_planar_buffer + 19200]

    lea edx, [modex_planar_buffer + 38400]


    ; --------------------------------------------------------
    ; Load VPSHUFB masks.
    ;
    ; VPSHUFB works independently on each 128-bit lane.
    ;
    ; Each lane selects:
    ;
    ;   byte 0
    ;   byte 4
    ;   byte 8
    ;   byte 12
    ;
    ; The remaining bytes have bit 7 set and therefore become
    ; zero.
    ;
    ; The second 128-bit lane uses the same byte positions.
    ;
    ; YMM1 = plane 0 mask
    ; YMM2 = plane 1 mask
    ; YMM3 = plane 2 mask
    ; YMM4 = plane 3 mask
    ; --------------------------------------------------------

    vmovdqa ymm1, [rel .mask_p0]
    vmovdqa ymm2, [rel .mask_p1]
    vmovdqa ymm3, [rel .mask_p2]
    vmovdqa ymm4, [rel .mask_p3]


    ; --------------------------------------------------------
    ; 240 scanlines.
    ; --------------------------------------------------------

    mov ecx, 240


.row_loop:

    ; --------------------------------------------------------
    ; 320 pixels / 32 pixels = 10 chunks.
    ;
    ; ESI already points at the beginning of this row.
    ;
    ; Each plane receives:
    ;
    ;   10 × 8 bytes = 80 bytes
    ;
    ; which is the MODE-X pitch.
    ; --------------------------------------------------------

    push ecx

    mov ecx, 10



;                         32 source pixels
;                            |
;                      vmovdqu ymm0
;                            |
;           +----------------+----------------+
;           |                |                |
;         copy             copy             copy
;           |                |                |
;         ymm5             ymm6             ymm7
;           |                |                |
;        plane 1          plane 2          plane 3
;
; ymm0 -> plane 0
; ymm5 -> plane 1
; ymm6 -> plane 2
; ymm7 -> plane 3
;
; YMM
; +----------------+----------------+
; |   low 128      |   high 128     |
; +----------------+----------------+
; | p0 p4 p8 p12   | p16 p20 p24 p28|
; +----------------+----------------+


.chunk_loop:

    ; --------------------------------------------------------
    ; Load source once.
    ; --------------------------------------------------------

    vmovdqu ymm0, [esi]

    ; Make copies for each plane.
    vmovdqa ymm5, ymm0
    vmovdqa ymm6, ymm0
    vmovdqa ymm7, ymm0


    ; --------------------------------------------------------
    ; Plane 0
    ; --------------------------------------------------------

    vpshufb ymm0, ymm0, ymm1

    vmovd [edi], xmm0
    vextracti128 xmm0, ymm0, 1
    vmovd [edi + 4], xmm0


    ; --------------------------------------------------------
    ; Plane 1
    ; --------------------------------------------------------

    vpshufb ymm5, ymm5, ymm2

    vmovd [ebx], xmm5
    vextracti128 xmm5, ymm5, 1
    vmovd [ebx + 4], xmm5


    ; --------------------------------------------------------
    ; Plane 2
    ; --------------------------------------------------------

    vpshufb ymm6, ymm6, ymm3

    vmovd [edx], xmm6
    vextracti128 xmm6, ymm6, 1
    vmovd [edx + 4], xmm6


    ; --------------------------------------------------------
    ; Plane 3
    ; --------------------------------------------------------

    mov eax, edi
    add eax, 57600

    vpshufb ymm7, ymm7, ymm4

    vmovd [eax], xmm7
    vextracti128 xmm7, ymm7, 1
    vmovd [eax + 4], xmm7


    ; --------------------------------------------------------
    ; Advance.
    ; --------------------------------------------------------

    add esi, 32

    add edi, 8
    add ebx, 8
    add edx, 8

    dec ecx
    jnz .chunk_loop



    ; --------------------------------------------------------
    ; 10 × 32 = 320 source pixels consumed.
    ;
    ; Therefore ESI already points at the next scanline.
    ;
    ; Each plane:
    ;
    ;   10 × 8 = 80 bytes
    ;
    ; Therefore EDI/EBX/EDX already point at the next row.
    ; --------------------------------------------------------

    pop ecx

    dec ecx
    jnz .row_loop


; ============================================================
; VGA PRESENT
;
; Each plane contains:
;
;   19200 bytes
;
; Copy with 256-bit AVX2 loads/stores.
;
; 19200 / 32 = 600 iterations per plane.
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

    mov ecx, 600


.p0_copy:

    vmovdqu ymm0, [esi]

    vmovdqu [edi], ymm0

    add esi, 32
    add edi, 32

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

    mov ecx, 600


.p1_copy:

    vmovdqu ymm0, [esi]

    vmovdqu [edi], ymm0

    add esi, 32
    add edi, 32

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

    mov ecx, 600


.p2_copy:

    vmovdqu ymm0, [esi]

    vmovdqu [edi], ymm0

    add esi, 32
    add edi, 32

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

    mov ecx, 600


.p3_copy:

    vmovdqu ymm0, [esi]

    vmovdqu [edi], ymm0

    add esi, 32
    add edi, 32

    dec ecx
    jnz .p3_copy


; ============================================================
; Restore all VGA planes enabled.
; ============================================================

    mov dx, 03C4h
    mov ax, 0F02h
    out dx, ax


; ============================================================
; Clear upper YMM state before returning to SSE/scalar code.
; ============================================================

    vzeroupper


; ============================================================
; Done.
; ============================================================

    pop ebp
    pop edi
    pop esi
    pop ebx

    ret


; ============================================================
; VPSHUFB MASKS
;
; Each 128-bit lane has 16 bytes.
;
; 80h means:
;
;   output byte = zero
;
; Plane 0:
;
;   00 04 08 0C
;
; Plane 1:
;
;   01 05 09 0D
;
; Plane 2:
;
;   02 06 0A 0E
;
; Plane 3:
;
;   03 07 0B 0F
;
; The second half repeats the same pattern because VPSHUFB
; operates independently on each 128-bit lane.
; ============================================================

align 32

.mask_p0:
    db 00h, 04h, 08h, 0Ch
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h

    db 00h, 04h, 08h, 0Ch
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h


.mask_p1:
    db 01h, 05h, 09h, 0Dh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h

    db 01h, 05h, 09h, 0Dh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h


.mask_p2:
    db 02h, 06h, 0Ah, 0Eh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h

    db 02h, 06h, 0Ah, 0Eh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h


.mask_p3:
    db 03h, 07h, 0Bh, 0Fh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h

    db 03h, 07h, 0Bh, 0Fh
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h
    db 80h, 80h, 80h, 80h

;END============================================================
