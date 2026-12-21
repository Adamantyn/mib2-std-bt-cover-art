# MIB2 Standard Bluetooth Cover Art

Album covers on the Bluetooth music screen of the **MIB2 Standard** head unit (*TechniSat MST2*, PQ).

The factory software shows title and artist for Bluetooth music, but never a cover. With this project the unit
fetches the cover from the phone and shows it on the music screen.

Everything runs on the unit itself from an SD card, through the MIB STD2 Toolbox.

**Not affiliated with Volkswagen AG, the Volkswagen Group, TechniSat or Alps. You do this at your own risk.**
Please read [Safety](#safety) before you start.

## Will it work on my unit?

Honest answer: it has run on two real units so far. Everything else in the tables below was built from update
packages and checked on a computer, but has never started a real unit.

| Ran on a real unit | Unit software | Bluetooth module |
|---|---|---|
| yes | US PQ 0478, with navigation | hardware 0x101A, firmware D408 |
| yes | US PQ 0605, without navigation | hardware 0x1A1A, firmware C300 |

You also need a phone that offers the cover over Bluetooth (AVRCP 1.6 cover art). Android or Iphone with Spotify is the one
seen working.

If your unit is not one of these two, you would be the first to try. Read the [status tags](#status-tags) and have a
way to recover the unit ready before you start.

## How it works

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

There are two tools, and a cover needs both:

- **Module tool** (`module_tool/`): adds about 2 KB to the program inside the Bluetooth module, so the module fetches
  the cover from the phone and hands it to the unit.
- **Files tool** (`files_tool/`): changes three things on the unit so the picture is taken and shown.

| Part | Tool | What is changed | Goes back by |
|---|---|---|---|
| Module program | module tool | about 2 KB added to the UGZZF program | module undo |
| Screen | files tool | a patched copy; the factory screen file stays | restart counter, or files undo |
| Start script | files tool | a short block that picks the patched screen copy and counts the starts (`/tsd/bin/system/startup`; old one kept beside it) | files undo |
| Receiver | files tool | the wireless adapter program | files undo |
| Full square (`SQUARE=no` leaves it out) | files tool | two or three views in the skin | files undo |

Two rules the tools never bend:

- **No factory files in this repository.** The tools change the files your own unit already has, using small patch
  files that hold only this project's bytes and check values.
- **Exact match or nothing.** The module program, the adapter program and the skin must be exactly the ones a patch
  file was made for. If not, that part is skipped or refused and nothing of it is changed. The screen part has no
  patch file: the tool reads your screen file and stops, writing nothing, when it does not find what it expects.

## Install, the short way

You need the MIB STD2 Toolbox on the unit and a FAT32 SD card.

1. Copy the contents of `files_tool/` and `module_tool/` to the root of the card.
2. Copy `toolbox_btcover.sh` to the root of the card under the name `toolbox.sh`.
3. On the unit: wait a minute after it has started, then `Tools -> Run toolbox.sh`.
   It does the files first, then the module. **The module write takes 10 to 14 minutes.** Leave power and card in
   until it says FINISHED.
4. Restart the unit (hold the power knob about 10 s) and check that it works.
5. Press `Run toolbox.sh` **once more**. This second run makes the screen part permanent and leaves the module alone.
6. Connect the phone and play music over Bluetooth.

Switches at the top of `toolbox.sh`: `MODULE=no` leaves the module out, `MODE=undo` puts everything back.
The module part only starts when every file of the files part checked good.

This one entry ran on both units named above.

### Three things that trip people up

1. **Do not skip the second run.** Without it the unit goes back to the factory screen at the 4th start, and the
   saved receiver and view files come back with it.
2. **The restart counter protects the screen files only**, not the start script and not the module.
3. **Be patient with the module write.** If it is cut off, leave the unit on and press `Run toolbox.sh` again.

## Install, step by step

If you would rather do one tool at a time. Each step puts one script on the root of the card under the name
`toolbox.sh`, then `Tools -> Run toolbox.sh` on the unit. Module first, files second.

### Step 1: Bluetooth module

Copy to the root of the card:

```plaintext
module_tool/btcover_module/           (the whole folder)
module_tool/btcover_module_run.sh
```

1. **Info.** Copy `toolbox_btcover_module_info.sh` to the root as `toolbox.sh`. Wait a minute after the unit has
   started, press `Run toolbox.sh`. It writes nothing. You want to see hardware 1A1A firmware C300, or hardware 101A
   firmware D408, and "stock". Anything else: stop here, this module is not supported. Either way, switch the unit
   off and on after the info run.
2. **Install.** Replace `toolbox.sh` with a copy of `toolbox_btcover_module_install.sh`. Press `Run toolbox.sh`.
   The tool reads the program, checks it, saves it on the card (`btcover_module/undo_program_*.bin`), writes, lets
   the module checksum it and reads it all back. 10 to 14 minutes. Do not switch off, do not pull the card. If it is
   cut off: leave the unit on and press `Run toolbox.sh` again.
3. **Restart.** Hold the power knob about 10 s. Bluetooth works as before. No cover yet.

Undo: `toolbox_btcover_module_undo.sh` as `toolbox.sh`. Settings, address and pairings of the module are not touched
by install or undo.

### Step 2: files on the unit

Copy to the root of the card:

```plaintext
files_tool/btcover_files/             (the whole folder)
files_tool/btcover_files_screen.sh
files_tool/btcover_files_screen_undo.sh
```

1. **Install.** Replace `toolbox.sh` with a copy of `toolbox_btcover_files.sh`. Press `Run toolbox.sh`. Old files are
   kept on the card in `btcover_files/undo/`.
2. **Restart.** Hold the power knob about 10 s. Check that the unit works.
3. **Confirm.** Press `Run toolbox.sh` once more. Only this makes the screen part permanent.
4. **Play.** Connect the phone, play music over Bluetooth.

Undo: the same script with the line `MODE=undo` at the top of `toolbox.sh`. All three parts go back.

## If the screen does not come up

After the install the unit counts its starts. Until you do the confirm run, **the 4th start uses the factory screen
file again**. So if the screen does not come up: restart up to 3 times (power knob, about 10 s each) and the next
start is on the factory screen.

- **Comes back by itself:** the screen file, and the receiver and view files saved beside the new ones (at that same start).
- **Does not come back by itself:** the start script and the Bluetooth module.
- **A small gap:** a restart within seconds of a start may not be counted, so the restore can come a start or two later.

Where this stands: the block is installed and confirmed on two units. An actual restore start has only happened in an
emulator (0605 software), never on a real unit.

## Status tags

Every row in the tables below carries one of these. Tags apply per part, so a version with one **Unit** row can still
have an untested part.

| Tag | Meaning |
|---|---|
| **Unit** | Ran on a real unit and worked. |
| **Built** | Made from the update package; the unit tool reproduces the result on a computer. Never started a unit. Treat it as a lead, not a fact. |
| **Desk** | Passed against an emulator or a rehearsal folder only. |
| **None** | No patch file exists. |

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

Other versions: the screen step may still fit; receiver and full square are skipped until a patch file is made (`src/`).
A skin whose view file no patch file knows (another version, or a modded skin) is "not supported yet": the full
square is left out for that skin, the cover shows with a small margin, and the run goes on. An unknown receiver
still stops the run, because without it there is no picture.

**Moved form.** The screen patch needs 928 bytes of free room behind `MIBHMI.jxe` inside the screen file. Where there
is less (EU 0478 and 0604 no nav: 288 and 744 bytes), the tool moves the files behind it up by 64 KB. This form
started the screen program in an emulator (made from the 0605 file); it has never run on a unit.

### A lesson from the full square

The first version of this tool put the three changed entries of the skin's `viewhandler.zip` back unpacked ("stored").
A US PQ 0478 unit did not start with that file. It stuck on the start picture and had to be recovered with an
emergency update that put the factory view file back. The same form had started in an emulator made from the 0605
software, which is why an emulator pass on one version says nothing about another.

The tool now packs the changed entries again exactly as the unit's own file has them (zlib 1.3.1 built into the tool,
level 9, same header, sizes in the record behind the data). For US PQ 0478 and 0605 the file it makes is byte for
byte the full-square file that ran on those units before (made on a PC then); the tool checks that by sha256 and
writes nothing otherwise. The EU files have the same form but have never run on a unit.

If you ran the first version with the full square: run `MODE=undo` of this version. It knows only the factory file
and the new file, so put the factory view file back by your own means if it says the file is not known. Keep a
recovery way ready for the first start.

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
The info script tells you the type and firmware of your module and writes nothing.

The module tool writes only when the whole program in the module is exactly stock D408 or stock C300.
Types 0x201A and 0x2A1A were not available, so whether they carry the same program is not known.

- Picking C300 or D408 automatically in one run: **Unit** (both patch files on the card, one unit of each kind).
- Repeating a write that was cut off: **Unit** for D408 (the erase got no answer once; the same entry again finished
  the write), **Desk** for C300.

Which firmware a unit software brings for the module (files in the update packages under `bluetooth/btfirmware`:
`20150522_UGZZF_X101A_D408.mot`, `20170328_UGZZF_X1A1A_C300.mot`):

| Unit software | Hardware 01A gets | Hardware A1A gets |
|---|---|---|
| 0138 (EU PQ) | D366 | - |
| 0253 (US PQ) | D408 | - |
| 0367 (US PQ) | D408 | C194 |
| 0478 (US PQ), 0480 (EU ZR), 0516 (EU SE ZR), 0604 (EU PQ) | D408 | C300 |

## Patch files

Nothing to choose here: the tool tries every patch file and takes the one whose check values fit.

| File | For |
|---|---|
| `adapter_us0478.btp` | receiver, US PQ 0478 nav |
| `adapter_0605.btp` | receiver, US PQ 0605 no nav and EU PQ 0604 no nav (same adapter program) |
| `adapter_eu0478_0480nav.btp` | receiver, EU PQ 0478 and 0480 nav |
| `adapter_eu0478plus.btp` | receiver, EU PQ 0478 and 0480 no nav |
| `adapter_eu0604nav.btp` | receiver, EU PQ 0604 nav |
| `view_us0478.btp`, `view_0605.btp` | full square, skin1 of US PQ 0478 nav / US PQ 0605 no nav |
| `view_eu*_skin1/4.btp` | full square, EU nav units |
| `view_eu*_nonav_skin1/4.btp` | full square, EU no nav units |
| `view_eu0480zr_skin1/4/5/6/8.btp` | full square, EU ZR 0480 nav units (factory skins) |
| `c300.covp`, `d408.covp` | module program, firmware C300 / D408 |

## Words used here

- **MIB2 Standard / MST2** – the TechniSat-built head unit (Composition Media, Discover Media), not the Harman MIB2 High.
- **PQ / ZR** – vehicle platform variants of the unit software.
- **nav / no nav** – unit with navigation (package folder `cpu`) or without it (package folder `cpuplus`). Their files differ.
- **UGZZF** – the Alps Bluetooth module on the unit's main board. Whether a given module also has Wi-Fi does not matter for the cover.
- **Toolbox** – the MIB STD2 Toolbox. Its entry `Tools -> Run toolbox.sh` runs the file `toolbox.sh` from the root of the card.
- **Receiver** – this project's code added to the unit's wireless adapter program; it takes the picture from the module.
- **Skin / view file** – `viewhandler.zip`, the screen layouts of a skin.
- **Patch file** – `.btp` (unit files) or `.covp` (module program): changed bytes plus check values, no factory content.

## Sources

- [`src/hmipatch/`](src/hmipatch): unit tool for the files (screen patch, `apply` / `check` of patch files; own LZO, inflate and sha256 code)
- [`src/btmodtool/`](src/btmodtool): unit tool for the module; `mk_cover_patch.py` makes `.covp` files
- [`src/receiver/`](src/receiver): the receiver and the tool that adds it to an adapter program
- [`src/module_patch/`](src/module_patch): the cover code for the module and an SH-2A assembler
- [`src/view_patch/`](src/view_patch): finds and changes the cover padding in the skin's music views
- [`src/maker/`](src/maker): makes `.btp` patch files from a stock file and a changed file

The build scripts are as used during development. They expect clang, ld.lld and paths to a unit's own libraries,
a stock adapter program and stock module programs. None of those are included; point the paths at your own copies.

Reports of what worked and what did not are welcome. Please include the unit software and what the module info
script showed.

## Safety

- **Own risk.** The tools change the software of the head unit and of its Bluetooth module. That can leave the unit
  or its Bluetooth not working and may void the warranty. Nobody but you is responsible for your unit or your car.
- **Module write.** If it fails and the repeat does not work, the way back is an SPI clip on the module's flash chip
  (MX25L6406E) and a full backup read made before. Without that, Bluetooth may be gone.
- **Keep the card.** The undo files are on it.
- **Private files.** `undo_program_*.bin`, anything read from the module and `btcover_files/undo/` belong to your
  unit. Do not post them. The records (`*.txt`) hold numbers only.
- **Do it parked.** Engine off or charger on; not while driving.

## Disclaimer

Not affiliated with, endorsed by or connected to Volkswagen AG, the Volkswagen Group, TechniSat or Alps.
All names are used only to say what the tools are for.

## License

MIT, see [LICENSE](LICENSE). It covers this project's own code and patch files; no factory software is included.
`src/hmipatch/zlib/` holds unchanged files of zlib 1.3.1 under the zlib licence (see `src/hmipatch/zlib/LICENSE.txt`).

