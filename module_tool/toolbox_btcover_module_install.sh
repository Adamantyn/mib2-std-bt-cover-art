#!/bin/ksh
# Bluetooth module (Alps UGZZF): INSTALL cover picture support in the module's program.
# The tool looks at the module once and takes the patch file made for its hardware and firmware:
#   c300.covp  hardware 1A1A, firmware C300        d408.covp  hardware 101A, firmware D408
# Steps (all by btcover_module/btmodtool): read the module's program part and check it is exactly the stock program
# the patch file is for; save it on the card (btcover_module/undo_program_*.bin = YOUR undo file, keep it, do not
# share it); add the cover changes (about 2 KB); erase + write the program part; checksum by the module + full read
# back. The module's settings, address and pairings are not touched. Any other program in the module: refused,
# nothing changed. Already installed: nothing written. Cut off: run this again, it goes on from the undo file.
# Wait at least 1 minute after the unit has started before running this.
D=${0%/*}; [ -n "$i" ] && D=$i
ksh $D/btcover_module_run.sh cover
exit 0
