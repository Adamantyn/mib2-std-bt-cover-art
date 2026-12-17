#!/bin/ksh
# btcover_module: shared part of the install and undo scripts. usage: ksh btcover_module_run.sh cover|restore|info
# Runs btcover_module/btmodtool detached (nothing of the unit is paused) and shows a progress bar.
# Record: btcover_module/run_N.txt - numbers only (no address, no names).
CARD=$i
[ -z "$CARD" ] && CARD=${0%/*}
[ -d "$CARD/btcover_module" ] || CARD=/media/mp000
X=$BTCOVER_TEST_ROOT
P=$CARD/btcover_module
M=$1
T=$X/tmp/btmodtool
n=1
while [ -f $P/run_$n.txt ]; do n=$((n+1)); done
R=$P/run_$n.txt
echo "btmodtool $M, run $n" > $R
if [ ! -f $P/btmodtool ] || [ ! -f $P/c300.covp ] || [ ! -f $P/d408.covp ]; then echo "ERROR: btcover_module/btmodtool or a patch file is missing on the card. Nothing changed."; echo "ERROR: files missing" >> $R; sync; exit 0; fi
[ -n "$BTCOVER_TEST_MODTOOL" ] && cp $BTCOVER_TEST_MODTOOL $T || cp $P/btmodtool $T
chmod 755 $T
if [ "$M" = info ]; then ARGS="info"; else ARGS="$M $P/c300.covp $P/undo_program_c300.bin $P/d408.covp $P/undo_program_d408.bin"; fi
( trap "" HUP INT TERM; t=0; while [ $t -lt 900 ]; do echo "   time +$t s" >> $R; sync; sleep 2; t=$((t+2)); done ) > /dev/null 2>&1 < /dev/null &
TICK=$!
[ "$M" = info ] || { echo "DO NOT switch off, do not take the card out"; echo "until it says finished (10 to 14 minutes)."; }
(
	trap "" HUP INT TERM
	export LD_LIBRARY_PATH=/tsd/lib/common:$LD_LIBRARY_PATH
	echo "-- $M start `date`" >> $R
	$T $ARGS >> $R 2>&1
	echo "exit code $? end `date`" >> $R
	kill -KILL $TICK 2>/dev/null
	rm -f $T
	echo "FINISHED" >> $R
	sync
) > /dev/null 2>&1 < /dev/null &
bar() { k=$(($1/10)); b=""; j=0; while [ $j -lt 10 ]; do if [ $j -lt $k ]; then b="$b#"; else b="$b."; fi; j=$((j+1)); done; echo "$2 [$b] $1 %"; }
ld=-1; lw=-1; lr=-1; le=0; ex=""; w=0; nt=""; rf=""; RC=0
while [ -z "$ex" ] && [ $w -lt 840 ]; do
	sleep 2; w=$((w+2)); pd=""; pw=""; pr=""; er=0
	while read a b c d; do
		[ "$a" = "dump:" ] && [ "$c" = "%" ] && pd=$b
		[ "$a" = "erase" ] && er=1
		[ "$a" = "write:" ] && [ "$c" = "%" ] && pw=$b
		[ "$a" = "read" ] && [ "$b" = "back:" ] && [ "$d" = "%" ] && pr=$c
		[ "$a" = "the" ] && [ "$b" = "module" ] && [ "$c" = "already" ] && nt=1
		[ "$a" = "exit" ] && [ "$b" = "code" ] && ex=$c
	done < $R
	if [ -n "$pd" ] && [ "$pd" != "$ld" ]; then ld=$pd; bar $pd "Reading "; fi
	if [ $er = 1 ] && [ $le = 0 ]; then le=1; echo "Erasing ..."; fi
	if [ -n "$pw" ] && [ "$pw" != "$lw" ]; then lw=$pw; bar $pw "Writing "; fi
	if [ -n "$pr" ] && [ "$pr" != "$lr" ]; then lr=$pr; bar $pr "Checking"; fi
done
while read a; do case "$a" in *REFUSED*) rf=1;; esac; done < $R
if [ "$M" = info ]; then
	while read a; do case "$a" in application*|program*|btmodtool:*) echo "$a";; esac; done < $R
elif [ "$ex" = "0" ] && [ -n "$nt" ]; then echo "The module already holds that program:"; echo "nothing was written."
elif [ "$ex" = "0" ]; then echo "FINISHED: written and checked."
elif [ -n "$ex" ] && [ -n "$rf" ]; then RC=3; echo "REFUSED: this module does not hold a program"; echo "this tool knows. Nothing was changed."; echo "(record: btcover_module/run_$n.txt)"
elif [ -n "$ex" ]; then RC=1; echo "NOT finished (code $ex). Leave the unit on and"; echo "run the same entry again: it goes on."
else RC=1; echo "No end seen after 14 minutes. Leave the unit on"; echo "and bring the card back."; fi
echo "-- script ended `date`" >> $R
sync
# RC: 0 = done or already there, 3 = refused (nothing changed), 1 = not finished. BTCOVER_ONE = called by the one tool.
[ -z "$BTCOVER_ONE" ] && echo "Now switch the unit off and on" && echo "(hold the power knob about 10 s)."
exit $RC
