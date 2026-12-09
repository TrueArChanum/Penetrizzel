
; entry.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

BITS 32

%include "ram_map.inc"

SECTION .text._start

global _start
global boot_info_ptr

extern kernel_start
extern __bss_start
extern __bss_end

SECTION .bss

ALIGN 4

boot_info_ptr:
    resd 1


SECTION .text._start

_start:

    cli
    cld

    ; ========================================================
    ; Preserve BOOT_INFO pointer
    ; ========================================================

    ; UEFI: EAX = BOOT_INFO address
    ; BIOS: EAX = 0

    mov esi, eax

    ; ========================================================
    ; Initialize kernel stack
    ; ========================================================

    mov esp, RAM_STACK_TOP
    and esp, 0FFFFFFF0h         ; aligns the stack to 16 bytes

    ; ========================================================
    ; Initialize FPU
    ; ========================================================

    mov eax, cr0

    ; EM = 0
    ; TS = 0
    and eax, ~((1 << 2) | (1 << 3))

    ; MP = 1
    ; NE = 1
    or eax, (1 << 1) | (1 << 5)

    mov cr0, eax

    fninit

    ; ========================================================
    ; Detect CPU capabilities
    ; ========================================================

    xor eax, eax
    cpuid

    ; Save maximum supported basic CPUID leaf.

    mov ebp, eax

    cmp ebp, 1
    jb .no_sse

    ; ========================================================
    ; CPUID leaf 1
    ; ========================================================

    mov eax, 1
    xor ecx, ecx
    cpuid

    ; ========================================================
    ; Check FXSR
    ; ========================================================

    test edx, (1 << 24)
    jz .no_sse

    ; ========================================================
    ; Check SSE
    ; ========================================================

    test edx, (1 << 25)
    jz .no_sse

    ; ========================================================
    ; Enable SSE
    ; ========================================================

    mov eax, cr4

    ; OSFXSR
    or eax, (1 << 9)

    ; OSXMMEXCPT
    or eax, (1 << 10)

    mov cr4, eax

    ; ========================================================
    ; Initialize MXCSR
    ; ========================================================

    sub esp, 4
    mov dword [esp], 0x1F80
    ldmxcsr [esp]
    add esp, 4

    ; ========================================================
    ; Check XSAVE and AVX
    ; ========================================================

    cmp ebp, 0Dh
    jb .no_avx

    ; CPUID leaf 1 already returned:
    ;
    ; ECX bit 26 = XSAVE
    ; ECX bit 28 = AVX
    ;
    ; OSXSAVE is not tested here because it is an OS-controlled
    ; CR4 bit and has not yet been enabled.

    test ecx, (1 << 26)
    jz .no_avx

    test ecx, (1 << 28)
    jz .no_avx

    ; ========================================================
    ; Check supported extended processor state
    ; ========================================================

    ; CPUID leaf 0Dh, subleaf 0.

    mov eax, 0Dh
    xor ecx, ecx
    cpuid

    ; Require:
    ;
    ; Bit 0 = x87
    ; Bit 1 = XMM
    ; Bit 2 = YMM

    and eax, 7
    cmp eax, 7
    jne .no_avx

    ; ========================================================
    ; Enable OSXSAVE
    ; ========================================================

    mov eax, cr4
    or eax, (1 << 18)
    mov cr4, eax

    ; ========================================================
    ; Enable x87 + XMM + YMM state
    ; ========================================================

    xor ecx, ecx
    mov eax, 7
    xor edx, edx

    xsetbv

    ; ========================================================
    ; Verify XCR0
    ; ========================================================

    xor ecx, ecx
    xgetbv

    and eax, 7
    cmp eax, 7
    jne .disable_osxsave

    ; ========================================================
    ; AVX initialized
    ; ========================================================

    jmp .cpu_init_done


.disable_osxsave:

    ; Disable OSXSAVE if verification failed.

    mov eax, cr4
    and eax, ~(1 << 18)
    mov cr4, eax

    jmp .cpu_init_done


.no_avx:

    ; SSE and FPU remain available.
    ; AVX is not enabled.


    jmp .cpu_init_done


.no_sse:

    ; FPU remains available.
    ; SSE and AVX are unavailable.


.cpu_init_done:

    ; ========================================================
    ; Clear BSS
    ; ========================================================

    xor eax, eax

    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi

    rep stosb

    ; ========================================================
    ; Preserve BOOT_INFO pointer
    ; ========================================================

    mov [boot_info_ptr], esi

    ; ========================================================
    ; Enter C kernel
    ; ========================================================

    ; Keep the stack aligned for the i386 C ABI.

    and esp, 0FFFFFFF0h

    call kernel_start


; ============================================================
; Kernel returned unexpectedly
; ============================================================

.hang:

    cli
    hlt
    jmp .hang

; ============================================================
; END
; ============================================================
