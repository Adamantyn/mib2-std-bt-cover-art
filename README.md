# MIB2 Standard Bluetooth Cover Art

**Bluetooth cover art** for the **MIB2 Standard** head unit (*TechniSat MST2*, PQ): the phone's album cover on the
Bluetooth music screen. The factory software has no such function.

Two tools, both run on the unit from an SD card through the MIB STD2 Toolbox. One patches the Bluetooth module,
the other patches three files on the unit and adds a fall back block to the unit's start script. Every result below carries a status tag; read the tags before you trust a row.

**Not affiliated with Volkswagen AG, the Volkswagen Group, TechniSat or Alps. You apply all of this at your own risk.** See [Safety](#safety).

## Overview

- **One entry for both (Unit: ran on a US PQ 0478 nav unit with a D408 module and on a 0605 unit with a C300 module):** `toolbox_btcover.sh` runs the files tool, then the module tool, and asks for ONE restart. Put the contents of `files_tool/` and `module_tool/` and `toolbox_btcover.sh` at the card's root. Second run after the restart makes the screen part permanent and leaves the module alone. `MODULE=no` leaves the module out, `MODE=undo` puts everything back. The module part starts only when every file of the files part checked good.
- **Two tools:** `module_tool/` changes the program inside the Bluetooth module, `files_tool/` changes the screen, the receiver and the skin on the unit. Both are needed for a cover to show.
- **Order:** module first, files second.
- **No factory files:** nothing from the unit's software is in this repository. The tools change the files your own unit already has, from small patch files that hold only this project's bytes and check values.
- **Exact match or nothing:** the module program, the adapter program and the skin must be exactly the ones a patch file was made for; otherwise that part is skipped or refused and nothing of it is changed. The screen part has no patch file: the tool reads your screen file and stops, writing nothing, when it does not find what it expects.
- **Undo:** each tool has its own. The screen part also restores itself after failed starts.
- **Phone:** it must offer the cover over Bluetooth (AVRCP 1.6 cover art). Seen working: Android with Spotify.

## Acronyms & definitions

- **MIB2 Standard / MST2** – the TechniSat-built head unit (Composition Media, Discover Media), not the Harman MIB2 High.
- **PQ / ZR** – vehicle platform variants of the unit software.
- **nav / no nav** – unit with navigation (package folder `cpu`) or without it (package folder `cpuplus`). Their files differ.
- **UGZZF** – the Alps Bluetooth module on the unit's main board. Whether a given module also has Wi-Fi does not matter for the cover.
- **Toolbox** – the MIB STD2 Toolbox. Its entry `Tools -> Run toolbox.sh` runs the file `toolbox.sh` from the root of the card.
- **Receiver** – this project's code added to the unit's wireless adapter program; it takes the picture from the module.
- **Skin / view file** – `viewhandler.zip`, the screen layouts of a skin.
- **Patch file** – `.btp` (unit files) or `.covp` (module program): changed bytes plus check values, no factory content.

## Cover art on one screen

```plaintext
phone  --AVRCP cover art-->  Bluetooth module (patched program)
                                  |  own frames 0x21f0..0x21f3
                                  v
                             wireless adapter program (receiver added)
                                  |  writes /tmp/btcover.jpg  (memory, one picture, overwritten per track)
                                  v
                             Bluetooth music screen (patched screen file)
                                  |
                                  v
                             cover fills its square (patched skin)
```

| Part | Tool | What is changed | Goes back by |
|---|---|---|---|
| Module program | module tool | about 2 KB added to the UGZZF program | module undo |
| Screen | files tool | a patched copy; the factory screen file stays | restart counter, or files undo |
| Start script | files tool | a short block that picks the patched screen copy and counts the starts (`/tsd/bin/system/startup`; old one kept beside it) | files undo |
| Receiver | files tool | the wireless adapter program | files undo |
| Full square (`SQUARE=no` leaves it out) | files tool | two or three views in the skin | files undo |

Three things that trip people up:

1. **Run the files tool twice.** The second run, after a good restart, makes the files part permanent. Without it the unit returns to the factory screen at the 4th start, and the saved receiver and view files come back with it (this second part: installed and confirmed on a US PQ 0478 and a 0605 unit; the 4th-start restore itself is **Desk**, emulator pass on 0605 software only, it has not happened on a real unit).
2. **The restart counter covers the screen file only.** Not the receiver, the skin, the start script or the module.
3. **The module write takes 10 to 14 minutes.** Power and card stay in until it says FINISHED.

## Status tags

| Tag | Meaning |
|---|---|
| **Unit** | Ran on a real unit and worked. |
| **Built** | Made from the update package; the unit tool reproduces the result on a computer. Never started a unit. Treat it as a lead, not a fact. |
| **Desk** | Passed against an emulator or a rehearsal folder only. |
| **None** | No patch file exists. |

Tags apply per part, so a version with one **Unit** row can still have an untested part.

## Supported unit software

| Unit software | Screen | Receiver | Full square |
|---|---|---|---|
| US PQ 0478 (3G0919360JP), nav | **Unit** | **Unit** | **Unit** (skin1), made by the tool on the unit |
| US PQ 0605, no nav | **Unit** | **Built** | **Built** (skin1); the file is byte for byte one that ran on this unit |
| EU PQ 0478 (3G0919360JL), nav | **Built** | **Built** | **Built** (skin1, skin4) |
| EU PQ 0480 (3G0919360QT), nav | **Built** | **Built** | **Built** (skin1, skin4) |
| EU PQ 0604, nav | **Built** | **Built** | **Built** (skin1, skin4) |
| EU PQ 0480 (3G0919360QT), no nav | **Built** | **Built** | **Built** (skin1, skin4) |
| EU PQ 0478 (3G0919360JL), no nav | **Built**, moved form | **Built** | **Built** (skin1, skin4) |
| EU PQ 0604, no nav | **Built**, moved form | **Built** | **Built** (skin1, skin4) |

**Moved form:** the screen patch needs 928 bytes of free room behind `MIBHMI.jxe` inside the screen file. Where there is
less (EU 0478 and 0604 no nav: 288 and 744 bytes), the tool moves the files behind it up by 64 KB. This form started
the screen program in an emulator (made from the 0605 file); it has never run on a unit.

**Full square, what happened and what changed.** The first version of this tool put the three changed entries of the
skin's `viewhandler.zip` back unpacked ("stored"). A US PQ 0478 unit did not start with that file (stuck on the start
picture) and had to be recovered with an emergency update that put the factory view file back. The same form had
started in an emulator made from the 0605 software, so an emulator pass on one version says nothing about another.
The tool now packs the changed entries again exactly as the unit's own file has them (zlib 1.3.1 built into the tool,
level 9, same header, sizes in the record behind the data). For US PQ 0478 and 0605 the file it makes is byte for
byte the full-square file that ran on those units before (made on a PC then); the tool checks that by sha256 and writes
nothing otherwise. The EU files have the same form but have never run on a unit. If you ran the first version with
the full square: run `MODE=undo` of this version; it knows only the factory file and the new file, so put the factory
view file back by your own means if it says the file is not known. Keep a recovery way ready for the first start.

Other versions: the screen step may still fit; receiver and full square are skipped until a patch file is made (`src/`).

## Supported Bluetooth modules

| Hardware type (as the module reports it) | Firmware | Date | State |
|---|---|---|---|
| 0x101A | D408 | 2015-05-15 | **Unit** |
| 0x1A1A | C300 | 2017-03-28 | **Unit** |
| 0x1A1A | C194 | 2016-04-25 | **None** |
| 0x101A | D366 | 2014-07-18 | **None** |
| 0x201A, 0x2A1A | D408, C194 / C300 | | not tried |

The tool goes by what the module reports (hardware type and firmware), not by the printed label. Label names seen for
these modules: Alps UGZZF-1 01A, UGZZF-2 01A, UGZZF-1 A1A, UGZZF-2 A1A, UGZZF-2 A2C. Which label belongs to which
reported type is not confirmed here; the 0x1A1A / C300 module that was patched is believed to be labelled UGZZF-2 A2C.
Run the info script: it shows the type and firmware of your module and writes nothing.

Picking C300 or D408 automatically in one run: **Unit** (both patch files on the card, one unit of each kind). Repeating a write that was cut off: **Unit** for D408 (the erase got no answer once; the same entry again finished the write), **Desk** for C300.

Firmware files in the update packages (`bluetooth/btfirmware`): `20150522_UGZZF_X101A_D408.mot`, `20170328_UGZZF_X1A1A_C300.mot`.

| Unit software | Hardware 01A gets | Hardware A1A gets |
|---|---|---|
| 0138 (EU PQ) | D366 | - |
| 0253 (US PQ) | D408 | - |
| 0367 (US PQ) | D408 | C194 |
| 0478 (US PQ), 0480 (EU ZR), 0516 (EU SE ZR), 0604 (EU PQ) | D408 | C300 |

The module tool writes only when the whole program in the module is exactly stock D408 or stock C300.
Types 0x201A and 0x2A1A were not available: whether they carry the same program is not known.

## Install

Needed: the MIB STD2 Toolbox on the unit, an SD card (FAT32). Each step puts one script on the root of the card
under the name `toolbox.sh`, then `Tools -> Run toolbox.sh` on the unit.

### Step 1: Bluetooth module

Copy to the root of the card:

```plaintext
module_tool/btcover_module/           (the whole folder)
module_tool/btcover_module_run.sh
```

1. **Info.** Copy `toolbox_btcover_module_info.sh` to the root as `toolbox.sh`. Wait a minute after the unit has started, press `Run toolbox.sh`. It writes nothing. Expected: hardware 1A1A firmware C300, or hardware 101A firmware D408, and "stock". Anything else: stop here, this module is not supported. Either way, switch the unit off and on after the info run.
2. **Install.** Replace `toolbox.sh` with a copy of `toolbox_btcover_module_install.sh`. Press `Run toolbox.sh`. The tool reads the program, checks it, saves it on the card (`btcover_module/undo_program_*.bin`), writes, lets the module checksum it and reads it all back. 10 to 14 minutes. Do not switch off, do not pull the card. If it is cut off: leave the unit on and press `Run toolbox.sh` again.
3. **Restart.** Hold the power knob about 10 s. Bluetooth works as before. No cover yet.

Undo: `toolbox_btcover_module_undo.sh` as `toolbox.sh`. Settings, address and pairings of the module are not touched by install or undo.

### Step 2: files on the unit

Copy to the root of the card:

```plaintext
files_tool/btcover_files/             (the whole folder)
files_tool/btcover_files_screen.sh
files_tool/btcover_files_screen_undo.sh
```

1. **Install.** Replace `toolbox.sh` with a copy of `toolbox_btcover_files.sh`. Press `Run toolbox.sh`. Old files are kept on the card in `btcover_files/undo/`.
2. **Restart.** Hold the power knob about 10 s. Check that the unit works.
3. **Confirm.** Press `Run toolbox.sh` once more. Only this makes the screen part permanent.
4. **Play.** Connect the phone, play music over Bluetooth.

Undo: the same script with the line `MODE=undo` at the top of `toolbox.sh`. All three parts go back.

## Automatic restore

After the install the unit counts its starts. Without the confirm run, **the 4th start uses the factory screen file again**.
If the screen does not come up: restart up to 3 times (power knob, about 10 s each), the next start is on the factory screen.

Covered: the screen file, and the receiver and view files saved beside the new ones (they come back at that same start).
Not covered: the start script itself and the Bluetooth module. A restart within seconds of a start may not be counted
(the counter is written without a forced write to disk), so the restore can come a start or two later.
Status: the block is installed and confirmed on two units; a restore start has only happened in an emulator (0605 software).

## Patch files

The tool tries every patch file and takes the one whose check values fit. Nothing to choose.

| File | For |
|---|---|
| `adapter_us0478.btp` | receiver, US PQ 0478 nav |
| `adapter_0605.btp` | receiver, US PQ 0605 no nav and EU PQ 0604 no nav (same adapter program) |
| `adapter_eu0478nav.btp` | receiver, EU PQ 0478 and 0480 nav |
| `adapter_eu0478plus.btp` | receiver, EU PQ 0478 and 0480 no nav |
| `adapter_eu0604nav.btp` | receiver, EU PQ 0604 nav |
| `view_us0478.btp`, `view_0605.btp` | full square, skin1 of US PQ 0478 nav / US PQ 0605 no nav |
| `view_eu*_skin1/4.btp` | full square, EU nav units |
| `view_eu*_nonav_skin1/4.btp` | full square, EU no nav units |
| `c300.covp`, `d408.covp` | module program, firmware C300 / D408 |

## Sources

- [`src/hmipatch/`](src/hmipatch): unit tool for the files (screen patch, `apply` / `check` of patch files; own LZO, inflate and sha256 code)
- [`src/btmodtool/`](src/btmodtool): unit tool for the module; `mk_cover_patch.py` makes `.covp` files
- [`src/receiver/`](src/receiver): the receiver and the tool that adds it to an adapter program
- [`src/module_patch/`](src/module_patch): the cover code for the module and an SH-2A assembler
- [`src/view_patch/`](src/view_patch): finds and changes the cover padding in the skin's music views
- [`src/maker/`](src/maker): makes `.btp` patch files from a stock file and a changed file

The build scripts are as used during development. They expect clang, ld.lld and paths to a unit's own libraries,
a stock adapter program and stock module programs. None of those are included; point the paths at your own copies.

## Safety

- **Own risk.** The tools change the software of the head unit and of its Bluetooth module. It can leave the unit or its Bluetooth not working and may void the warranty. Nobody but you is responsible for your unit or your car.
- **Module write.** If it fails and the repeat does not work, the way back is an SPI clip on the module's flash chip (MX25L6406E) and a full backup read made before. Without that, Bluetooth may be gone.
- **Keep the card.** The undo files are on it.
- **Private files.** `undo_program_*.bin`, anything read from the module and `btcover_files/undo/` belong to your unit. Do not post them. The records (`*.txt`) hold numbers only.
- **Do it parked.** Engine off or charger on; not while driving.

## Disclaimer

Not affiliated with, endorsed by or connected to Volkswagen AG, the Volkswagen Group, TechniSat or Alps.
All names are used only to say what the tools are for.

## License

MIT, see [LICENSE](LICENSE). It covers this project's own code and patch files; no factory software is included.
`src/hmipatch/zlib/` holds unchanged files of zlib 1.3.1 under the zlib licence (see `src/hmipatch/zlib/LICENSE.txt`).

## Acknowledgments

- MIB STD2 Toolbox (YOX, Olli & lprot): runs the scripts on the unit through `Run toolbox.sh`.
