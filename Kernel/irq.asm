
; irq.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; 32-bit protected mode interrupt handlers
;
; cdecl ABI bridge from assembly -> C
;
; IRQ layout:
;
;   IRQ0  -> IDT 0x20
;   IRQ1  -> IDT 0x21
;   ...
;   IRQ15 -> IDT 0x2F
;
; -------------------------------------------------------------

BITS 32

SECTION .text


global default_interrupt

global irq0
global irq1
global irq2
global irq3
global irq4
global irq5
global irq6
global irq7
global irq8
global irq9
global irq10
global irq11
global irq12
global irq13
global irq14
global irq15

extern irq0_handler_c
extern irq1_handler_c
extern irq12_handler_c

extern pic_send_eoi

extern exception_handler_c

extern unexpected_interrupt_c

default_interrupt:

    pusha

    push ds
    push es
    push fs
    push gs

    ;mov ax,0x18     ; DATA_SELECTOR = 0x18 UEFI
    mov ax,0x10     ; DATA_SELECTOR = 0x10 BIOS
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax

    ; Get interrupt vector
    ;
    ; Stack:
    ;
    ; gs
    ; fs
    ; es
    ; ds
    ; pusha registers (32 bytes)
    ; CPU frame
    ;

    push dword 0xFF       ; unknown vector
    call unexpected_interrupt_c
    add esp,4


    pop gs
    pop fs
    pop es
    pop ds

    popa

    iretd


; -------------------------------------------------------------
; Common IRQ handler
;
; Stack on entry:
;
;   CPU pushed:
;       EIP
;       CS
;       EFLAGS
;
; Wrapper pushed:
;       IRQ number
;
; -------------------------------------------------------------

%define STACK_VECTOR 48

irq_common:

    cld

    pusha

    push ds
    push es
    push fs
    push gs

    ;mov ax,0x18     ; DATA_SELECTOR = 0x18 UEFI
    mov ax,0x10    ; DATA_SELECTOR = 0x10 BIOS
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax

    ; IRQ number
    mov eax,[esp+STACK_VECTOR]

    cmp eax,0
    je .timer

    cmp eax,1
    je .keyboard

    cmp eax,12
    je .mouse

    jmp .done

.timer:
    call irq0_handler_c
    jmp .done

.keyboard:
    call irq1_handler_c
    jmp .done

.mouse:
    call irq12_handler_c

.done:

    ; Use the original IRQ number from the stack.
    ; Do NOT use EAX here: C code may clobber it.
    push dword [esp+STACK_VECTOR]

    call pic_send_eoi
    add esp,4

    pop gs
    pop fs
    pop es
    pop ds

    popa

    add esp,4

    iretd

; -------------------------------------------------------------

%macro ISR_NOERR 1

global isr%1

isr%1:
    push dword 0
    push dword %1
    jmp exception_common

%endmacro

%macro ISR_ERR 1

global isr%1

isr%1:
    push dword %1
    jmp exception_common

%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7

ISR_ERR   8

ISR_NOERR 9

ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14

ISR_NOERR 15
ISR_NOERR 16

ISR_ERR   17

ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_NOERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_NOERR 29

ISR_ERR   30

ISR_NOERR 31

exception_common:

    cld

    pusha

    push ds
    push es
    push fs
    push gs

    ;mov ax,0x18      ; DATA_SELECTOR = 0x18 UEFI
    mov ax,0x10      ; DATA_SELECTOR = 0x10 BIOS
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax

    ;
    ; Stack layout after pusha + segment pushes:
    ;
    ; esp+00  gs
    ; esp+04  fs
    ; esp+08  es
    ; esp+12  ds
    ; esp+16  edi
    ; esp+20  esi
    ; esp+24  ebp
    ; esp+28  original esp (before pusha)
    ; esp+32  ebx
    ; esp+36  edx
    ; esp+40  ecx
    ; esp+44  eax
    ; esp+48  vector
    ; esp+52  error code
    ; esp+56  saved EIP
    ; esp+60  saved CS
    ; esp+64  saved EFLAGS
    ;

    mov eax,[esp+48]      ; vector
    mov edx,[esp+52]      ; error code
    mov ecx,[esp+56]      ; saved EIP
    mov ebx,[esp+60]      ; saved CS
    mov esi,[esp+64]      ; saved EFLAGS

    ;
    ; cdecl
    ;
    ; exception_handler_c(
    ;     vector,
    ;     error,
    ;     eip,
    ;     cs,
    ;     eflags);
    ;

    push esi
    push ebx
    push ecx
    push edx
    push eax

    call exception_handler_c

    add esp,20

    pop gs
    pop fs
    pop es
    pop ds

    popa

    add esp,8             ; discard vector + error code

    iretd

; -------------------------------------------------------------
; IRQ wrappers
; -------------------------------------------------------------

irq0:
    push dword 0
    jmp irq_common


irq1:
    push dword 1
    jmp irq_common


irq2:
    push dword 2
    jmp irq_common


irq3:
    push dword 3
    jmp irq_common


irq4:
    push dword 4
    jmp irq_common


irq5:
    push dword 5
    jmp irq_common


irq6:
    push dword 6
    jmp irq_common


irq7:
    push dword 7
    jmp irq_common


irq8:
    push dword 8
    jmp irq_common


irq9:
    push dword 9
    jmp irq_common


irq10:
    push dword 10
    jmp irq_common


irq11:
    push dword 11
    jmp irq_common


irq12:
    push dword 12
    jmp irq_common


irq13:
    push dword 13
    jmp irq_common


irq14:
    push dword 14
    jmp irq_common


irq15:
    push dword 15
    jmp irq_common

;END
