;memory_map.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

; E820 memory map buffer
%define MEMMAP_COUNT_PHYS RAM_MEMMAP_COUNT
%define MEMMAP_BUF_PHYS   RAM_MEMMAP_BUFFER

; Convert physical addresses to segment:offset
%define MEMMAP_COUNT_SEG  (MEMMAP_COUNT_PHYS >> 4)
%define MEMMAP_COUNT_OFF  (MEMMAP_COUNT_PHYS & 0xF)

%define MEMMAP_BUF_SEG    (MEMMAP_BUF_PHYS >> 4)
%define MEMMAP_BUF_OFF    (MEMMAP_BUF_PHYS & 0xF)

get_memory_map:

    ; count = 0
    mov ax, MEMMAP_COUNT_SEG
    mov es, ax
    mov di, MEMMAP_COUNT_OFF
    mov word [es:di],0


    xor ebx, ebx          ; continuation token
    xor si, si            ; entry index


.e820_next:

    ; ES:DI points to next entry
    mov ax, MEMMAP_BUF_SEG
    mov es, ax

    mov di, MEMMAP_BUF_OFF

    xor dx, dx
    mov ax, MEMMAP_ENTRY_SIZE
    mul si

    add di, ax


    mov eax,0xE820
    mov edx,0x534D4150          ; SMAP signature
    mov ecx,MEMMAP_ENTRY_SIZE


    int 0x15

    jc .done


    cmp eax,0x534D4150
    jne .done


    ; count++

    mov ax,MEMMAP_COUNT_SEG
    mov es,ax
    mov di,MEMMAP_COUNT_OFF

    mov ax,[es:di]
    inc ax
    mov [es:di],ax


    inc si


    test ebx,ebx
    jnz .e820_next


.done:
    ret
