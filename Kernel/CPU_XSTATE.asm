
;CPU_XSTATE.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

BITS 32

SECTION .text

global cpu_xgetbv
global cpu_xsetbv

cpu_xgetbv:

    mov ecx, [esp + 4]

    xgetbv

    ret


cpu_xsetbv:

    mov ecx, [esp + 4]
    mov eax, [esp + 8]
    mov edx, [esp + 12]

    xsetbv

    ret
;END
