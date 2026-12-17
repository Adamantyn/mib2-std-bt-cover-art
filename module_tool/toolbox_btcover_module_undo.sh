#!/bin/ksh
# Bluetooth module: UNDO, writes the saved stock program (btcover_module/undo_program_*.bin) back.
# The undo file is checked against the patch file first; the same steps and checks as the install.
D=${0%/*}; [ -n "$i" ] && D=$i
ksh $D/btcover_module_run.sh restore
exit 0
