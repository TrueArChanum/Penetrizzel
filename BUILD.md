# 🏗️ Building Penetrizzel 🚧

This document describes how to assemble and build [**Penetrizzel**](https://github.com/TrueArChanum/Penetrizzel), a retro-inspired TOY operating system.

Before building the kernel, a few external assets and repositories need to be assembled manually.

---

## 0. Build Requirements 🛠️

# Currently supported and tested environment:

- Arch Linux 🧊

The build system uses Bash and GNU/Linux utilities.
It is designed around an Arch Linux toolchain.

> Windows is currently not natively supported (Skill issue).
> 🪟
> 
> Windows 11 users may try using WSL2 with an Arch Linux environment.
> 🦩
> 
> However, QEMU graphics/audio support and the required GUI integration must also be configured.
> 💩
> 
> Ubuntu and other Linux distributions may require modifications to build.sh, particularly because some GNU-EFI and OVMF paths are hardcoded.
> 🐧

# Required Packages (Arch Linux)

Install the required dependencies:

```
sudo pacman -S \
    mtools \
    dosfstools \
    parted \
    edk2-ovmf \
    qemu-system-x86 \
    gnu-efi \
    nasm \
    gcc \
    binutils
```

---

### Important! ⚠️

Create a new folder called "Penetrizzel" and put the "Kernel" folder inside it! Or rename "Penetrizzel-main" folder to just "Penetrizzel".
> ...ye...i forgot that... -.-

```
Penetrizzel/
└── Kernel/
```

## Example Layout:
<img width="1173" height="511" alt="File_Layout" src="https://github.com/user-attachments/assets/4bb9e746-d916-4987-85bc-0fef9622f445" />

---

## 1. Download the Audio Blob 🎼
> //NOTE: it is used for Twilight_Chess only

Navigate to the [Penetrizzel Releases](https://github.com/TrueArChanum/Penetrizzel/releases) section.

Download the following asset:

- `twilight_chess.audio.lz4`

Copy the file into:

```
Kernel/games/Twilight_Chess/
```

The resulting directory should contain:

```
Kernel/
└── games/
    └── Twilight_Chess/
        └── twilight_chess.audio.lz4
```

### Credits (twilight_chess.audio.lz4) ❤️‍🔥

- [CREDITS.txt](https://github.com/TrueArChanum/chess.pno/blob/main/games/Twilight_Chess/CREDITS.txt)

---

## 2. Obtain the External PNO Sources 🎁

The following three applications are maintained in separate repositories:

1. [**Clown.pno**](https://github.com/TrueArChanum/Clown.pno)
2. [**wurm.pno**](https://github.com/TrueArChanum/wurm.pno)
3. [**chess.pno**](https://github.com/TrueArChanum/chess.pno)

Download or clone the corresponding repositories and copy their contents into the main `Kernel/` directory.

After assembling everything, the relevant source files should be available inside the kernel directory.

---

## 3. Compile the PNO Applications 🖨️

Each of the three PNO applications must be compiled individually.

Compile:

- `clown.pno`    // lower case; not "Clown.pno" !
- `wurm.pno`
- `chess.pno`

> //NOTE: Do not forget to make all scripts executable!

Once compiled, copy the resulting `.pno` binaries into:

```
Kernel/PNO/
```

> //NOTE: U might need to create the "PNO" folder!

The resulting directory structure should look similar to this:

```
Kernel/
└── PNO/
    ├── clown.pno
    ├── wurm.pno
    └── chess.pno
```

---

### 4. Prepare the Genesis ROM 🎮
The build script also requires the Genesis ROM image.

Make sure the following file exists:

```
Kernel/
└── ROM/
    └── ROM.bin
```

The ROM must not be empty and must have an even file size.

🍔 Get the FAT_TOFU ROM here: [ROM.bin](ROM.bin)

---

## 5. Build and Run Penetrizzel ⚙️

Once all external assets have been assembled and the PNO applications have been compiled, the kernel is ready to build.

```
Penetrizzel/
└── Kernel/
    ├── build.sh
    ├── linker.ld
    ├── kernel.c
    ├── (...more...)
    │
    ├── PNO/
    │   ├── clown.pno
    │   ├── wurm.pno
    │   └── chess.pno
    │
    ├── ROM/
    │   └── ROM.bin
    │
    └── games/
        └── Twilight_Chess/
            └── twilight_chess.audio.lz4
```

Open a terminal in the repository root and enter the Kernel directory:

```
cd Kernel
```

### UEFI

```
./build.sh uefi
```

### Legacy BIOS 

```
./build.sh bios
```

The build script automatically builds the kernel and launches the resulting system using **QEMU**. 🦩

> //NOTE: The build script cleans previous object files and generated build artifacts before starting a new build.

---

## Build Complete! 👏 🎂

That's it!

Penetrizzel should now boot in QEMU with the assembled applications and assets:

- **clownMDEmu** –> SEGA Genesis emulator
- **Hyper-Wurm** –> Ancient Arcade game
- **Twilight Chess** –> Chess with "Shining Force like" Pieces.

Enjoy exploring Penetrizzel!

> //NOTE: If u have the balls to boot Penetrizzel on real hardware and run into issues or Errors, pls let me know.

⛧ Best regards,

ArChanum
