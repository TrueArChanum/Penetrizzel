;ROM_loading.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

load_rom:

    mov ebp, DISK_ROM_LBA   ; current LBA

    mov esi, RAM_ROM_BASE   ; HACK NOTE: current destination is 32-bit (RAM_ROM_BASE 0x00400000)
    ;HACK NOTE: ndisasm -b 16 boot2.bin
    ;000000C5  66BE00000001      mov esi,0x1000000
    ;...
    ;0000011A  67668B07          mov eax,[edi]
    ;0000011E  67668906          mov [esi],eax
    ;66 = operand-size override → use 32-bit registers (EAX, ESI, EDI)
    ;67 = address-size override → use 32-bit addressing
    ;While still in "default = 16-bit" real mode, the CPU is executing instructions like
    ;mov [esi], eax
    ;using a 32-bit effective address.
    ;ESI contains:
    ;0x00400000
    ;and the CPU is using that value.

    mov ecx, ROM_SECTORS    ; remaining sectors

.next:

    test ecx, ecx
    jz .done

    ; choose chunk size
    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .chunk_ok

    mov eax, ecx

.chunk_ok:

    ; save remaining sectors + destination
    push ecx
    push esi

    ; read chunk into temp buffer
    mov ebx, RAM_ROM_TEMP
    mov ecx, eax

    call disk_read_lba

    ; restore destination + remaining sectors

    pop esi
    pop ecx

    ; determine actual copy size
    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .copy_size_ok

    mov eax, ecx

.copy_size_ok:

    ; EAX = sectors in this chunk
    mov edx, eax            ; save sector count

    shl eax, 9              ; sectors -> bytes

    mov ebx, eax
    shr ebx, 2              ; dword count

    ; destination / source
    mov edi, RAM_ROM_TEMP

.copy_loop:

    mov eax, [edi]
    mov [esi], eax

    add edi, 4
    add esi, 4

    dec ebx
    jnz .copy_loop

    ; advance disk position
    add ebp, edx

    ; advance remaining sectors
    sub ecx, edx

    ; ESI already points at the next destination
    ; because it was advanced during the copy.

    jmp .next

.done:

    ret

disk_read_lba:

    push ecx
    push ebx
    push edi

    ; sector count
    mov word [dap_chunk.count],cx

    ; buffer physical -> segment:offset
    mov eax,ebx

    shr eax,4
    mov word [dap_chunk.segment],ax


    mov eax,ebx

    and eax,0xF
    mov word [dap_chunk.offset],ax

    ; LBA
    mov dword [dap_chunk.lba],ebp
    mov dword [dap_chunk.lba+4],0

    ; BIOS drive
    mov ax,BOOT_DRIVE_SEG
    mov es,ax

    mov dl,[es:BOOT_DRIVE_OFF]

    ; DAP is below 64K, DS=0
    push ds

    xor ax,ax
    mov ds,ax

    mov si,dap_chunk

    mov ah,42h
    int 13h

    pop ds

    jc disk_error

    pop edi
    pop ebx
    pop ecx

    ret

disk_error:
    mov ax, 0x0003
    int 0x10
    mov si, msg_disk
.de:
    lodsb
    or al, al
    jz .halt
    mov ah, 0x0E
    int 0x10
    jmp .de
.halt:
    cli
    hlt
    jmp .halt

load_chunks:

.next:

    cmp ecx,0
    je .done

    ; choose chunk size
    mov eax,DISK_CHUNK_SECTORS

    cmp ecx,eax
    jae .size_ok

    mov eax,ecx

.size_ok:

    mov word [dap_chunk.count],ax

    ; physical address -> segment:offset
    mov eax,ebx
    shr eax,4
    mov word [dap_chunk.segment],ax

    mov eax,ebx
    and eax,0xF
    mov word [dap_chunk.offset],ax

    ; LBA
    mov dword [dap_chunk.lba],edi
    mov dword [dap_chunk.lba+4],0

    ; save our variables
    push ebx
    push ecx
    push edi

    ; restore boot drive
    mov ax,BOOT_DRIVE_SEG
    mov es,ax
    mov dl,[es:BOOT_DRIVE_OFF]

    mov si,dap_chunk
    mov ah,42h
    int 13h

    jc disk_error

    ; restore
    pop edi
    pop ecx
    pop ebx

    ; advance
    movzx eax,word [dap_chunk.count]

    sub ecx,eax

    add edi,eax

    shl eax,9
    add ebx,eax

    jmp .next

.done:
    ret

; ============================================================

dap_chunk:
    db 0x10
    db 0
.count:
    dw 0
.offset:
    dw 0
.segment:
    dw 0
.lba:
    dq 0

;END ===========================================================

