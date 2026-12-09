;
; cpu.asm
;
; Part of Penetrizzel
; Copyright (c) 2026 ArChanum
;
; 32-bit protected-mode x86 CPU and I/O helpers
; cdecl ABI
;

BITS 32

SECTION .text

global cpu_io_wait

global cpu_cli
global cpu_sti
global cpu_hlt
global cpu_sti_hlt

global cpu_lidt

global cpu_in8
global cpu_in16
global cpu_in32

global cpu_out8
global cpu_out16
global cpu_out32



; =============================================================================
; void cpu_io_wait(void)
;
; Legacy I/O delay.
;
; Port 0x80 is traditionally used for POST / diagnostic delays.
; =============================================================================

cpu_io_wait:

    xor al, al
    out 0x80, al

    ret


; =============================================================================
; void cpu_cli(void)
;
; Disable maskable hardware interrupts.
; =============================================================================

cpu_cli:

    cli

    ret


; =============================================================================
; void cpu_sti(void)
;
; Enable maskable hardware interrupts.
;
; The instruction immediately following STI executes before a pending
; maskable interrupt is recognized.
; =============================================================================

cpu_sti:

    sti
    nop

    ret


; =============================================================================
; void cpu_hlt(void)
;
; Halt the CPU until an interrupt, NMI, SMI, or reset occurs.
; =============================================================================

cpu_hlt:

    hlt

    ret

; =============================================================================

cpu_sti_hlt:
    sti
    hlt
    ret

; =============================================================================
; void cpu_lidt(const IDTR *idtr)
;
; cdecl:
;
;   [esp + 4] = pointer to IDTR
; =============================================================================

cpu_lidt:

    mov eax, [esp + 4]
    lidt [eax]

    ret


; =============================================================================
; uint8_t cpu_in8(uint16_t port)
;
; cdecl:
;
;   [esp + 4] = I/O port
;
; return:
;
;   AL = byte read from port
; =============================================================================

cpu_in8:

    mov dx, [esp + 4]

    xor eax, eax
    in al, dx

    ret


; =============================================================================
; uint16_t cpu_in16(uint16_t port)
;
; cdecl:
;
;   [esp + 4] = I/O port
;
; return:
;
;   AX = word read from port
; =============================================================================

cpu_in16:

    mov dx, [esp + 4]

    xor eax, eax
    in ax, dx

    ret


; =============================================================================
; uint32_t cpu_in32(uint16_t port)
;
; cdecl:
;
;   [esp + 4] = I/O port
;
; return:
;
;   EAX = double-word read from port
; =============================================================================

cpu_in32:

    mov dx, [esp + 4]

    in eax, dx

    ret


; =============================================================================
; void cpu_out8(uint16_t port, uint8_t value)
;
; cdecl:
;
;   [esp + 4] = I/O port
;   [esp + 8] = value
; =============================================================================

cpu_out8:

    mov dx, [esp + 4]
    mov al, [esp + 8]

    out dx, al

    ret


; =============================================================================
; void cpu_out16(uint16_t port, uint16_t value)
;
; cdecl:
;
;   [esp + 4] = I/O port
;   [esp + 8] = value
; =============================================================================

cpu_out16:

    mov dx, [esp + 4]
    mov ax, [esp + 8]

    out dx, ax

    ret


; =============================================================================
; void cpu_out32(uint16_t port, uint32_t value)
;
; cdecl:
;
;   [esp + 4] = I/O port
;   [esp + 8] = value
; =============================================================================

cpu_out32:

    mov dx, [esp + 4]
    mov eax, [esp + 8]

    out dx, eax

    ret


; END
