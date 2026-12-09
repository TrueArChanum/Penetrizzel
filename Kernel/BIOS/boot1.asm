; boot1.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

;                  Firmware
;                     │
;                     ▼
;         ┌───────────────────────┐
;         │ Stage 1 / boot sector │
;         │       512 bytes       │
;         └───────────┬───────────┘
;                     │ INT 13h
;                     ▼
;         ┌───────────────────────┐
;         │ Stage 2 bootloader    │
;         │                       │
;         │ - VGA Mode-X setup    │
;         │ - memory map          │
;         │ - kernel loading      │
;         │ - ROM loading         │
;         │ - GDT                 │
;         │ - protected mode      │
;         └───────────┬───────────┘
;                     │
;                     ▼
;         ┌───────────────────────┐
;         │ TOY OS kernel         │
;         └───────────────────────┘

;🟩 Assumes: CSM / Legacy Boot enabled

BITS 16
ORG 0x7C00

jmp short start
nop
times 33 db 0 ; Fake a minimal BPB padding area

; ============================================================

%include "boot.inc"

; ============================================================

;TODO Set CS:IP, Code Segment (CS) & Instruction Pointer (IP) ?

;TODO initialize all registers to 0? (not DL though!)

;TODO Maybe add a test condition if Protected Mode is already activated? (some BIOS might do this..?)

start:

    cli             ; Disable interrupts while changing stack
    xor ax, ax
    mov ss, ax
    mov sp, 0x7C00  ; Set stack safely below your bootloader
    sti             ; Re-enable interrupts

    ; Save BIOS boot drive
    mov ax, BOOT_DRIVE_SEG
    mov ds, ax
    mov [BOOT_DRIVE_OFF], dl

    ; DS = 0 for labels and DAP
    xor ax, ax
    mov ds, ax              ; DS = 0x0000

    ; load stage2
    mov ax, STAGE2_LOAD_SEG
    mov es, ax
    mov bx, STAGE2_LOAD_OFF

    ; restore boot drive into DL
    mov ax, BOOT_DRIVE_SEG
    mov ds, ax
    mov dl, [BOOT_DRIVE_OFF]

    ; back to DS = 0 for dap_stage1
    xor ax, ax
    mov ds, ax

    mov si, dap_stage1
    mov ah, 0x42
    int 0x13
    jc disk_error

    ; DS should be 0 again for labels
    xor ax, ax
    mov ds, ax

    mov si, msg_1
.print1:
    lodsb
    or al, al
    jz .after_msg1
    mov ah, 0x0E
    int 0x10
    jmp .print1

.after_msg1:
    mov si, msg_loaded_stage2
.print2:
    lodsb
    or al, al
    jz .newline1
    mov ah, 0x0E
    int 0x10
    jmp .print2

.newline1:
    mov ah, 0x0E
    mov al, 0x0D
    int 0x10
    mov al, 0x0A
    int 0x10

    ;call delay_1s ; TODO just a temporary TEST

    jmp STAGE2_LOAD_SEG:STAGE2_LOAD_OFF

dap_stage1:
    db 0x10
    db 0
    dw 5          ; WARNING Load 5 sectors = 2560 bytes NOTE: Keep an eye on boot2.bin size! Currently: 2422 bytes
    dw STAGE2_LOAD_OFF        ; offset
    dw STAGE2_LOAD_SEG        ; segment
    dd 1          ; LBA = 1 (boot2 at sector 1)
    dd 0

delay_1s:
    mov cx, 0x0FFF
    mov dx, 0x0FFF
.delay:
    dec dx
    jnz .delay
    dec cx
    jnz .delay
    ret

disk_error:     ; TODO refactor duplicated Code...
    mov si, msg
.print:
    lodsb
    or al, al
    jz .halt
    mov ah, 0x0E
    int 0x10
    jmp .print
.halt:
    cli
    hlt
    jmp .halt

; ============================================================

msg   db "Disk read error",0
msg_1 db "Stage 1 is running!",0
msg_loaded_stage2 db "Stage 2 loaded",0

times 510 - ($ - $$) db 0
dw 0xAA55

;END
