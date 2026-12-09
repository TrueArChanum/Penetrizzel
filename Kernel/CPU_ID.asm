
; CPU_ID.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

BITS 32

SECTION .text

global cpuid
global cpuidex


; ============================================================
; void cpuid(
;     uint32_t leaf,
;     uint32_t *eax,
;     uint32_t *ebx,
;     uint32_t *ecx,
;     uint32_t *edx
; );
;
; CDECL stack:
;
;   [esp+4]  = leaf
;   [esp+8]  = eax*
;   [esp+12] = ebx*
;   [esp+16] = ecx*
;   [esp+20] = edx*
;
; ============================================================

cpuid:

    push ebx
    push esi

    mov eax, [esp + 12]
    cpuid

    mov esi, [esp + 16]
    mov [esi], eax

    mov esi, [esp + 20]
    mov [esi], ebx

    mov esi, [esp + 24]
    mov [esi], ecx

    mov esi, [esp + 28]
    mov [esi], edx

    pop esi
    pop ebx

    ret


; ============================================================
; void cpuidex(
;     uint32_t leaf,
;     uint32_t subleaf,
;     uint32_t *eax,
;     uint32_t *ebx,
;     uint32_t *ecx,
;     uint32_t *edx
; );
;
; CDECL stack:
;
;   [esp+4]  = leaf
;   [esp+8]  = subleaf
;   [esp+12] = eax*
;   [esp+16] = ebx*
;   [esp+20] = ecx*
;   [esp+24] = edx*
;
; ============================================================

cpuidex:

    push ebx
    push esi

    mov eax, [esp + 12]
    mov ecx, [esp + 16]

    cpuid

    mov esi, [esp + 20]
    mov [esi], eax

    mov esi, [esp + 24]
    mov [esi], ebx

    mov esi, [esp + 28]
    mov [esi], ecx

    mov esi, [esp + 32]
    mov [esi], edx

    pop esi
    pop ebx

    ret

;END
