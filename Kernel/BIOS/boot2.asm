; boot2.asm

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; WARNING: If boot2.bin grows, update the stage-2 sector count (dw 5) in boot1.asm accordingly.

BITS 16

%include "boot.inc"
%include "disk_map.inc"
%include "ram_map.inc"

ORG STAGE2_LOAD_PHYS

%define KERNEL_LOADING_ENABLED 1
%define ROM_LOADING_ENABLED    0    ;TODO old loading technique;
%define AUDIO_BLOB_ENABLED     0    ;same

stage2_entry:

    cli

    xor ax, ax
    mov ds, ax
    mov ss, ax
    mov sp, 7C00h

    sti

    ; Restore BIOS boot drive.

    mov ax, BOOT_DRIVE_SEG
    mov es, ax
    mov dl, [es:BOOT_DRIVE_OFF]

    ; Clear text screen.

    mov ax, 0600h
    mov bh, 07h
    xor cx, cx
    mov dx, 184Fh
    int 10h

    mov si, msg_2
    call print_string

    ; Initialize VGA.

    mov ax, 0013h           ; 📺 start VGA mode,...
    int 10h                 ; // ? VGA even needed anymore ?

    call vga_mode_x_320x240 ; 🖥️ ...then Mode-X

    call boot_splash_init   ; 💦

    ; Obtain BIOS memory map.

    call get_memory_map

    ; Load kernel.

%if KERNEL_LOADING_ENABLED
    call load_kernel
%endif

%if ROM_LOADING_ENABLED
    call load_rom
%endif

%if AUDIO_BLOB_ENABLED
    call load_audio ; NOTE this adds +8 sec. kernel boot loading time; doing ~5000 of BIOS INT 13h disk
%endif

    jmp enter_pm


; ============================================================
; Kernel loader
; ============================================================

load_kernel:

    mov ebp, DISK_KERNEL_LBA
    mov esi, RAM_KERNEL_LOAD
    mov ecx, KERNEL_SECTORS

.next:

    test ecx, ecx
    jz .done

    ; Determine chunk size.

    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .chunk_ok

    mov eax, ecx

.chunk_ok:

    push ecx
    push esi

    ; Read disk chunk into temporary low memory.


;NOTE     %define RAM_ROM_TEMP 0x00080000
;         %define DISK_CHUNK_SECTORS 32
;         32×512=16384 bytes=16 KiB
;         0x80000–0x83FFF
;
;         0x00000–0x003FF
;         Interrupt Vector Table
;
;         0x00400–0x004FF
;         BIOS Data Area
;
;         0x00500–0x7FFFF
;         Conventional memory, maybe better use this here ❕ ... or use E820 mem map.
;
;         0x80000–0x9FFFF
;         Upper conventional memory, ...if available ⁉️
;
;         0xA0000–0xBFFFF
;         VGA / video memory
;
;         0xC0000–0xFFFFF
;         BIOS ROM / option ROMs
;
;         TODO: RAM_ROM_TEMP
;         Obtain the E820 memory map.
;         Validate the entire 16 KiB range.
;         Check that it does not overlap any bootloader-owned memory.
;         Use it only if validated.
;         Otherwise, choose another suitable low-memory region.
;         If no suitable region exists, report a boot error

    mov ebx, RAM_ROM_TEMP   ; 🥄 This BIOS spoon protocol is painfully slow 🐢! TODO BUG? 0x00080000; is this memory area even "free to use" -> BIOS/Firmware stuff?
    mov ecx, eax

    call disk_read_lba

    pop esi
    pop ecx

    ; Determine transferred sector count.

    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .copy_size_ok

    mov eax, ecx

.copy_size_ok:

    mov edx, eax

    ; Convert sectors to dwords.

    shl eax, 7
    mov ebx, eax

    ; Copy temporary buffer to kernel destination.

    mov edi, RAM_ROM_TEMP

.copy_loop:

    mov eax, [edi]
    mov [esi], eax

    add edi, 4
    add esi, 4

    dec ebx
    jnz .copy_loop

    ; Advance disk LBA.

    add ebp, edx

    ; Reduce remaining sectors.

    sub ecx, edx

    jmp .next

.done:

    ret


; ============================================================
; Additional loaders
; ============================================================

%include "ROM_loading.inc"
%include "AUDIO_loading.inc"


; ============================================================
; Enter protected mode
; ============================================================

enter_pm:

    cli
    cld

    ; DS is still zero.

    lgdt [gdt_descriptor]

    mov eax, cr0
    or eax, 1
    mov cr0, eax

    jmp CODE_SEL:pm_entry


; ============================================================
; BIOS text output
; ============================================================

print_string:

.print:

    lodsb
    or al, al
    jz .done

    mov ah, 0x0E
    int 10h

    jmp .print

.done:

    ret


; ============================================================
; Messages
; ============================================================

msg_2:
    db "Stage 2 is running!",0

msg_disk:
    db "Disk read error",0


; ============================================================
; Memory map
; ============================================================

%include "memory_map.inc"


; ============================================================
; VGA
; ============================================================

%include "VGA_Mode_X.inc"
%include "boot_splash.inc"


; ============================================================
; 32-bit protected mode
; ============================================================

BITS 32

pm_entry:

    cli
    cld

    ; Initialize flat data segments.

    mov ax, DATA_SEL

    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Install kernel stack.

    ;mov esp, RAM_STACK_TOP      ; BUG?  redundant cause shared entry does it again.

    ; BIOS does not provide BOOT_INFO.
    ; EAX = 0 identifies the BIOS boot path.

    xor eax, eax

    ; Enter common kernel entry.

    mov ebx, RAM_KERNEL_LOAD
    jmp ebx


; ============================================================
; GDT
; ============================================================

ALIGN 8

gdt_start:

    dq 0
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF

gdt_end:

gdt_descriptor:

    dw gdt_end - gdt_start - 1
    dd gdt_start

CODE_SEL equ 0x08
DATA_SEL equ 0x10

; ============================================================
; END
; ============================================================
