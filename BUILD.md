# 🏗️ Building Penetrizzel 🚧

This document describes how to assemble and build [**Penetrizzel**](https://github.com/TrueArChanum/Penetrizzel), a retro-inspired TOY operating system.

Before building the kernel, a few external assets and repositories need to be assembled manually.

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

## 2. Obtain the External PNO Sources 🎁

The following three applications are maintained in separate repositories:

1. [**Clown.pno**](https://github.com/TrueArChanum/Clown.pno)
2. [**wurm.pno**](https://github.com/TrueArChanum/wurm.pno)
3. [**chess.pno**](https://github.com/TrueArChanum/chess.pno)

Download or clone the corresponding repositories and copy their contents into the main `Kernel/` directory.

After assembling everything, the relevant source files should be available inside the kernel directory.

## 3. Compile the PNO Applications 🖨️

Each of the three PNO applications must be compiled individually.

Compile:

- `clown.pno`    // lower case; not "Clown.pno" !
- `wurm.pno`
- `chess.pno`

Once compiled, copy the resulting `.pno` binaries into:

```
Kernel/PNO/
```

The resulting directory structure should look similar to this:

```
Kernel/
└── PNO/
    ├── clown.pno
    ├── wurm.pno
    └── chess.pno
```

## 4. Build and Run Penetrizzel ⚙️

Once all external assets have been assembled and the PNO applications have been compiled, the kernel is ready to build.

Run the build script from the project root directory.

### UEFI

```
./build uefi
```

### Legacy BIOS 

```
./build bios
```

The build script automatically builds the kernel and launches the resulting system using **QEMU**. 🦩

---

## Build Complete! 👏 🎂

That's it!

Penetrizzel should now boot in QEMU with the assembled applications and assets:

- **clownMDEmu** –> SEGA Genesis emulator
- **Hyper-Wurm** –> Ancient Arcade game
- **Twilight Chess** –> Chess with "Shining Force like" Pieces.

Enjoy exploring Penetrizzel!

> //NOTE: If u have the balls to boot Penetrizzel on real hardware and run into issues or Errors, pls let me know.


