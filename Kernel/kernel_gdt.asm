

;kernel_gdt.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

BITS 32

SECTION .text

global kernel_gdt_init

kernel_gdt_init:

    cli

    ; Load our own kernel GDT.

    lgdt [kernel_gdtr]

    ; Reload CS using a far jump.
    ; Selector 0x08 = kernel code.

    jmp 0x08:.reload_segments

.reload_segments:

    ; Selector 0x10 = kernel data.

    mov ax, 0x10

    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ret


SECTION .rodata

ALIGN 8

kernel_gdt:

    ; Null descriptor
    dq 0x0000000000000000

    ; 32-bit flat code segment
    dq 0x00CF9A000000FFFF

    ; 32-bit flat data segment
    dq 0x00CF92000000FFFF


kernel_gdtr:

    dw 3 * 8 - 1
    dd kernel_gdt

;END
