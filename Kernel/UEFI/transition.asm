;BEGIN ULTIMA VERSION

;transition.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

%define ENABLE_EXCEPTION_CALLBACK 0 ;For a transition fault, I would avoid invoking C callbacks entirely until the transition has been proven stable.

%macro DEBUG_DELAY 1
    mov ecx, (%1 * 100)

%%tick:
    in al, 0x61
    and al, 0xFC
    out 0x61, al

    mov al, 0xB0
    out 0x43, al

    mov ax, 11932
    out 0x42, al
    mov al, ah
    out 0x42, al

    in al, 0x61
    and al, 0xFD
    or al, 0x01
    out 0x61, al

    mov edx, 1000000

%%wait:
    in al, 0x61
    test al, 0x20
    jnz %%tick_done

    dec edx
    jnz %%wait
    jmp %%done

%%tick_done:
    dec ecx
    jnz %%tick

%%done:
%endmacro


BITS 64

SECTION .text

global transition_blob_start
global transition_blob_end

global transition_gdt
global transition_gdt_descriptor

global transition_far_pointer
global transition_paging_far_pointer
global transition_paging_off
global transition_protected_entry

global transition_legacy_far_pointer
global transition_legacy_entry

global transition_idt64
global transition_idtr64
global transition_idt32
global transition_idtr32

global transition_exception_stub_offsets64
global transition_exception_stub_offsets32

global transition_exception_state
global transition_exception_callback

transition_blob_start:

    cli
    cld

    call .get_runtime_base

.get_runtime_base:
    pop rbx
    sub rbx, .get_runtime_base - transition_blob_start

    mov ebp, ecx        ; Kernel entry address
    mov edi, edx        ; Permanent kernel stack top
    mov esi, r8d        ; BOOT_INFO address
    mov edx, r9d        ; Temporary transition stack top

    o64 mov rax, cr4
    test rax, (1 << 17)
    jz .pcide_done

    o64 mov rax, cr3
    and rax, 0FFFFFFFFFFFFF000h
    o64 mov cr3, rax

    o64 mov rax, cr4
    btr rax, 17
    o64 mov cr4, rax

.pcide_done:

    ; Install temporary GDT and 64-bit IDT.

    lgdt [rbx + transition_gdt_descriptor - transition_blob_start]
    lidt [rbx + transition_idtr64 - transition_blob_start]

    ; Enter 32-bit compatibility mode.

    lea rax, [rbx + transition_protected_entry - transition_blob_start] ; NOTE finally fixed the annoying AMD crash, after a week of pure agony. 🥳

    push qword 0x10
    push rax
    retfq

BITS 32

transition_protected_entry:

    cli
    cld

    ; GDT:
    ; 0x08 = 64-bit code
    ; 0x10 = 32-bit code
    ; 0x18 = 32-bit data

    mov ax, 0x18

    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Do not install the temporary physical stack yet.
    ;
    ; Paging is still enabled here, and we cannot assume
    ; that the physical stack address is identity-mapped.
    ;
    ; No PUSH, POP, CALL, RET or stack-dependent operations
    ; are performed before paging is disabled.

    ; Disable paging.

    mov eax, cr0    ; NOTE: fixed
    and eax, 0x7FFFFFFF
    mov cr0, eax

    jmp far [ebx + transition_paging_far_pointer - transition_blob_start]

global transition_paging_off

transition_paging_off:

    cli
    cld

    ; ============================================
    ; INSTALL TEMPORARY PHYSICAL STACK
    ; ============================================

    ; EDX contains the temporary physical stack top.
    ;
    ; Paging is now disabled, so linear addresses
    ; correspond directly to physical addresses.

    mov esp, edx

    ; Maintain 16-byte alignment.

    and esp, 0FFFFFFF0h

    ; ============================================
    ; INSTALL LEGACY 32-BIT IDT
    ; ============================================

    lidt [ebx + transition_idtr32 - transition_blob_start]

    ; ============================================
    ; CLEAR LONG MODE ENABLE
    ; ============================================

    mov ecx, 0C0000080h
    rdmsr

    btr eax, 8
    wrmsr

    ; ============================================
    ; CLEAR LA57 AND PAE
    ; ============================================

    mov eax, cr4
    btr eax, 12
    btr eax, 5
    mov cr4, eax

    ; ============================================
    ; ENTER LEGACY PROTECTED MODE
    ; ============================================

    jmp far [ebx + transition_legacy_far_pointer - transition_blob_start]

transition_legacy_entry:

    cli
    cld

    ; Legacy 32-bit protected mode.

    mov ax, 0x18

    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    lidt [ebx + transition_idtr32 - transition_blob_start]

    ; Install the real 32-bit kernel stack.
    ; Do not use the previous firmware stack.

    mov esp, edi
    and esp, 0FFFFFFF0h

    ; BOOT_INFO in EAX.

    mov eax, esi

    ; Enter kernel.

    jmp ebp


transition_halt32:

    cli
    DEBUG_DELAY 2

    lidt [ebx + transition_null_idtr - transition_blob_start]

    int3


BITS 64

%macro EXCEPTION64_NO_ERROR 1
global transition_exception64_%1
transition_exception64_%1:
    push qword 0
    push qword %1
    jmp transition_exception_common64
%endmacro

%macro EXCEPTION64_WITH_ERROR 1
global transition_exception64_%1
transition_exception64_%1:
    push qword %1
    jmp transition_exception_common64
%endmacro

%assign i 0
%rep 32
    %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
        EXCEPTION64_WITH_ERROR i
    %else
        EXCEPTION64_NO_ERROR i
    %endif
    %assign i i+1
%endrep


transition_exception_common64:

    cli
    cld

    mov rax, [rsp]
    mov [rbx + transition_exception_state - transition_blob_start], rax

    mov rax, [rsp + 8]
    mov [rbx + transition_exception_state - transition_blob_start + 8], rax

    mov rax, [rsp + 16]
    mov [rbx + transition_exception_state - transition_blob_start + 16], rax

    mov rax, [rsp + 24]
    mov [rbx + transition_exception_state - transition_blob_start + 24], rax

    mov rax, [rsp + 32]
    mov [rbx + transition_exception_state - transition_blob_start + 32], rax

    xor eax, eax
    cmp qword [rbx + transition_exception_state - transition_blob_start], 14
    jne .no_pf
    mov rax, cr2

.no_pf:
    mov [rbx + transition_exception_state - transition_blob_start + 40], rax

%if ENABLE_EXCEPTION_CALLBACK

    mov rax, [rbx + transition_exception_callback - transition_blob_start]
    test rax, rax
    jz transition_exception_halt64

    lea rcx, [rbx + transition_exception_state - transition_blob_start]
    and rsp, -16
    sub rsp, 32
    call rax

%endif

transition_exception_halt64:

    cli
    DEBUG_DELAY 20

    lidt [rbx + transition_null_idtr - transition_blob_start]

    int3


BITS 32

%macro EXCEPTION32_NO_ERROR 1
global transition_exception32_%1
transition_exception32_%1:
    push dword 0
    push dword %1
    jmp transition_exception_common32
%endmacro

%macro EXCEPTION32_WITH_ERROR 1
global transition_exception32_%1
transition_exception32_%1:
    push dword %1
    jmp transition_exception_common32
%endmacro

%assign i 0
%rep 32
    %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
        EXCEPTION32_WITH_ERROR i
    %else
        EXCEPTION32_NO_ERROR i
    %endif
    %assign i i+1
%endrep


transition_exception_common32:

    cli
    cld

    mov eax, [esp]
    mov [ebx + transition_exception_state - transition_blob_start], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 4], 0

    mov eax, [esp + 4]
    mov [ebx + transition_exception_state - transition_blob_start + 8], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 12], 0

    mov eax, [esp + 8]
    mov [ebx + transition_exception_state - transition_blob_start + 16], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 20], 0

    mov eax, [esp + 12]
    mov [ebx + transition_exception_state - transition_blob_start + 24], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 28], 0

    mov eax, [esp + 16]
    mov [ebx + transition_exception_state - transition_blob_start + 32], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 36], 0

    xor eax, eax
    cmp dword [esp], 14
    jne .no_pf
    mov eax, cr2

.no_pf:
    mov [ebx + transition_exception_state - transition_blob_start + 40], eax
    mov dword [ebx + transition_exception_state - transition_blob_start + 44], 0


transition_exception_halt32:

    cli
    DEBUG_DELAY 10

    lidt [ebx + transition_null_idtr - transition_blob_start]

    int3


align 4

transition_exception_stub_offsets64:

%assign i 0
%rep 32
    dd transition_exception64_%+i - transition_blob_start
    %assign i i+1
%endrep


align 4

transition_exception_stub_offsets32:

%assign i 0
%rep 32
    dd transition_exception32_%+i - transition_blob_start
    %assign i i+1
%endrep


align 16

transition_idt64:
    times (32 * 16) db 0

transition_idtr64:
    dw (32 * 16) - 1
    dq 0


align 8

transition_idt32:
    times (32 * 8) db 0

transition_idtr32:
    dw (32 * 8) - 1
    dd 0


align 8

transition_exception_vector:
    dd 0

transition_exception_error:
    dd 0


align 8

transition_exception_state:
    times 6 dq 0


align 8

transition_exception_callback:
    dq 0


align 8

transition_gdt:
    dq 0
    dq 0x00AF9A000000FFFF
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF


transition_gdt_descriptor:
    dw 31
    dq 0


align 8

transition_far_pointer:
    dq 0
    dw 0


align 8

transition_paging_far_pointer:
    dd 0
    dw 0


align 8

transition_legacy_far_pointer:
    dd 0
    dw 0


align 8

transition_null_idtr:
    dw 0
    dq 0


transition_blob_end:


;END ULTIMA VERSION















































;BEGIN DOOM VERSION

; Ryzen9 stil crashing after ~20 sec (only showing the UEFI Splash Screen)... (with ENABLE_EXCEPTION_CALLBACK 0), otherwise #GP:
;  GENERAL PROTECTION FAULT
;  VECTOR:     000000000000000D
;  ERROR CODE: 0000000000000000
;
;  EIP:        00000000B524B046     ; ~2.83 GiB
;  CS:         0000000000000038
;  EFLAGS:     0000000000010046
;
;  CR2:        0000000000000000
; Intel i5 PCs i tested work fine on the other hand...

; NOTE:
; then changed the dynamically allocated addresses of BOOT_INFO & Trampoline, to fixed around 196 MiB mark. #define UEFI_TRAMPOLINE_ADDRESS  0x0C400000ULL  // 196 MiB              · One 4 KiB page
;
; After that i still get the #GP BUT (!)
;
; ;  GENERAL PROTECTION FAULT
; ;  VECTOR:     000000000000000D
; ;  ERROR CODE: 0000000000000000
; ;
; ;  EIP:        000000000C400046   ; CRASHED inside the trampoline ! 100% confirmed        0x46 (offset) = 70 bytes
; ;  CS:         0000000000000038   ; interrupted execution context. It is not necessarily the selector loaded from your new GDT.
; ;  EFLAGS:     0000000000010046
; ;
; ;  CR2:        0000000000000000
; The crash is at the first far jump
; Your NASM listing says:
; asm
; 00000038  0F019368080000       lgdt [...]
; 0000003F  0F019BF0060000       lidt [...]
; 00000046  48FFAB78080000       o64 jmp far [...]
; Therefore:
;
; Confirmed
;  EIP = TRAMPOLINE_BASE + 0x46 points to the instruction:
;
;
; asm
; o64 jmp far [rbx + transition_far_pointer - transition_blob_start]
; It is not executing zero-filled data.


; ;transition.asm
;
; %define ENABLE_EXCEPTION_CALLBACK 1
;
; %macro DEBUG_DELAY 1
;     mov ecx, (%1 * 100)
;
; %%tick:
;     in al, 0x61
;     and al, 0xFC
;     out 0x61, al
;
;     mov al, 0xB0
;     out 0x43, al
;
;     mov ax, 11932
;     out 0x42, al
;     mov al, ah
;     out 0x42, al
;
;     in al, 0x61
;     and al, 0xFD
;     or al, 0x01
;     out 0x61, al
;
;     mov edx, 1000000
;
; %%wait:
;     in al, 0x61
;     test al, 0x20
;     jnz %%tick_done
;
;     dec edx
;     jnz %%wait
;     jmp %%done
;
; %%tick_done:
;     dec ecx
;     jnz %%tick
;
; %%done:
; %endmacro
;
;
; BITS 64
;
; SECTION .text
;
; global transition_blob_start
; global transition_blob_end
;
; global transition_gdt
; global transition_gdt_descriptor
;
; global transition_far_pointer
; global transition_paging_far_pointer
; global transition_paging_off
; global transition_protected_entry
;
; global transition_legacy_far_pointer
; global transition_legacy_entry
;
; global transition_idt64
; global transition_idtr64
; global transition_idt32
; global transition_idtr32
;
; global transition_exception_stub_offsets64
; global transition_exception_stub_offsets32
;
; global transition_exception_state
; global transition_exception_callback
;
; transition_blob_start:
;
;     cli
;     cld
;
;     call .get_runtime_base
;
; .get_runtime_base:
;     pop rbx
;     sub rbx, .get_runtime_base - transition_blob_start
;
; ;     mov ebp, ecx
; ;     mov edi, edx
; ;     mov esi, r8d
;     mov ebp, ecx        ; Kernel entry address
;     mov edi, edx        ; Permanent kernel stack top
;     mov esi, r8d        ; BOOT_INFO address
;     mov edx, r9d        ; Temporary transition stack top
;
;     ; Validate no addresses here: C must guarantee all arguments
;     ; and trampoline addresses are below 4 GiB.
;
;     ; Handle PCIDE before disabling paging.
;
;     o64 mov rax, cr4
;     test rax, (1 << 17)
;     jz .pcide_done
;
;     o64 mov rax, cr3
;     and rax, 0FFFFFFFFFFFFF000h
;     o64 mov cr3, rax
;
;     o64 mov rax, cr4
;     btr rax, 17
;     o64 mov cr4, rax
;
; .pcide_done:
;
;     ; Install temporary GDT and 64-bit IDT.
;
;     lgdt [rbx + transition_gdt_descriptor - transition_blob_start]
;     lidt [rbx + transition_idtr64 - transition_blob_start]
;
;     ; Enter 32-bit compatibility mode.
;     ;BEGIN CRASH  BUG
;     o64 jmp far [rbx + transition_far_pointer - transition_blob_start]
;     ;END CRASH
;
; BITS 32
;
; transition_protected_entry:
;
;     cli
;     cld
;
;     ; GDT:
;     ; 0x08 = 64-bit code
;     ; 0x10 = 32-bit code
;     ; 0x18 = 32-bit data
;
;     mov ax, 0x18
;
;     mov ds, ax
;     mov es, ax
;     mov fs, ax
;     mov gs, ax
;     mov ss, ax
;
;     ; IMPORTANT:
;     ; Do not install the temporary physical stack yet.
;     ;
;     ; Paging is still enabled here, and we cannot assume
;     ; that the physical stack address is identity-mapped.
;     ;
;     ; No PUSH, POP, CALL, RET or stack-dependent operations
;     ; are performed before paging is disabled.
;
;     ; Disable paging.
;
;     mov eax, cr0
;     btr eax, 31
;     mov cr0, eax
;
;     ; Explicit far transfer after CR0 modification.
;
;     jmp far [ebx + transition_paging_far_pointer - transition_blob_start]
;
; global transition_paging_off
;
; transition_paging_off:
;
;     cli
;     cld
;
;     ; ============================================
;     ; INSTALL TEMPORARY PHYSICAL STACK
;     ; ============================================
;
;     ; EDX contains the temporary physical stack top.
;     ;
;     ; Paging is now disabled, so linear addresses
;     ; correspond directly to physical addresses.
;
;     mov esp, edx
;
;     ; Maintain 16-byte alignment.
;
;     and esp, 0FFFFFFF0h
;
;     ; ============================================
;     ; INSTALL LEGACY 32-BIT IDT
;     ; ============================================
;
;     lidt [ebx + transition_idtr32 - transition_blob_start]
;
;     ; ============================================
;     ; CLEAR LONG MODE ENABLE
;     ; ============================================
;
;     mov ecx, 0C0000080h
;     rdmsr
;
;     btr eax, 8
;     wrmsr
;
;     ; ============================================
;     ; CLEAR LA57 AND PAE
;     ; ============================================
;
;     mov eax, cr4
;     btr eax, 12
;     btr eax, 5
;     mov cr4, eax
;
;     ; ============================================
;     ; ENTER LEGACY PROTECTED MODE
;     ; ============================================
;
;     jmp far [ebx + transition_legacy_far_pointer - transition_blob_start]
;
; ; transition_protected_entry:
; ;
; ;     cli
; ;     cld
; ;
; ;     ; GDT:
; ;     ; 0x08 = 64-bit code
; ;     ; 0x10 = 32-bit code
; ;     ; 0x18 = 32-bit data
; ;
; ;     mov ax, 0x18
; ;
; ;     mov ds, ax
; ;     mov es, ax
; ;     mov fs, ax
; ;     mov gs, ax
; ;     mov ss, ax
; ;
; ;     ; No PUSH, POP, CALL or RET before installing ESP.
; ;     ; SS now uses the 32-bit data descriptor.
; ;
; ;     ; Disable paging.
; ;
; ;     mov eax, cr0
; ;     btr eax, 31
; ;     mov cr0, eax
; ;
; ;     ; Explicit far transfer after CR0 modification.
; ;     ; Reload CS and continue at the runtime physical address.
; ;
; ;     jmp far [ebx + transition_paging_far_pointer - transition_blob_start]
;
;
; ; global transition_paging_off
; ;
; ; transition_paging_off:
; ;
; ;     cli
; ;     cld
; ;
; ;     ; Install legacy 32-bit IDT immediately.
; ;
; ;     lidt [ebx + transition_idtr32 - transition_blob_start]
; ;
; ;     ; Long mode is no longer active.
; ;     ; Clear Long Mode Enable.
; ;
; ;     mov ecx, 0C0000080h
; ;     rdmsr
; ;
; ;     btr eax, 8
; ;     wrmsr
; ;
; ;     ; Paging is disabled.
; ;     ; LA57 and PAE can now be cleared.
; ;
; ;     mov eax, cr4
; ;     btr eax, 12
; ;     btr eax, 5
; ;     mov cr4, eax
; ;
; ;     ; Explicit far transfer into legacy protected mode.
; ;
; ;     jmp far [ebx + transition_legacy_far_pointer - transition_blob_start]
;
;
; transition_legacy_entry:
;
;     cli
;     cld
;
;     ; Legacy 32-bit protected mode.
;
;     mov ax, 0x18
;
;     mov ds, ax
;     mov es, ax
;     mov fs, ax
;     mov gs, ax
;     mov ss, ax
;
;     lidt [ebx + transition_idtr32 - transition_blob_start]
;
;     ; Install the real 32-bit kernel stack.
;     ; Do not use the previous firmware stack.
;
;     mov esp, edi
;     and esp, 0FFFFFFF0h
;
;     ; BOOT_INFO in EAX.
;
;     mov eax, esi
;
;     ; Enter kernel.
;
;     jmp ebp
;
;
; transition_halt32:
;
;     cli
;     DEBUG_DELAY 2
;
;     lidt [ebx + transition_null_idtr - transition_blob_start]
;
;     int3
;
;
; BITS 64
;
; %macro EXCEPTION64_NO_ERROR 1
; global transition_exception64_%1
; transition_exception64_%1:
;     push qword 0
;     push qword %1
;     jmp transition_exception_common64
; %endmacro
;
; %macro EXCEPTION64_WITH_ERROR 1
; global transition_exception64_%1
; transition_exception64_%1:
;     push qword %1
;     jmp transition_exception_common64
; %endmacro
;
; %assign i 0
; %rep 32
;     %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
;         EXCEPTION64_WITH_ERROR i
;     %else
;         EXCEPTION64_NO_ERROR i
;     %endif
;     %assign i i+1
; %endrep
;
;
; transition_exception_common64:
;
;     cli
;     cld
;
;     mov rax, [rsp]
;     mov [rbx + transition_exception_state - transition_blob_start], rax
;
;     mov rax, [rsp + 8]
;     mov [rbx + transition_exception_state - transition_blob_start + 8], rax
;
;     mov rax, [rsp + 16]
;     mov [rbx + transition_exception_state - transition_blob_start + 16], rax
;
;     mov rax, [rsp + 24]
;     mov [rbx + transition_exception_state - transition_blob_start + 24], rax
;
;     mov rax, [rsp + 32]
;     mov [rbx + transition_exception_state - transition_blob_start + 32], rax
;
;     xor eax, eax
;     cmp qword [rbx + transition_exception_state - transition_blob_start], 14
;     jne .no_pf
;     mov rax, cr2
;
; .no_pf:
;     mov [rbx + transition_exception_state - transition_blob_start + 40], rax
;
; %if ENABLE_EXCEPTION_CALLBACK
;
;     mov rax, [rbx + transition_exception_callback - transition_blob_start]
;     test rax, rax
;     jz transition_exception_halt64
;
;     lea rcx, [rbx + transition_exception_state - transition_blob_start]
;     and rsp, -16
;     sub rsp, 32
;     call rax
;
; %endif
;
; transition_exception_halt64:
;
;     cli
;     DEBUG_DELAY 20
;
;     lidt [rbx + transition_null_idtr - transition_blob_start]
;
;     int3
;
;
; BITS 32
;
; %macro EXCEPTION32_NO_ERROR 1
; global transition_exception32_%1
; transition_exception32_%1:
;     push dword 0
;     push dword %1
;     jmp transition_exception_common32
; %endmacro
;
; %macro EXCEPTION32_WITH_ERROR 1
; global transition_exception32_%1
; transition_exception32_%1:
;     push dword %1
;     jmp transition_exception_common32
; %endmacro
;
; %assign i 0
; %rep 32
;     %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
;         EXCEPTION32_WITH_ERROR i
;     %else
;         EXCEPTION32_NO_ERROR i
;     %endif
;     %assign i i+1
; %endrep
;
;
; transition_exception_common32:
;
;     cli
;     cld
;
;     mov eax, [esp]
;     mov [ebx + transition_exception_state - transition_blob_start], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 4], 0
;
;     mov eax, [esp + 4]
;     mov [ebx + transition_exception_state - transition_blob_start + 8], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 12], 0
;
;     mov eax, [esp + 8]
;     mov [ebx + transition_exception_state - transition_blob_start + 16], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 20], 0
;
;     mov eax, [esp + 12]
;     mov [ebx + transition_exception_state - transition_blob_start + 24], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 28], 0
;
;     mov eax, [esp + 16]
;     mov [ebx + transition_exception_state - transition_blob_start + 32], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 36], 0
;
;     xor eax, eax
;     cmp dword [esp], 14
;     jne .no_pf
;     mov eax, cr2
;
; .no_pf:
;     mov [ebx + transition_exception_state - transition_blob_start + 40], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 44], 0
;
;
; transition_exception_halt32:
;
;     cli
;     DEBUG_DELAY 10
;
;     lidt [ebx + transition_null_idtr - transition_blob_start]
;
;     int3
;
;
; align 4
;
; transition_exception_stub_offsets64:
;
; %assign i 0
; %rep 32
;     dd transition_exception64_%+i - transition_blob_start
;     %assign i i+1
; %endrep
;
;
; align 4
;
; transition_exception_stub_offsets32:
;
; %assign i 0
; %rep 32
;     dd transition_exception32_%+i - transition_blob_start
;     %assign i i+1
; %endrep
;
;
; align 16
;
; transition_idt64:
;     times (32 * 16) db 0
;
; transition_idtr64:
;     dw (32 * 16) - 1
;     dq 0
;
;
; align 8
;
; transition_idt32:
;     times (32 * 8) db 0
;
; transition_idtr32:
;     dw (32 * 8) - 1
;     dd 0
;
;
; align 8
;
; transition_exception_vector:
;     dd 0
;
; transition_exception_error:
;     dd 0
;
;
; align 8
;
; transition_exception_state:
;     times 6 dq 0
;
;
; align 8
;
; transition_exception_callback:
;     dq 0
;
;
; align 8
;
; transition_gdt:
;     dq 0
;     dq 0x00AF9A000000FFFF
;     dq 0x00CF9A000000FFFF
;     dq 0x00CF92000000FFFF
;
;
; transition_gdt_descriptor:
;     dw 31
;     dq 0
;
;
; align 8
;
; transition_far_pointer:
;     dq 0
;     dw 0
;
;
; align 8
;
; transition_paging_far_pointer:
;     dd 0
;     dw 0
;
;
; align 8
;
; transition_legacy_far_pointer:
;     dd 0
;     dw 0
;
;
; align 8
;
; transition_null_idtr:
;     dw 0
;     dq 0
;
;
; transition_blob_end:
;
;
; ;END DOOM VERSION














; ;BEGIN OMEGA VERSION
;
; ; BUG TODO: crashes on my Ryzen9 5900X; works on several other (all Intel i5, DELL, Lenovo, HP, etc.) PCs and QEMU just fine?
;
; ; NOTE: If a transition trampoline works on some Intel platforms but crashes on a Ryzen 9, it is almost always due to
; ; microarchitectural serialization differences, aggressive instruction prefetching, or invalid stack/instruction pointer states the exact moment paging is disabled.
; ; AMD's Zen architecture features aggressive out-of-order execution and deep instruction prefetch queues. When you modify control registers (CR0 or EFER),
; ; the CPU's instruction pipeline must be completely flushed so that subsequent instructions are decoded under the new operating mode.
; ;
; ; The Problem: If you modify CR0 to disable paging and immediately follow it with instructions that rely on pre-fetched state or stale cache assumptions,
; ; AMD's core will often throw a General Protection Fault (#GP) or Triple Fault.
; ;
; ; The Fix: Immediately follow the MOV CR0 instruction with a serializing instruction or an immediate far jump (JMP FAR) to flush the instruction queue
; ; and force the CPU to reload its segment descriptor caches under 32-bit rules.
; ;
; ; Stack Width Mismatch (RSP vs. ESP)
; ; In 64-bit mode, the stack pointer is 64-bit (RSP). When transitioning down to a 32-bit environment with paging disabled, any push, pop, or call instruction
; ; executed before explicitly resetting ESP to a 32-bit-safe low memory address can corrupt high bits of the stack pointer or cause out-of-bounds memory writes on AMD's memory controller interface.
; ; Clear High Stack Bits: Explicitly zero out the upper 32 bits of RSP (or load a fresh 32-bit stack pointer via mov esp, [safe_address]) before dropping paging.
;
; ; TODO improve:
; ; GRUB's 32-bit transition
; ; GRUB doesn't simply disable paging and jump to the kernel.
; ;
; ; Its relocator has a dedicated transition stub, with explicit stages for:
; ;
; ; Reloading the GDT.
; ;
; ; Reloading segment registers.
; ;
; ; Disabling paging.
; ;
; ; Disabling AMD64 through EFER.
; ;
; ; Disabling PAE.
; ;
; ; Loading the target stack.
; ;
; ; Restoring the target general-purpose registers.
; ;
; ; Performing the final far jump.
;
; ; TODO Page-table preparation — the most important finding
; ; Investigate this first
; ; This is where I think GRUB has something particularly valuable for OMEGA.
; ;
; ; GRUB's x86-64 EFI relocator has dedicated page-table preparation code.
; ;
; ; It builds a temporary page-table hierarchy for the relocator, rather than blindly assuming the firmware's existing mappings will be sufficient.
;
; ; TODO Identity mapping verification -> implement similar like GRUB does it.
;
; ; NOTE: On some real hardware it hangs (i can see the splash screen; then crashes [on purpose, after a fixed delay]); it works on an older i5 Laptop thou; on QEMU it works fine.
;
; ;transition.asm
;
;
; %define ENABLE_EXCEPTION_CALLBACK 0 ; disabled on purpose! exception handler MUST NOT be used in this case!
;
;
; ; --------------------------
; ; BEGIN DEBUG CRASH TIMEOUT DELAY
; ; Works in BITS 32 and BITS 64.
; ;
; ; PIT channel 2, approximately 10 ms per tick.
; ; Includes a bounded polling timeout.
; ;
; ; DEBUG_DELAY 2  = approximately 2 seconds
; ; DEBUG_DELAY 10
; ; DEBUG_DELAY 20
; ; --------------------------
;
; %macro DEBUG_DELAY 1
;
;     mov ecx, (%1 * 100)
;
; %%tick:
;
;     ; Disable PIT channel 2 gate and speaker.
;
;     in al, 0x61
;     and al, 0xFC
;     out 0x61, al
;
;     ; PIT channel 2, mode 0, low/high byte, binary.
;
;     mov al, 0xB0
;     out 0x43, al
;
;     ; 11932 PIT clocks = approximately 10 ms.
;
;     mov ax, 11932
;     out 0x42, al
;     mov al, ah
;     out 0x42, al
;
;     ; Enable PIT channel 2 gate.
;     ; Speaker remains disabled.
;
;     in al, 0x61
;     and al, 0xFD
;     or al, 0x01
;     out 0x61, al
;
;     ; Bounded polling.
;     ; Never wait indefinitely for OUT2.
;
;     mov edx, 1000000
;
; %%wait:
;
;     in al, 0x61
;     test al, 0x20
;     jnz %%tick_done
;
;     dec edx
;     jnz %%wait
;
;     ; PIT timeout: abort the delay and continue
;     ; to the intentional crash.
;
;     jmp %%done
;
; %%tick_done:
;
;     dec ecx
;     jnz %%tick
;
; %%done:
;
; %endmacro
;
;
; ; --------------------------
; ; END DEBUG TRIPLE FAULT RESET
; ; --------------------------
;
;
; BITS 64
;
; SECTION .text
;
; global transition_blob_start
; global transition_blob_end
; global transition_gdt
; global transition_gdt_descriptor
; global transition_far_pointer
; global transition_protected_entry
; global transition_legacy_far_pointer
; global transition_legacy_entry
;
; global transition_idt64
; global transition_idtr64
; global transition_idt32
; global transition_idtr32
;
; global transition_exception_stub_offsets64
; global transition_exception_stub_offsets32
; global transition_exception_state
; global transition_exception_callback
;
; transition_blob_start:
;
;     cli
;     cld
;
;     ; Microsoft x64 ABI:
;     ; RCX = kernel address
;     ; RDX = stack top
;     ; R8  = BOOT_INFO address
;
;     call .get_runtime_base
;
; .get_runtime_base:
;     pop rbx
;     sub rbx, .get_runtime_base - transition_blob_start
;
;     ; Preserve arguments. All addresses must fit in 32 bits.
;
;     mov ebp, ecx
;     mov edi, edx
;     mov esi, r8d
;
;
;
;     ; We are in compatibility mode.
;     ; Handle PCIDE before disabling paging.
;
;     o64 mov rax, cr4
;     test rax, (1 << 17)
;     jz .pcide_done
;
;     ; Clear PCID bits while preserving the physical address.
;
;     o64 mov rax, cr3
;     and rax, 0FFFFFFFFFFFFF000h
;     o64 mov cr3, rax
;
;     o64 mov rax, cr4
;     btr rax, 17
;     o64 mov cr4, rax
;
; .pcide_done:
;
;
;
;
;     ; Install temporary GDT and 64-bit IDT.
;
;     lgdt [rbx + transition_gdt_descriptor - transition_blob_start]
;     lidt [rbx + transition_idtr64 - transition_blob_start]
;
;     ; Enter 32-bit compatibility mode.
;
;     ;jmp far [rbx + transition_far_pointer - transition_blob_start]
;     ;BEGIN CRASH BUG on some PCs (some work, some dont.)
;     o64 jmp far [rbx + transition_far_pointer - transition_blob_start] ;NOTE: attempts to change the CPU's code-segment context from 64-bit mode to 32-bit compatibility mode.
;     ;END CRASH
;
;
; ;     ;TEST determine whether execution successfully reaches the instruction immediately before the transition into 32-bit compatibility mode.
; ;
; ;     ; --------------------------------------------------------
; ;     ; NOTE DIAGNOSTIC: STOP BEFORE FAR JUMP; NOTE TEST disabled; result is in the comments below.
; ;     ; --------------------------------------------------------
; ;
; ;     cli
; ;     cld
; ;
; ;     ; Deliberately stop here.
; ;     ; CPU remains in 64-bit mode.
; ;     ; Paging remains enabled.
; ;     ; EFER.LME remains enabled.
; ;     ; CR0.PG remains enabled.
; ;
; ; .diagnostic_before_far_jump:
; ;
; ;     DEBUG_DELAY 40
; ;
; ;     ; Intentional diagnostic crash.
; ;
; ;     lidt [rbx + transition_null_idtr - transition_blob_start]
; ;
; ;     int3 ; NOTE: CPU raises #BP, but cannot deliver the exception through the null IDT -> triple fault and reset. Intentional here!
; ;
; ;     ;NOTE TEST-result:
; ;         CASE a)
; ;         Before far jump (40 sec)
; ;         CHECKPOINT: FAR JUMP NOT EXECUTED
; ;         The failure you are investigating is likely further along the transition path, or is triggered by executing the far jump itself.
; ;         The next investigation should examine:
; ;         transition_far_pointer.
; ;         Its selector (0x08).
; ;         Its 64-bit offset.
; ;         The GDT descriptor.
; ;         The destination's address mapping.
; ;
; ;         OR
; ;
; ;         CASE b)
; ;         64-bit exception (20 sec)
; ;         EXCEPTION: 64-BIT HANDLER ENTERED
; ;         That means something failed before the checkpoint.
; ;
; ;         Result:
; ;         It crashed after (i counted) 36 sec -> CASE a)
; ;     ;TEST
;
;
;
;
;
;
;
;
; BITS 32
;
; transition_protected_entry:
;
;     cli
;     cld
;
;     ; Temporary GDT:
;     ; 0x08 = 64-bit code
;     ; 0x10 = 32-bit code
;     ; 0x18 = 32-bit data
;
;     mov ax, 0x18
;
;     mov ds, ax
;     mov es, ax
;     mov fs, ax
;     mov gs, ax
;     mov ss, ax
;
;     ; Disable paging.
;
;     ; BUG? disabling paging while executing from your dynamically allocated trampoline. Before disabling paging, you should establish that the currently executing trampoline address is identity-mapped by the active UEFI page tables.
;
;     mov eax, cr0
;     btr eax, 31
;     mov cr0, eax
;
;     jmp short .paging_off
;
; .paging_off:
;
;     ; Immediately install the legacy 32-bit IDT.
;
;     lidt [ebx + transition_idtr32 - transition_blob_start]
;
;     ; Disable Long Mode Enable.
;
;     mov ecx, 0C0000080h
;     rdmsr
;
;     btr eax, 8
;     wrmsr
;
;     ; Disable LA57 and PAE.
;     ; Paging is already disabled.
;
;     mov eax, cr4
;     btr eax, 12
;     btr eax, 5
;     mov cr4, eax
;
;     ; Enter legacy 32-bit protected mode.
;
;     jmp far [ebx + transition_legacy_far_pointer - transition_blob_start]
;
;
; transition_legacy_entry:
;
;     cli
;     cld
;
;     ; We are now in legacy protected mode.
;     ; Install the actual 32-bit IDT here.
;
;     lidt [ebx + transition_idtr32 - transition_blob_start]
;
;     ; Install the kernel stack.
;
;     mov esp, edi
;     and esp, 0FFFFFFF0h
;
;     ; Pass BOOT_INFO in EAX.
;
;     mov eax, esi
;
;     ; Enter the flat kernel binary.
;
;     jmp ebp
;
;
; transition_halt32:
;
;     cli
;     DEBUG_DELAY 2
;
;     lidt [ebx + transition_null_idtr - transition_blob_start]
;
;     int3       ; Crash on purpose
;
;
;
; BITS 64
;
; %macro EXCEPTION64_NO_ERROR 1
; global transition_exception64_%1
; transition_exception64_%1:
;     push qword 0
;     push qword %1
;     jmp transition_exception_common64
; %endmacro
;
; %macro EXCEPTION64_WITH_ERROR 1
; global transition_exception64_%1
; transition_exception64_%1:
;     push qword %1
;     jmp transition_exception_common64
; %endmacro
;
; %assign i 0
; %rep 32
;     %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
;         EXCEPTION64_WITH_ERROR i
;     %else
;         EXCEPTION64_NO_ERROR i
;     %endif
;     %assign i i+1
; %endrep
;
; transition_exception_common64:
;
;     cli
;     cld
;
;     ; Store vector, error code, RIP, CS, and RFLAGS.
;     mov rax, [rsp]
;     mov [rbx + transition_exception_state - transition_blob_start], rax
;
;     mov rax, [rsp + 8]
;     mov [rbx + transition_exception_state - transition_blob_start + 8], rax
;
;     mov rax, [rsp + 16]
;     mov [rbx + transition_exception_state - transition_blob_start + 16], rax
;
;     mov rax, [rsp + 24]
;     mov [rbx + transition_exception_state - transition_blob_start + 24], rax
;
;     mov rax, [rsp + 32]
;     mov [rbx + transition_exception_state - transition_blob_start + 32], rax
;
;     xor eax, eax
;     cmp qword [rbx + transition_exception_state - transition_blob_start], 14
;     jne .no_pf
;     mov rax, cr2
; .no_pf:
;     mov [rbx + transition_exception_state - transition_blob_start + 40], rax
;
; %if ENABLE_EXCEPTION_CALLBACK
;     ; Call the optional diagnostic callback using the Microsoft x64 ABI.
;     mov rax, [rbx + transition_exception_callback - transition_blob_start]
;     test rax, rax
;     jz transition_exception_halt64
;
;     lea rcx, [rbx + transition_exception_state - transition_blob_start]
;     and rsp, -16
;     sub rsp, 32
;     call rax
; %endif
;
; transition_exception_halt64:
;
;     cli
;     DEBUG_DELAY 20
;
;     lidt [rbx + transition_null_idtr - transition_blob_start]
;
;     int3    ; CRASH on purpose
;
; ;NOTE: i intentional do NOT use "hlt", but prefer crashing (to count time)!
; ; transition_exception_halt64:
; ;
; ;     cli
; ;
; ; .halt:
; ;     hlt
; ;     jmp .halt
;
;
; BITS 32
;
; %macro EXCEPTION32_NO_ERROR 1
; global transition_exception32_%1
; transition_exception32_%1:
;     push dword 0
;     push dword %1
;     jmp transition_exception_common32
; %endmacro
;
; %macro EXCEPTION32_WITH_ERROR 1
; global transition_exception32_%1
; transition_exception32_%1:
;     push dword %1
;     jmp transition_exception_common32
; %endmacro
;
; %assign i 0
; %rep 32
;     %if i = 8 || i = 10 || i = 11 || i = 12 || i = 13 || i = 14 || i = 17 || i = 21 || i = 29 || i = 30
;         EXCEPTION32_WITH_ERROR i
;     %else
;         EXCEPTION32_NO_ERROR i
;     %endif
;     %assign i i+1
; %endrep
;
; transition_exception_common32:
;
;     cli
;     cld
;
;     mov eax, [esp]
;     mov [ebx + transition_exception_state - transition_blob_start], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 4], 0
;
;     mov eax, [esp + 4]
;     mov [ebx + transition_exception_state - transition_blob_start + 8], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 12], 0
;
;     mov eax, [esp + 8]
;     mov [ebx + transition_exception_state - transition_blob_start + 16], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 20], 0
;
;     mov eax, [esp + 12]
;     mov [ebx + transition_exception_state - transition_blob_start + 24], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 28], 0
;
;     mov eax, [esp + 16]
;     mov [ebx + transition_exception_state - transition_blob_start + 32], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 36], 0
;
;     xor eax, eax
;     cmp dword [esp], 14
;     jne .no_pf
;     mov eax, cr2
; .no_pf:
;     mov [ebx + transition_exception_state - transition_blob_start + 40], eax
;     mov dword [ebx + transition_exception_state - transition_blob_start + 44], 0
;
; transition_exception_halt32:
;
;     cli
;     DEBUG_DELAY 10
;
;     lidt [ebx + transition_null_idtr - transition_blob_start]
;
;     int3    ; This will crash on purpose with a Triple-fault reset! But i can count the time.
;
;
; align 4
;
; transition_exception_stub_offsets64:
; %assign i 0
; %rep 32
;     dd transition_exception64_%+i - transition_blob_start
;     %assign i i+1
; %endrep
;
; align 4
;
; transition_exception_stub_offsets32:
; %assign i 0
; %rep 32
;     dd transition_exception32_%+i - transition_blob_start
;     %assign i i+1
; %endrep
;
; align 16
;
; transition_idt64:
;     times (32 * 16) db 0
;
; transition_idtr64:
;     dw (32 * 16) - 1
;     dq 0
;
; align 8
;
; transition_idt32:
;     times (32 * 8) db 0
;
; transition_idtr32:
;     dw (32 * 8) - 1
;     dd 0
;
; align 8
;
; transition_exception_vector:
;     dd 0
;
; transition_exception_error:
;     dd 0
;
; align 8
;
; transition_exception_state:
;     times 6 dq 0
;
; align 8
;
; transition_exception_callback:
;     dq 0
;
; align 8
;
; transition_gdt:
;     dq 0
;     dq 0x00AF9A000000FFFF
;     dq 0x00CF9A000000FFFF
;     dq 0x00CF92000000FFFF
;
; transition_gdt_descriptor:
;     dw 31
;     dq 0
;
; transition_far_pointer:
;     dq 0
;     dw 0
;
; align 8
;
; transition_legacy_far_pointer:
;     dd 0
;     dw 0
;
; ;BEGIN triple-fault reset descriptor for  DEBUG CRASH TIMEOUT DELAY
;
; align 8
;
; transition_null_idtr:
;     dw 0
;     dq 0
;
; ;END triple-fault reset descriptor
;
; transition_blob_end:
;
; ; END
;
; ;END OMEGA VERSION
