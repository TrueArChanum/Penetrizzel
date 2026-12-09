; boot.inc

; Part of Penetrizzel
; Copyright (c) 2026 ArChanum

%ifndef BOOT_INC
%define BOOT_INC

; ------------------------------------------------------------
; BIOS boot drive storage
; ------------------------------------------------------------

%define BOOT_DRIVE_PHYS     0x00000400
%define BOOT_DRIVE_SEG      (BOOT_DRIVE_PHYS >> 4)
%define BOOT_DRIVE_OFF      (BOOT_DRIVE_PHYS & 0xF)

; ------------------------------------------------------------
; Stage 2
; ------------------------------------------------------------

%define STAGE2_LOAD_PHYS    0x00008000
%define STAGE2_LOAD_SEG     (STAGE2_LOAD_PHYS >> 4)
%define STAGE2_LOAD_OFF     (STAGE2_LOAD_PHYS & 0xF)

%endif
