#!/bin/ksh
# btcover: Bluetooth music cover picture, ONE entry for everything.
#   part 1  files    screen, receiver and full square on the unit (toolbox_btcover_files.sh, about 1 minute)
#   part 2  module   cover support in the Bluetooth module's program (btcover_module_run.sh, 10 to 14 minutes)
# Run 1: installs both parts, then ONE restart. Run 2 (same entry, after the restart): makes the screen part
# permanent. The module is not touched in run 2 when its last record on this card ended well.
# A step that fails stops the run: part 2 is started only when every step of part 1 was done (screen, receiver,
# full square unless SQUARE=no) and the end check found every file as expected. A skin whose view file no patch
# file knows is "not supported yet": the full square is left out for it and the run goes on.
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
	FS=none; F2=1; F3=1
	[ $n = 0 ] && return
	while read a b c d e; do [ "$a" = STATE ] && [ "$b" = files ] && FS=$c && F2=$d && F3=$e; done < $F/files$n.txt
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
# Go on only when every step of part 1 was done and the end check found every file as expected.
STOP=
case $FS in installed|permanent) ;; *) STOP="the files check did not end well" ;; esac
[ -z "$STOP" ] && [ "$F2" != 0 ] && STOP="the receiver step was not done"
# Full square 2 = this unit's skin is not supported yet: not a failure, the cover shows with a small margin.
[ -z "$STOP" ] && [ "$F3" != 0 ] && [ "$F3" != 2 ] && [ "$SQUARE" != no ] && STOP="the full square step was not done"
if [ -n "$STOP" ]; then
	echo "STOPPED: $STOP."
	echo "The module part was NOT started."
	echo "Without all parts there is no cover picture."
	echo "To go back (files only, the module was not"
	echo "changed): MODE=undo MODULE=no with this entry."
	exit 0
fi
if [ "$F3" = 2 ]; then
	echo "Full square: this skin is not supported yet."
	echo "Not a failure: the cover shows with a small"
	echo "margin. Going on."
fi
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
	echo "time. That makes the files part permanent."
	echo "Without it the screen, the receiver and the"
	echo "view file go back by themselves at the 4th"
	echo "start. If it does not start well: restart it"
	echo "up to 3 times, the next start uses the old"
	echo "files again."
fi
exit 0
