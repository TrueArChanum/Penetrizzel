;AUDIO_loading.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

;OLD
;%define AUDIO_SECTORS 155934    ; HACK until we get: %include "generated_audio_map.inc" from the Python Audio packer.
;BUG #define AUDIO_BLOB_SIZE 79838032u; 155934 × 512 = 79,838,208 bytes, but C code thinks the blob is: 79,838,032 bytes
;%define AUDIO_BLOB_SIZE   79838032 ;uncompressed size
;%define AUDIO_BLOB_SIZE   59761152 ;TEST
;%define AUDIO_SECTORS     ((AUDIO_BLOB_SIZE + 511) / 512)
;TODO 155934 sectors at 32 sectors/chunk → about 4,873 BIOS INT 13h calls -> SEND HELP!
;TEST with compression: twilight_chess.audio.lz4 is 59761152 bytes


%include "games/Twilight_Chess/generated_audio_map.inc"





; disk-loading code.

load_audio:

    mov ebp, DISK_AUDIO_LBA

    mov esi, RAM_AUDIO_BASE

    mov ecx, AUDIO_SECTORS

.next:

    test ecx, ecx
    jz .done

    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .chunk_ok

    mov eax, ecx

.chunk_ok:

    push ecx
    push esi

    mov ebx, RAM_ROM_TEMP
    mov ecx, eax

    call disk_read_lba

    pop esi
    pop ecx

    mov eax, DISK_CHUNK_SECTORS

    cmp ecx, eax
    jae .copy_size_ok

    mov eax, ecx

.copy_size_ok:

    mov edx, eax

    shl eax, 7

    mov ebx, eax

    mov edi, RAM_ROM_TEMP

.copy_loop:

    mov eax, [edi]
    mov [esi], eax

    add edi, 4
    add esi, 4

    dec ebx
    jnz .copy_loop

    add ebp, edx
    sub ecx, edx

    jmp .next

.done:

    ret

;END
