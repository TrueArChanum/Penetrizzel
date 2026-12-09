#!/bin/bash
set -e

# WARNING:
# Use at ur own risk. The author takes no responsibility for
# data loss, corrupted disk images, or any damage caused by using
# these scripts. Always keep backups of ur original images.

# NOTE release is the default build type.
#
# ./build.sh bios
# ./build.sh uefi
#
# ./build.sh release bios
# ./build.sh release uefi
#
# ./build.sh debug bios
# ./build.sh debug uefi

CC=gcc
LD=ld
OBJCOPY=objcopy

# TODO UEFI

EFI_CC=gcc
EFI_LD=ld
EFI_OBJCOPY=objcopy

EFI_INCLUDE=/usr/include/efi
EFI_LIB=/usr/lib
EFI_CRT=/usr/lib/crt0-efi-x86_64.o

# NOTE: Arch Linux dependencies
# sudo pacman -S \
#     mtools \
#     dosfstools \
#     parted \
#     edk2-ovmf \
#     qemu-system-x86 \
#     gnu-efi \
#     nasm \
#     gcc \
#     binutils

# ============================================================
# SOURCE DIRECTORIES
# ============================================================

BIOS_DIR="BIOS"
UEFI_DIR="UEFI"
INCLUDE_DIR="include"

# ============================================================

# 🎼

# 0 = fallback audio, 1 = load audio blob
AUDIO_BLOB_ENABLED=1

# 🙉 NOTE: also toggle AUDIO_BLOB_ENABLED inside boot2.asm accordingly! ## OLD REMOVE !

if [[ "$AUDIO_BLOB_ENABLED" != "0" && "$AUDIO_BLOB_ENABLED" != "1" ]]; then
    echo "[ERROR] AUDIO_BLOB_ENABLED must be 0 or 1"
    exit 1
fi

if [ "$AUDIO_BLOB_ENABLED" -eq 1 ]; then
    echo "AUDIO_BLOB enabled"
else
    echo "AUDIO_BLOB disabled"
fi

# ============================================================
# BUILD ARGUMENTS
# ============================================================

# release = default

BUILD_TYPE=release
BOOT_MODE=""

if [[ $# -eq 1 ]]; then

    case "$1" in
        debug|release)
            BUILD_TYPE="$1"
            echo "[ERROR] Missing boot mode: bios or uefi"
            exit 1
            ;;
        bios|uefi)
            BOOT_MODE="$1"
            ;;
        *)
            echo "Usage: $0 [debug|release] [bios|uefi]"
            echo "       $0 [bios|uefi]"
            exit 1
            ;;
    esac

elif [[ $# -eq 2 ]]; then

    BUILD_TYPE="$1"
    BOOT_MODE="$2"

else

    echo "Usage: $0 [debug|release] [bios|uefi]"
    echo "       $0 [bios|uefi]"
    exit 1

fi

if [[ "$BUILD_TYPE" != "debug" && "$BUILD_TYPE" != "release" ]]; then
    echo "[ERROR] Invalid build type: $BUILD_TYPE"
    exit 1
fi

if [[ "$BOOT_MODE" != "bios" && "$BOOT_MODE" != "uefi" ]]; then
    echo "[ERROR] Invalid boot mode: $BOOT_MODE"
    exit 1
fi

BUILD_BIOS=0
BUILD_UEFI=0

case "$BOOT_MODE" in
    bios) BUILD_BIOS=1 ;;
    uefi) BUILD_UEFI=1 ;;
esac

echo "[BUILD] $BUILD_TYPE"
echo "[BOOT] $BOOT_MODE"

# ============================================================
# COMPILER FLAGS
# ============================================================

if [ "$BUILD_TYPE" = "debug" ]; then

    echo "[BUILD] DEBUG"

    CFLAGS="
    -std=c99
    -ffreestanding
    -fno-stack-protector
    -fno-pic
    -fno-pie
    -fno-builtin
    -fno-exceptions
    -fno-asynchronous-unwind-tables
    -fno-omit-frame-pointer
    -m32
    -Og
    -g
    -Wall
    -Wextra
    -DNDEBUG
    -Wshadow
    -fanalyzer
    -Wnull-dereference
    -Wlogical-op
    -Wduplicated-branches
    -Wdouble-promotion
    -Wmissing-declarations
    -Wmissing-prototypes
    -Wstrict-prototypes
    -Wpedantic
    "

elif [ "$BUILD_TYPE" = "release" ]; then

    echo "[BUILD] RELEASE"

    CFLAGS="
    -std=c99
    -ffreestanding
    -fno-stack-protector
    -fno-pic
    -fno-pie
    -fno-builtin
    -fno-exceptions
    -fno-asynchronous-unwind-tables
    -fomit-frame-pointer
    -m32
    -march=i686
    -mtune=generic
    -mno-mmx
    -mno-sse
    -mno-sse2
    -mno-avx
    -mno-avx2
    -mno-avx512f
    -fno-tree-vectorize
    -O3
    -DNDEBUG
    "

fi


# ============================================================
# DISK LAYOUT
# ============================================================

# BIOS kernel location.
# DO NOT use this location for the UEFI GPT image.
DISK_KERNEL_LBA=10
KERNEL_OFFSET=$((DISK_KERNEL_LBA * 512))

# Audio
DISK_AUDIO_LBA=16384    # Audio: legacy position, immediately after the kernel region
AUDIO_FILE="games/Twilight_Chess/twilight_chess.audio.lz4"

AUDIO_FILE_SIZE=0
AUDIO_SECTORS=0
AUDIO_END_LBA=$DISK_AUDIO_LBA

ROM_FILE_SIZE=0
ROM_FILE="ROM/ROM.bin"

# ------------------------------------------------------------
# Validate ROM
# ------------------------------------------------------------

if [ ! -f "$ROM_FILE" ]; then
    echo "[ERROR] ROM.bin not found: $ROM_FILE"
    exit 1
fi

ROM_FILE_SIZE=$(stat -c%s "$ROM_FILE")

if [ "$ROM_FILE_SIZE" -le 0 ]; then
    echo "[ERROR] ROM.bin is empty"
    exit 1
fi

if [ $((ROM_FILE_SIZE % 2)) -ne 0 ]; then
    echo "[ERROR] Genesis ROM size must be even"
    exit 1
fi

echo "[ROM] Detected $ROM_FILE_SIZE bytes"

# ------------------------------------------------------------
# Validate audio
# ------------------------------------------------------------

AUDIO_REQUIRED=0

if [ "$BUILD_UEFI" -eq 1 ]; then
    AUDIO_REQUIRED=1
elif [ "$AUDIO_BLOB_ENABLED" -eq 1 ]; then
    AUDIO_REQUIRED=1
fi

if [ "$AUDIO_REQUIRED" -eq 1 ]; then

    if [ ! -f "$AUDIO_FILE" ]; then
        echo "[ERROR] Audio file not found: $AUDIO_FILE"
        exit 1
    fi

    AUDIO_FILE_SIZE=$(stat -c%s "$AUDIO_FILE")

    if [ "$AUDIO_FILE_SIZE" -le 0 ]; then
        echo "[ERROR] Audio file is empty"
        exit 1
    fi

    AUDIO_SECTORS=$(( (AUDIO_FILE_SIZE + 511) / 512 ))
    AUDIO_END_LBA=$((DISK_AUDIO_LBA + AUDIO_SECTORS))

else

    echo "[AUDIO] blob disabled; using fallback audio"

fi


# ============================================================
# Shared layout BIOS and UEFI
# ============================================================

    DISK_KERNEL_LBA=10
    KERNEL_OFFSET=$((DISK_KERNEL_LBA * 512))

    FAS_START_MIB=65
    FAS_END_MIB=75
    FAS_START_LBA=$((FAS_START_MIB * 2048))
    FAS_REGION_SECTORS=$(((FAS_END_MIB - FAS_START_MIB) * 2048))

    PNO_WURM_FILE="PNO/wurm.pno"
    PNO_CLOWN_FILE="PNO/clown.pno"
    PNO_CHESS_FILE="PNO/chess.pno"

    PNO_WURM_START_LBA=$((75 * 2048))
    PNO_CLOWN_START_LBA=$((76 * 2048))
    PNO_CHESS_START_LBA=$((83 * 2048))

    PNO_SLOT_SECTORS=2048

    ROM_FILE="ROM/ROM.bin"
    #ROM_FILE="emulator/rom/ROM.bin"
    ROM_START_MIB=77
    ROM_END_MIB=83
    DISK_ROM_LBA=$((ROM_START_MIB * 2048))
    ROM_SECTORS=$(((ROM_END_MIB - ROM_START_MIB) * 2048))
    ROM_SIZE=$((ROM_SECTORS * 512))
    ROM_OFFSET=$((DISK_ROM_LBA * 512))

    ROM_START_LBA=$((ROM_START_MIB * 2048))
    ROM_REGION_SECTORS=$(((ROM_END_MIB - ROM_START_MIB) * 2048))

    AUDIO_FILE="games/Twilight_Chess/twilight_chess.audio.lz4"

# validate all assets
for file in \
    "$PNO_WURM_FILE" \
    "$PNO_CLOWN_FILE" \
    "$PNO_CHESS_FILE" \
    "$ROM_FILE"
do
    if [ ! -s "$file" ]; then
        echo "[ERROR] Missing or empty asset: $file"
        exit 1
    fi
done

    PNO_WURM_SIZE=$(stat -c%s "$PNO_WURM_FILE")
    PNO_CLOWN_SIZE=$(stat -c%s "$PNO_CLOWN_FILE")
    ROM_FILE_SIZE=$(stat -c%s "$ROM_FILE")
    PNO_CHESS_SIZE=$(stat -c%s "$PNO_CHESS_FILE")

if [ "$PNO_CHESS_SIZE" -gt "$((PNO_SLOT_SECTORS * 512))" ]; then
    echo "[ERROR] Chess PNO exceeds its 1 MiB slot"
    exit 1
fi

if [ "$PNO_WURM_SIZE" -gt "$((PNO_SLOT_SECTORS * 512))" ] ||
   [ "$PNO_CLOWN_SIZE" -gt "$((PNO_SLOT_SECTORS * 512))" ]; then
    echo "[ERROR] PNO exceeds its 1 MiB slot"
    exit 1
fi

if [ "$ROM_FILE_SIZE" -gt "$ROM_SIZE" ]; then
    echo "[ERROR] ROM exceeds its 6 MiB region"
    exit 1
fi

if [ $((ROM_FILE_SIZE % 2)) -ne 0 ]; then
    echo "[ERROR] Genesis ROM size must be even"
    exit 1
fi


# ------------------------------------------------------------
# BIOS disk size
# ------------------------------------------------------------

DISK_SIZE_MIB=84

if [ "$AUDIO_BLOB_ENABLED" -eq 1 ]; then
    AUDIO_END_LBA=$((DISK_AUDIO_LBA + AUDIO_SECTORS))
    AUDIO_END_BYTES=$((AUDIO_END_LBA * 512))

    REQUIRED_MIB=$(((AUDIO_END_BYTES + 1048575) / 1048576))

    if [ "$REQUIRED_MIB" -gt "$DISK_SIZE_MIB" ]; then
        DISK_SIZE_MIB=$REQUIRED_MIB
    fi
fi

DISK_SIZE=$((DISK_SIZE_MIB * 1048576))

KERNEL_MAX_SIZE=$((FAS_START_LBA * 512 - KERNEL_OFFSET))

# ============================================================
# CLEANUP
# ============================================================

PROJECT_NAME="Penetrizzel/Kernel"

# 🔨 Guard 🛡️
if [ "$(basename "$PWD")" != "Kernel" ] ||
   [ "$(basename "$(dirname "$PWD")")" != "Penetrizzel" ]; then
    echo "[ERROR] Refusing to clean: not in Penetrizzel/Kernel/"
    exit 1
fi

# 🪓 Guard 🛡️
if [ ! -f "./build.sh" ] || [ ! -f "./linker.ld" ]; then
    echo "[ERROR] Refusing to clean: this does not look like the Penetrizzel kernel directory."
    exit 1
fi

echo "[CLEAN] removing old objects"

# BEGIN CLEANUP ###

find . -name "*.o" -type f -delete

rm -f \
    kernel.elf \
    kernel.bin \
    kernel.map \
    boot1.bin \
    boot2.bin \
    disk.img \
    uefi.img


rm -rf UEFI/build


# END CLEANUP ###

# ============================================================
# 1. COMMON KERNEL
# ============================================================

echo
echo "[KERNEL] Building common kernel"

echo "[ASM] assembling kernel support"

nasm -I "$INCLUDE_DIR/" -f elf32 entry.asm -o entry.o
nasm -f elf32 cpu.asm         -o cpu.o
nasm -f elf32 irq.asm         -o irq.o
nasm -f elf32 kernel_gdt.asm  -o kernel_gdt.o
nasm -f elf32 SIMD_SSE2.asm   -o SIMD_SSE2.o
nasm -f elf32 CPU_ID.asm      -o CPU_ID.o
nasm -f elf32 ksetjmp.asm     -o ksetjmp.o
nasm -f elf32 CPU_XSTATE.asm  -o CPU_XSTATE.o
nasm -f elf32 SIMD_AVX2.asm   -o SIMD_AVX2.o

echo "[CC] compiling C sources"

CFILES=$(find . \
    -name "*.c" \
    ! -path "./UEFI/*" \
    ! -path "./BIOS/*" \
    ! -path "./games/*" \
    ! -path "./emulator/*")

####

if [ "$AUDIO_REQUIRED" -eq 1 ]; then
    echo "[CC] compiling kernel-owned audio blob support"

    for file in \
        games/Twilight_Chess/pzaudio_blob.c \
        games/Twilight_Chess/pzaudio_lz4.c
    do
        if [ ! -f "$file" ]; then
            echo "[ERROR] Missing audio source: $file"
            exit 1
        fi

        echo "  $file"

        $CC \
            $CFLAGS \
            -include kernel_ram_alias.h \
            -DROM_FILE_SIZE_BYTES="${ROM_FILE_SIZE}" \
            -I. \
            -Iinclude \
            -Igames/Twilight_Chess \
            -c "$file" \
            -o "${file%.c}.o"
    done
fi

####

# WARNING: kernel_ram_alias.h is force-included

while IFS= read -r file; do

    echo "  $file"

    obj="${file%.c}.o"

    $CC \
        $CFLAGS \
        -include kernel_ram_alias.h \
        -DROM_FILE_SIZE_BYTES="${ROM_FILE_SIZE}" \
        -I. \
        -Iinclude \
        -Iemulator/frontend \
        -Igames/Twilight_Chess \
        -Igames/Hyper_Wurm \
        -Iemulator \
        -Iemulator/clownmdemu-core/source \
        -Iemulator/clownmdemu-core/libraries \
        -Iemulator/clownmdemu-core/libraries/clown68000/source \
        -Iemulator/clownmdemu-core/libraries/clownz80/source \
        -c "$file" \
        -o "$obj"

done <<< "$CFILES"

echo
echo "[LD] collecting objects"

OBJS=$(find . \
    -name "*.o" \
    ! -path "./UEFI/*" \
    ! -path "./BIOS/*" \
    ! -path "./games/*" \
    ! -path "./emulator/*" \
    -print)

if [ "$AUDIO_REQUIRED" -eq 1 ]; then
    OBJS="$OBJS games/Twilight_Chess/pzaudio_blob.o games/Twilight_Chess/pzaudio_lz4.o"
fi

# Linker invocation
$LD \
    -m elf_i386 \
    -T linker.ld \
    -Map=kernel.map \
    -nostdlib \
    -o kernel.elf \
    $OBJS


# ============================================================
# STRIP RELEASE ELF
# ============================================================

if [ "$BUILD_TYPE" = "release" ]; then

    echo
    echo "[STRIP] stripping kernel.elf"

    strip --strip-all kernel.elf

fi


echo
echo "[BIN] creating flat kernel"

$OBJCOPY \
    -O binary \
    kernel.elf \
    kernel.bin


# ============================================================
# 2. BIOS IMAGE
# ============================================================

if [ "$BUILD_BIOS" -eq 1 ]; then

    echo
    echo "[BIOS] Building BIOS image"

    echo "[ASM] assembling boot code"

    nasm \
    -I "$BIOS_DIR/" \
    -I "$INCLUDE_DIR/" \
    -f bin "$BIOS_DIR/boot1.asm" \
    -o boot1.bin

    nasm \
    -I "$BIOS_DIR/" \
    -I "$INCLUDE_DIR/" \
    -f bin "$BIOS_DIR/boot2.asm" \
    -o boot2.bin

    # Size checks

    BOOT1_SIZE=$(stat -c%s boot1.bin)
    BOOT2_SIZE=$(stat -c%s boot2.bin)
    KERNEL_SIZE=$(stat -c%s kernel.bin)

    # Stage 2 must fit into the sectors loaded by stage 1.
    BOOT2_MAX_SIZE=$((5 * 512))

    if [ "$BOOT2_SIZE" -gt "$BOOT2_MAX_SIZE" ]; then
        echo
        echo "[ERROR] boot2.bin exceeds stage-1 loading capacity!"
        echo "        boot2:   $BOOT2_SIZE bytes"
        echo "        maximum: $BOOT2_MAX_SIZE bytes"
        exit 1
    fi

    echo
    echo "sizes:"
    echo "boot1:  $BOOT1_SIZE bytes"
    echo "boot2:  $BOOT2_SIZE bytes"
    echo "kernel: $KERNEL_SIZE bytes"
    echo "ROM:    $ROM_FILE_SIZE bytes"

    echo
    echo "Layout:"
    echo "kernel offset:     $KERNEL_OFFSET bytes"
    echo "ROM offset:        $ROM_OFFSET bytes"
    echo "max kernel size:   $KERNEL_MAX_SIZE bytes"
    echo "ROM size:          $ROM_SIZE bytes"

    # Kernel must end before ROM begins.
    if [ "$KERNEL_SIZE" -gt "$KERNEL_MAX_SIZE" ]; then
        echo
        echo "ERROR: kernel.bin is too large!"
        echo "       kernel: $KERNEL_SIZE bytes"
        echo "       maximum: $KERNEL_MAX_SIZE bytes"
        echo "       ROM starts at: $ROM_OFFSET bytes"
        exit 1
    fi

    # ROM & Audio must fit inside the disk image.
    ROM_END=$((ROM_OFFSET + ROM_FILE_SIZE))
    AUDIO_OFFSET=$((DISK_AUDIO_LBA * 512))
    AUDIO_END=$((AUDIO_OFFSET + AUDIO_FILE_SIZE))

    if [ "$ROM_END" -gt "$DISK_SIZE" ]; then
        echo
        echo "ERROR: ROM does not fit in disk image!"
        echo "       ROM end:  $ROM_END bytes"
        echo "       disk:     $DISK_SIZE bytes"
        exit 1
    fi

    if [ "$AUDIO_END" -gt "$DISK_SIZE" ]; then
        echo
        echo "ERROR: audio does not fit in disk image!"
        echo "       audio end: $AUDIO_END bytes"
        echo "       disk:      $DISK_SIZE bytes"
        exit 1
    fi

    echo
    echo "[IMG] creating disk image"

    dd if=/dev/zero \
       of=disk.img \
       bs=1M \
       count="$DISK_SIZE_MIB"

    echo
    echo "[IMG] writing boot sectors"

    dd if=boot1.bin \
       of=disk.img \
       conv=notrunc \
       bs=512 \
       seek=0

    dd if=boot2.bin \
       of=disk.img \
       conv=notrunc \
       bs=512 \
       seek=1

    echo
    echo "[IMG] writing kernel"

    dd if=kernel.bin \
       of=disk.img \
       conv=notrunc \
       bs=512 \
       seek="$DISK_KERNEL_LBA"

    echo
    echo "[IMG] Writing raw PNO assets"

    dd if="$PNO_WURM_FILE" \
    of=disk.img \
    conv=notrunc \
    bs=512 \
    seek="$PNO_WURM_START_LBA"

    dd if="$PNO_CLOWN_FILE" \
    of=disk.img \
    conv=notrunc \
    bs=512 \
    seek="$PNO_CLOWN_START_LBA"

    dd if="$PNO_CHESS_FILE" \
    of=disk.img \
    conv=notrunc \
    bs=512 \
    seek="$PNO_CHESS_START_LBA"

    echo
    echo "[IMG] Writing raw Genesis ROM"

    dd if="$ROM_FILE" \
    of=disk.img \
    conv=notrunc \
    bs=512 \
    seek="$DISK_ROM_LBA"

    echo "[IMG] Hyper-Wurm: LBA $PNO_WURM_START_LBA"
    echo "[IMG] clownMDEmu: LBA $PNO_CLOWN_START_LBA"
    echo "[IMG] Genesis ROM: LBA $DISK_ROM_LBA"



    if [ "$AUDIO_BLOB_ENABLED" -eq 1 ]; then

        echo "[IMG] writing audio"

        dd if="$AUDIO_FILE" \
           of=disk.img \
           conv=notrunc \
           bs=512 \
           seek="$DISK_AUDIO_LBA"

        echo
        echo "Audio:"
        echo "  file:       $AUDIO_FILE"
        echo "  bytes:      $AUDIO_FILE_SIZE"
        echo "  sectors:    $AUDIO_SECTORS"
        echo "  start LBA:  $DISK_AUDIO_LBA"
        echo "  end LBA:    $AUDIO_END_LBA"

    else

        echo "[IMG] audio blob disabled"

    fi

fi

# ============================================================
# 3. UEFI IMAGE
# ============================================================

if [ "$BUILD_UEFI" -eq 1 ]; then

    echo
    echo "[UEFI] Building BOOTX64.EFI"

    EFI_CC=gcc
    EFI_LD=ld
    EFI_OBJCOPY=objcopy

    EFI_INCLUDE=/usr/include/efi
    EFI_LIB=/usr/lib
    EFI_CRT="$EFI_LIB/crt0-efi-x86_64.o"
    EFI_LDS="$EFI_LIB/elf_x86_64_efi.lds"

    mkdir -p UEFI/build

    # Check GNU-EFI installation

    for file in \
        "$EFI_INCLUDE/efi.h" \
        "$EFI_INCLUDE/efilib.h" \
        "$EFI_CRT" \
        "$EFI_LDS" \
        "$EFI_LIB/libefi.a" \
        "$EFI_LIB/libgnuefi.a"
    do
        if [ ! -f "$file" ]; then
            echo "[ERROR] Missing GNU-EFI dependency: $file"
            exit 1
        fi
    done

    echo "[UEFI] Assembling transition"

    nasm -f elf64 \
        UEFI/transition.asm \
        -o UEFI/build/transition.o

    echo "[UEFI] Compiling BOOTX64.c"

    $EFI_CC \
        -std=gnu11 \
        -I"$EFI_INCLUDE" \
        -I"$EFI_INCLUDE/x86_64" \
        -IUEFI \
        -fpic \
        -fshort-wchar \
        -fno-stack-protector \
        -fno-stack-check \
        -fno-asynchronous-unwind-tables \
        -fno-unwind-tables \
        -ffreestanding \
        -mno-red-zone \
        -maccumulate-outgoing-args \
        -DEFI_FUNCTION_WRAPPER \
        -Wall \
        -Wextra \
        -c UEFI/BOOTX64.c \
        -o UEFI/build/BOOTX64.o

        echo "[UEFI] Compiling font.c"

    $EFI_CC \
        -std=gnu11 \
        -I"$EFI_INCLUDE" \
        -I"$EFI_INCLUDE/x86_64" \
        -I. \
        -fpic \
        -fshort-wchar \
        -fno-stack-protector \
        -fno-stack-check \
        -fno-asynchronous-unwind-tables \
        -fno-unwind-tables \
        -ffreestanding \
        -mno-red-zone \
        -maccumulate-outgoing-args \
        -DEFI_FUNCTION_WRAPPER \
        -Wall \
        -Wextra \
        -c font.c \
        -o UEFI/build/font.o

    echo "[UEFI] Linking ELF"

    $EFI_LD \
        -nostdlib \
        -znocombreloc \
        -z defs \
        -T "$EFI_LDS" \
        -shared \
        -Bsymbolic \
        "$EFI_CRT" \
        UEFI/build/BOOTX64.o \
        UEFI/build/transition.o \
        UEFI/build/font.o \
        -L"$EFI_LIB" \
        -lefi \
        -lgnuefi \
        -o UEFI/build/BOOTX64.so

    echo "[UEFI] Converting to PE32+"

    $EFI_OBJCOPY \
        -I elf64-x86-64 \
        -j .text \
        -j .sdata \
        -j .data \
        -j .rodata \
        -j .dynamic \
        -j .dynsym \
        -j .rel \
        -j .rela \
        -j .reloc \
        --output-target=efi-app-x86_64 \
        UEFI/build/BOOTX64.so \
        UEFI/build/BOOTX64.EFI

    echo "[UEFI] Validating output"

    file UEFI/build/BOOTX64.EFI
    objdump -p UEFI/build/BOOTX64.EFI

    echo "[UEFI] BOOTX64.EFI built successfully"


    # ============================================================
    # UEFI DISK IMAGE (67 MiB)
    # ============================================================

    UEFI_IMG="uefi.img"

    UEFI_SIZE_MIB=84

    ESP_START_MIB=1
    ESP_END_MIB=65

    UEFI_SIZE=$((UEFI_SIZE_MIB * 1024 * 1024))

    ESP_START_LBA=$((ESP_START_MIB * 2048))
    FAS_START_LBA=$((FAS_START_MIB * 2048))
    FAS_REGION_SECTORS=$(((FAS_END_MIB - FAS_START_MIB) * 2048))

    UEFI_OFFSET=$((ESP_START_LBA * 512))
    ESP_SIZE_BYTES=$(((ESP_END_MIB - ESP_START_MIB) * 1024 * 1024))

    if [ "$FAS_START_LBA" -ne 133120 ]; then
        echo "[ERROR] Unexpected FAS start LBA"
        exit 1
    fi

    if [ "$FAS_REGION_SECTORS" -ne 20480 ]; then
        echo "[ERROR] FAS region size does not match kernel configuration"
        exit 1
    fi

    truncate -s "$UEFI_SIZE" "$UEFI_IMG"

    parted -s "$UEFI_IMG" mklabel gpt

    parted -s "$UEFI_IMG" mkpart ESP fat32 \
        "${ESP_START_MIB}MiB" "${ESP_END_MIB}MiB"

    parted -s "$UEFI_IMG" set 1 esp on

    parted -s "$UEFI_IMG" mkpart FAS \
        "${FAS_START_MIB}MiB" "${FAS_END_MIB}MiB"

    echo "[UEFI] Writing raw PNO assets"

    dd if="$PNO_WURM_FILE" of="$UEFI_IMG" \
        bs=512 seek="$PNO_WURM_START_LBA" \
        conv=notrunc

    dd if="$PNO_CLOWN_FILE" of="$UEFI_IMG" \
        bs=512 seek="$PNO_CLOWN_START_LBA" \
        conv=notrunc

    dd if="$PNO_CHESS_FILE" \
        of="$UEFI_IMG" \
        bs=512 \
        seek="$PNO_CHESS_START_LBA" \
        conv=notrunc

    echo "[UEFI] Hyper-Wurm: $PNO_WURM_SIZE bytes, LBA $PNO_WURM_START_LBA"
    echo "[UEFI] clownMDEmu: $PNO_CLOWN_SIZE bytes, LBA $PNO_CLOWN_START_LBA"

    echo
    echo "[UEFI] Disk layout"

    parted -s "$UEFI_IMG" unit s print

    echo
    echo "[UEFI] Formatting FAT32"

    mformat \
        -i "$UEFI_IMG@@$UEFI_OFFSET" \
        -F \
        -c 1 \
        -T "$((ESP_SIZE_BYTES / 512))" \
        ::


    # EFI directories.
    mmd -i "$UEFI_IMG@@$UEFI_OFFSET" ::/EFI
    mmd -i "$UEFI_IMG@@$UEFI_OFFSET" ::/EFI/BOOT

    # ============================================================
    # COPY EFI FILES
    # ============================================================

    echo
    echo "[UEFI] Copying boot files"

    mcopy -i "$UEFI_IMG@@$UEFI_OFFSET" \
        UEFI/build/BOOTX64.EFI \
        ::/EFI/BOOT/BOOTX64.EFI

    mcopy -i "$UEFI_IMG@@$UEFI_OFFSET" \
        kernel.bin \
        ::/kernel.bin

    echo
    echo "[UEFI] Writing raw ROM"

    dd if="$ROM_FILE" \
        of="$UEFI_IMG" \
        bs=512 \
        seek="$ROM_START_LBA" \
        conv=notrunc

    echo "[UEFI] ROM: $ROM_FILE_SIZE bytes, LBA $ROM_START_LBA"

    if [ "$ROM_FILE_SIZE" -gt "$((ROM_REGION_SECTORS * 512))" ]; then
    echo "[ERROR] ROM exceeds reserved UEFI raw region"
    exit 1
    fi


    # ============================================================
    # WRITE RAW AUDIO BLOB
    # ============================================================

    if [ "$AUDIO_REQUIRED" -eq 1 ]; then

        echo
        echo "[UEFI] Writing raw audio blob"

        dd if="$AUDIO_FILE" \
            of="$UEFI_IMG" \
            bs=512 \
            seek="$DISK_AUDIO_LBA" \
            conv=notrunc

        echo "[UEFI] Audio: $AUDIO_FILE_SIZE bytes, LBA $DISK_AUDIO_LBA"

        AUDIO_END_LBA=$((DISK_AUDIO_LBA + AUDIO_SECTORS))

        if [ "$AUDIO_END_LBA" -gt "$((UEFI_SIZE / 512))" ]; then
            echo "[ERROR] Audio exceeds UEFI disk image"
            exit 1
        fi

    fi


    # ============================================================
    # VERIFY
    # ============================================================

    echo
    echo "[UEFI] Verifying FAT32"

    mdir -i "$UEFI_IMG@@$UEFI_OFFSET" ::/
    mdir -i "$UEFI_IMG@@$UEFI_OFFSET" ::/EFI/BOOT

    echo
    echo "[UEFI] Final image"

    stat -c '%n: %s bytes' "$UEFI_IMG"

    echo
    echo "[UEFI] FAS START LBA: $FAS_START_LBA"

fi

# ============================================================
# BUILD INFORMATION
# ============================================================

echo
echo "[ELF] section sizes"
readelf -S kernel.elf

echo
echo "[ELF] load segments"
readelf -l kernel.elf

if [ "$BUILD_TYPE" = "debug" ]; then

    echo
    echo "[ELF] important symbols"
    nm -n kernel.elf | grep -E '__text_|__rodata_|__data_|__bss_|kernel_end'

    echo
    echo "[BSS] largest symbols"
    nm -S --size-sort -n kernel.elf |
        grep ' [Bb] ' |
        sort -k2,2nr |
        tail -3

    echo
    echo "[DATA] largest data symbols"
    nm -S --size-sort -n kernel.elf |
        grep ' [Dd] ' |
        tail -3

    echo
    echo "[ALL] largest kernel symbols"
    nm -S --size-sort -n kernel.elf |
        grep -v ' U ' |
        tail -3

else

    echo
    echo "[ELF] Symbols stripped (release build)"

fi

# ============================================================
# QEMU TEST
# ============================================================

echo "[QEMU] booting Kernel"
echo

# ============================================================
# BIOS TEST
# ============================================================

if [ "$BUILD_BIOS" -eq 1 ]; then

    echo "[QEMU] Booting BIOS"

    qemu-system-i386 \
        -cpu max \
        -m 128M \
        -display sdl,gl=on \
        -audiodev sdl,id=snd0 \
        -machine pcspk-audiodev=snd0 \
        -audiodev pa,id=audio0 \
        -device ich9-intel-hda \
        -device hda-duplex,audiodev=audio0 \
        -device qemu-xhci,id=xhci \
        -drive if=none,id=usbdisk,format=raw,file=disk.img \
        -device usb-storage,bus=xhci.0,drive=usbdisk,bootindex=1

fi


# ============================================================
# UEFI TEST
# ============================================================

if [ "$BUILD_UEFI" -eq 1 ]; then

    echo "[QEMU] Booting UEFI"


    qemu-system-x86_64 \
        -machine q35,pcspk-audiodev=snd0 \
        -cpu max,+mtrr \
        -m 256M \
        -display sdl,gl=on \
        -audiodev sdl,id=snd0 \
        -audiodev pa,id=audio0 \
        -device ich9-intel-hda \
        -device hda-duplex,audiodev=audio0 \
        -bios /usr/share/edk2/x64/OVMF.4m.fd \
        -fw_cfg name=opt/ovmf/X-PciMmio64Mb,string=0 \
        -device qemu-xhci,id=xhci \
        -drive if=none,id=usbdisk,format=raw,file=uefi.img \
        -device usb-storage,bus=xhci.0,drive=usbdisk,bootindex=1

fi

# END of build.sh


