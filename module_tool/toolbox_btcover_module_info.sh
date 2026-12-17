#!/bin/ksh
# Bluetooth module: INFO only. Writes nothing: shows the module's hardware type, firmware version and whether its
# program is one this tool knows. Switch the unit off and on afterwards (Bluetooth has lost its module link).
D=${0%/*}; [ -n "$i" ] && D=$i
ksh $D/btcover_module_run.sh info
exit 0
