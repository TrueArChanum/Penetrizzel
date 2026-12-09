; disk_map.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

%ifndef DISK_MAP_INC
%define DISK_MAP_INC

%define DISK_KERNEL_LBA     10              ; kernel starts here
%define DISK_ROM_LBA        4096            ; the highest possible ROM start that fits a 6 MiB ROM into an 8 MiB image
%define KERNEL_MAX_END_LBA  DISK_ROM_LBA    ; leaves ~2 MiB for boot + kernel + unused space.

%define KERNEL_SECTORS      2048    ; 512 * 1024 = 512 KiB, kernel is now over 550 KiB
%define ROM_SECTORS         12288   ; 6 MiB ROM

%define DISK_AUDIO_LBA        (DISK_ROM_LBA + ROM_SECTORS)

; INT 13h AH=42 transfer size.
; Keep below 64 KiB boundary limitations of some BIOSes.
%define DISK_CHUNK_SECTORS    32
;%define DISK_CHUNK_SECTORS 128  ;TEST did not noticeable cut the boot-time...

%endif
