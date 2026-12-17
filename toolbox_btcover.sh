#!/bin/ksh
# btcover: Bluetooth music cover picture, ONE entry for everything.
#   part 1  files    screen, receiver and full square on the unit (toolbox_btcover_files.sh, about 1 minute)
#   part 2  module   cover support in the Bluetooth module's program (btcover_module_run.sh, 10 to 14 minutes)
# Run 1: installs both parts, then ONE restart. Run 2 (same entry, after the restart): makes the screen part
# permanent. The module is not touched in run 2 when its last record on this card ended well.
# Part 2 is started only when part 1 ended with every file as expected.
#   MODULE=no    leaves the module part out          SQUARE=no  leaves the full square out
#   MODE=undo    everything back: files first, then the module's saved stock program
# Card: put the CONTENTS of files_tool/ and module_tool/ and this file at the card's root.
# The two tools still work alone (toolbox_btcover_files.sh, toolbox_btcover_module_install.sh).
CARD=$i
[ -z "$CARD" ] && CARD=${0%/*}
[ -d "$CARD/btcover_files" ] || CARD=/media/mp000
i=$CARD
BTCOVER_ONE=1
export i BTCOVER_ONE
F=$CARD/btcover_files
P=$CARD/btcover_module
if [ ! -f $CARD/toolbox_btcover_files.sh ] || [ ! -d $F ]; then echo "ERROR: the files tool is not on the card."; echo "Nothing changed."; exit 0; fi
HAVEMOD=1
[ -f $CARD/btcover_module_run.sh ] && [ -f $P/btmodtool ] || HAVEMOD=
[ "$MODULE" = no ] && HAVEMOD=
fstate() {   # the STATE word of the newest files record
	n=0; while [ -f $F/files$((n+1)).txt ]; do n=$((n+1)); done
	FS=none
	[ $n = 0 ] && return
	while read a b c; do [ "$a" = STATE ] && [ "$b" = files ] && FS=$c; done < $F/files$n.txt
}
modgood() {  # 0 when the newest module record on this card is an install that ended well
	n=0; while [ -f $P/run_$((n+1)).txt ]; do n=$((n+1)); done
	[ $n = 0 ] && return 1
	k=1; g=1
	while read a b c d; do
		[ "$a" = btmodtool ] && [ "$b" = "cover," ] && k=0
		[ "$a" = exit ] && [ "$b" = code ] && [ "$c" = 0 ] && g=0
	done < $P/run_$n.txt
	[ $k = 0 ] && [ $g = 0 ]
}

if [ "$MODE" = undo ]; then
	echo "btcover UNDO, part 1 of 2: files"
	MODE=undo ksh $CARD/toolbox_btcover_files.sh
	if [ -n "$HAVEMOD" ]; then
		echo "btcover UNDO, part 2 of 2: module"
		ksh $CARD/btcover_module_run.sh restore
	else
		echo "Part 2 of 2: module left out. Not changed."
	fi
	echo "Now restart the unit"
	echo "(hold the power knob about 10 s)."
	exit 0
fi

echo "btcover, part 1 of 2: files"
ksh $CARD/toolbox_btcover_files.sh
fstate
case $FS in
installed|permanent) ;;
*)	echo "Part 1 did not end well."
	echo "The module part was NOT started."
	exit 0 ;;
esac
MR=0
if [ -z "$HAVEMOD" ]; then
	echo "Part 2 of 2: module left out. Not changed."
elif [ $FS = permanent ] && modgood; then
	echo "Part 2 of 2: module was done in an earlier run"
	echo "(record on this card). Not touched now."
	echo "FINISHED. Everything is installed and"
	echo "permanent. Nothing more to do."
	exit 0
else
	echo "btcover, part 2 of 2: module"
	ksh $CARD/btcover_module_run.sh cover
	MR=$?
fi
if [ $MR = 1 ]; then exit 0; fi
if [ $FS = permanent ]; then
	echo "Files part is permanent."
	echo "Now restart the unit"
	echo "(hold the power knob about 10 s)."
else
	echo "NEXT: restart (hold the power knob about 10 s),"
	echo "check the unit, then run this entry ONE more"
	echo "time. That makes the screen part permanent."
	echo "Without it the unit goes back to the factory"
	echo "screen at the 4th start. If it does not start"
	echo "well: restart it up to 3 times, the next start"
	echo "uses the factory screen again."
fi
exit 0
