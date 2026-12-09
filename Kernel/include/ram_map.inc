; ram_map.inc
;
; Part of Penetrizzel
; Copyright (c) 2026 ArChanum
;
; WARNING:
;   This file must mirror RAM_map.h exactly.
;
; Physical RAM layout used by the bootloader and kernel.

%ifndef RAM_MAP_INC
%define RAM_MAP_INC


; ============================================================
; Low memory
; ============================================================

%define RAM_MEMMAP_COUNT       0x00004FF0
%define RAM_MEMMAP_BUFFER      0x00005000
%define MEMMAP_ENTRY_SIZE      24

%define RAM_ROM_TEMP           0x00080000      ; 512 KiB
%define RAM_FRAMEBUFFER        0x000A0000      ; VGA framebuffer


; ============================================================
; Kernel
; ============================================================

%define RAM_KERNEL_LOAD        0x00100000      ; 1 MiB
%define RAM_KERNEL_MAX_END     0x00400000

; ============================================================
; Loaded ROM
; ============================================================

%define RAM_ROM_BASE           0x00400000      ; 4 MiB
%define RAM_ROM_MAX_SIZE       (6 * 1024 * 1024)

; ROM reserved range:
;
;   0x00400000 ─────────────── ROM start
;   0x00A00000 ─────────────── ROM end
;


; ============================================================
; DMA
; ============================================================

%define RAM_DMA_BASE           0x01000000      ; 16 MiB
%define RAM_DMA_SIZE           0x00400000      ; 4 MiB

; DMA reserved range:
;
;   0x01000000 ─────────────── DMA start
;   0x01400000 ─────────────── DMA end
;

%define RAM_ROM_BACKUP_BASE     0x00A00000
%define RAM_ROM_BACKUP_SIZE     RAM_ROM_MAX_SIZE

; ============================================================
; Pool
; ============================================================

%define RAM_POOL_BASE          0x01400000
%define RAM_POOL_SIZE          0x00400000

; ============================================================
; CPU stack
; ============================================================

%define RAM_STACK_BOTTOM       0x01800000      ; 24 MiB
%define RAM_STACK_TOP          0x02000000      ; 32 MiB
%define RAM_STACK_SIZE         (RAM_STACK_TOP - RAM_STACK_BOTTOM)

; Stack reserved range:
;
;   0x01800000 ─────────────── stack bottom
;   0x02000000 ─────────────── stack top
;
; ESP starts at RAM_STACK_TOP and grows downward.


; ============================================================
; Heap
; ============================================================

%define RAM_HEAP_START         0x02000000      ; 32 MiB
%define RAM_HEAP_SIZE          0x01000000      ; 16 MiB

; Heap reserved range:
;
;   0x02000000 ─────────────── heap start
;   0x03000000 ─────────────── heap end
;


; ============================================================
; Audio blob
; ============================================================

%define RAM_AUDIO_BASE         0x03000000      ; 48 MiB
%define RAM_AUDIO_MAX_SIZE     (80 * 1024 * 1024)

; Audio reserved range:
;
;   0x03000000 ─────────────── audio start
;   0x08000000 ─────────────── audio end
;
; Current blob: ~76 MiB.

; ============================================================

;HACK runtime RAM aliases WARNING: force-include kernel_ram_alias.h into kernel compiler configuration!
%define RAM_HEAP_START_FIXED  0x02000000
%define RAM_POOL_BASE_FIXED   0x01400000
%define RAM_ROM_BASE_FIXED    0x00400000
%define RAM_ROM_BACKUP_FIXED  0x00A00000
%define RAM_DMA_BASE_FIXED    0x01000000
%define RAM_AUDIO_BASE_FIXED  0x03000000


%endif

;END
