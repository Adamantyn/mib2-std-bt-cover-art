#!/bin/ksh
# btcover_files: Bluetooth music cover picture, the three changes on the unit's own files, step by step.
#   step 1  screen       the unit's screen image is patched on the unit. The factory file is not touched; the patched
#                        copy is on trial and the unit falls back to the factory file after 3 starts without confirm.
#   step 2  receiver     the wireless adapter program gets the cover receiver        (known software versions only)
#   step 3  full square  the skin's view file shows the cover without the margin     (known software versions only)
#                        The changed entries are packed again in the form the unit's own file has (the earlier
#                        tool stored them unpacked and a US PQ 0478 unit did not start with that file).
#                        SQUARE=no leaves this step out.
# Nothing of the unit's software is on the card: the tool (btcover_files/hmipatch) changes the unit's own files with
# the small patch files in btcover_files/patches/ and checks every file by sha256 before and after.
# A step that does not know the unit's file changes nothing and says so. Steps 2 and 3 are not started when step 1
# did not end with a patched screen image.
# Run 1: installs. Restart. Run 2 (same script): confirms the screen part (permanent) and reports the state.
# MODE=undo : everything back, in reverse order.
# Old files: adapter program beside the file (.before_btcover) and on the card; view file on the card
# (btcover_files/undo/). Keep that folder: the undo needs it.
# Records on the card: btcover_files/filesN.txt (this script), screenN.txt / screen_undoN.txt (step 1). Status lines only.
CARD=$i
[ -z "$CARD" ] && CARD=${0%/*}
[ -d "$CARD/btcover_files" ] || CARD=/media/mp000
i=$CARD
export i
X=$BTCOVER_TEST_ROOT
D=$CARD/btcover_files
CAR=$X/tsd/hmi/tsd.mibstd2.hmi.car.ifs
A=$X/tsd/bin/wirelessadapter/tsd.mibstd2.system.wirelessadapter.main
RW=$X/tsd/etc/persistence/esd/scripts/util_mount.sh
RO=$X/tsd/etc/persistence/esd/scripts/util_mount_ro.sh
T=$X/tmp/hmipatch.files
if [ ! -s $D/hmipatch ] && [ -z "$BTCOVER_TEST_TOOL" ]; then echo "ERROR: btcover_files/hmipatch missing on the card. Nothing changed."; exit 0; fi
[ -n "$BTCOVER_TEST_TOOL" ] && cp $BTCOVER_TEST_TOOL $T || cp $D/hmipatch $T
chmod 755 $T
n=1
while [ -f $D/files$n.txt ]; do n=$((n+1)); done
R=$D/files$n.txt
say() {   # full line to the record; on the screen folded to 56 columns (the Tools screen cuts long lines)
	echo "$*" >> $R
	_l=""; _p=""; case "$*" in " "*) _p="  " ;; esac
	set -f
	for _w in $*; do
		if [ -z "$_l" ]; then _l="$_p$_w"
		elif [ $((${#_l} + ${#_w})) -lt 56 ]; then _l="$_l $_w"
		else echo "$_l"; _l="$_p  $_w"; fi
	done
	set +f
	echo "$_l"
}
same() { $T same $1 $2 > /dev/null 2>&1; }
date > $R
if ! same $T $T; then say "ERROR: the tool does not run on this unit. Nothing changed."; rm -f $T; sync; exit 0; fi
if [ ! -f $RW ] || [ ! -f $RO ]; then say "ERROR: the unit's mount helper scripts were not found. Nothing changed."; rm -f $T; sync; exit 0; fi
mkdir -p $D/undo

# fits FILE KIND : which patch file is for FILE. Sets PF and ST (0 = fits, stock file; 3 = file is already patched; 4 = unknown)
fits() {
	PF=""; ST=4
	for p in $D/patches/$2_*.btp; do
		[ -f $p ] || continue
		$T check $1 $p > /dev/null 2>&1; c=$?
		if [ $c = 0 ] || [ $c = 3 ]; then PF=$p; ST=$c; return; fi
	done
}
# swap WANTED TARGET : the new file starts as "cp -p" of the old one (same rights), gets the content, is compared,
# renamed over the target and compared again
swap() {
	cp -p $2 $2.new && cat $1 > $2.new && same $2.new $1 && mv -f $2.new $2
	rm -f $2.new
	sync
	same $2 $1
}
# install FILE KIND UNDOFILE LABEL
install() {
	fits $1 $2
	if [ $ST = 3 ]; then say "  $4: already done."; return 0; fi
	# A view file no patch file knows is not a failure: that skin is not supported yet. It is left as it is (code 2)
	# and the cover shows with the small margin. An unknown receiver stays a stop: without it there is no picture.
	if [ $ST != 0 ] && [ $2 = view ]; then say "  $4: this skin's view file is not supported yet. Left as it is, the cover shows with a small margin."; ls -l $1 >> $R 2>&1; return 2; fi
	if [ $ST != 0 ]; then say "  $4: this unit's file is not one the patch files know. Not changed."; ls -l $1 >> $R 2>&1; return 1; fi
	pn=${PF##*/}; say "  $4: patch file $pn"
	cp $1 $3; sync
	if ! same $1 $3; then say "  $4: ERROR, the old file could not be saved on the card. Not changed."; rm -f $3; return 1; fi
	# the old file also stays on the unit beside the new one: the start script puts it back at the 4th start
	rm -f $1.before_btcover
	cp -p $1 $1.before_btcover; sync
	if ! same $1 $1.before_btcover; then say "  $4: ERROR, the old file could not be kept on the unit (no room?). Not changed."; rm -f $1.before_btcover; sync; return 1; fi
	cp -p $1 $1.new
	$T apply $1 $PF $1.new >> $R 2>&1; a=$?
	$T check $1.new $PF > /dev/null 2>&1; c=$?
	if [ $a != 0 ] || [ $c != 3 ]; then rm -f $1.new; sync; say "  $4: ERROR, the patched file could not be made ($a $c). Not changed."; return 1; fi
	mv -f $1.new $1; sync
	$T check $1 $PF > /dev/null 2>&1; c=$?
	if [ $c = 3 ]; then say "  $4: done and verified."; return 0; fi
	say "  $4: ERROR after the swap ($c), putting the old file back."
	swap $3 $1; say "  $4: old file back: $?  (0 = yes)"
	return 1
}
# undo FILE KIND UNDOFILE LABEL
undo() {
	fits $1 $2
	if [ $ST = 0 ]; then say "  $4: the unit has the unpatched file. Nothing to undo."; return 0; fi
	if [ $ST != 3 ]; then say "  $4: this unit's file is not one the patch files know. Not changed."; return 1; fi
	OLD=""
	for o in $1.before_btcover $3; do
		[ -f $o ] || continue
		$T check $o $PF > /dev/null 2>&1 && OLD=$o
	done
	if [ -z "$OLD" ]; then say "  $4: no saved old file found (card folder btcover_files/undo). Not changed."; return 1; fi
	if swap $OLD $1; then say "  $4: old file back and verified."; rm -f $1.before_btcover; return 0; fi
	say "  $4: ERROR, the old file is not back. Run this again."
	return 1
}
receiver() {   # $1 = install | undo
	if [ ! -f $A ]; then say "  receiver: adapter program not found. Not changed."; return 1; fi
	if [ $1 = install ]; then
		install $A adapter $D/undo/adapter.old receiver; r=$?
		if [ $r = 0 ] && [ ! -x $A ]; then say "  receiver: ERROR, the program lost its run permission; putting the old file back."; undo $A adapter $D/undo/adapter.old receiver; return 1; fi
		return $r
	fi
	undo $A adapter $D/undo/adapter.old receiver
}
square() {   # $1 = install | undo.  Returns 0 = every skin done, 2 = no error but a skin is not supported yet, 1 = error
	r=0; k=0; u=0
	for f in $X/tsd/hmi/Resources/skin*/viewhandler.zip; do
		[ -f $f ] || continue
		k=$((k+1)); d=${f%/viewhandler.zip}; d=${d##*/}
		$1 $f view $D/undo/viewhandler_$d.old "full square ($d)"; q=$?
		[ $q = 2 ] && u=1
		[ $q != 0 ] && [ $q != 2 ] && r=1
	done
	if [ $k = 0 ]; then say "  full square: no view file found. Not changed."; r=1; fi
	[ $r = 0 ] && [ $u = 1 ] && r=2
	return $r
}

# verify : read-only check of every file this tool handles, after the steps. Sets VR (0 = all as expected).
verify() {
	VR=0
	HMI=$X/tsd/hmi/tsd.mibstd2.hmi.ifs
	STS=$X/tsd/bin/system/startup
	say "Check of the unit's files (read only):"
	$T probe $HMI > /dev/null 2>&1; c=$?
	# Code 4 = the factory file carries an earlier mod that did not update the class checksum (see the screen step).
	# "probemod" accepts that one thing and checks every other file in it.
	if [ $c = 4 ]; then $T probemod $HMI > /dev/null 2>&1; [ $? = 0 ] && c=mod; fi
	if [ $c = 0 ]; then say "  factory screen file: unpatched, as it must be"
	elif [ $c = mod ]; then say "  factory screen file: unpatched, carries an earlier mod (class checksum not updated), all other files in it check out"
	else say "  factory screen file: NOT as expected (code $c)"; VR=1; fi
	$T probe $CAR > /dev/null 2>&1; c=$?
	if [ $c = 3 ]; then say "  patched screen copy: is the patched image"; else say "  patched screen copy: NOT as expected (code $c)"; VR=1; fi
	$T startupprobe $STS > /dev/null 2>&1; c=$?
	M=`ls -l $STS | while read m rest; do echo $m; done`
	SB=$c
	if [ $c = 3 -o $c = 5 ] && [ -x $STS ] && ksh -n $STS > /dev/null 2>&1; then say "  start script: has the fall back block, runs through the syntax check, mode $M"; else say "  start script: NOT as expected (code $c, mode $M)"; VR=1; fi
	# The mode must be the unit's own one (units differ: -rwxrwxrwx on some, -rwxr-xr-x on others). The old
	# script kept beside it carries that mode.
	if [ -f $STS.before_btcover ]; then
		MB=`ls -l $STS.before_btcover | while read m rest; do echo $m; done`
		if [ "$M" != "$MB" ]; then say "  start script: mode is $M, the unit's own script had $MB"; VR=1; fi
	fi
	TV=
	[ -f $X/tsd/var/carifs.try ] && read TV < $X/tsd/var/carifs.try
	case "$TV" in
		0|1|2|ok) say "  restart counter: $TV" ;;
		*) say "  restart counter: '$TV' NOT as expected"; VR=1 ;;
	esac
	fits $A adapter
	if [ $ST = 3 -a -x $A ]; then say "  receiver: is the patched program, can run"
	elif [ $ST = 0 -a -x $A ]; then say "  receiver: unpatched program (step 2 not done)"
	else say "  receiver: NOT as expected (code $ST)"; VR=1; fi
	for f in $X/tsd/hmi/Resources/skin*/viewhandler.zip; do
		[ -f $f ] || continue
		d=${f%/viewhandler.zip}; d=${d##*/}
		fits $f view
		if [ $ST = 0 ]; then say "  view file $d: unpatched, as it must be"
		elif [ $ST = 3 ]; then say "  view file $d: patched (full square), checked by sha256"
		else say "  view file $d: not a file the patch files know (left alone)"; fi
	done
	if [ $VR = 0 ]; then say "Check result: all files as expected."
	else say "Check result: SOMETHING IS NOT AS EXPECTED. Do not restart. Run the undo (MODE=undo) first."; fi
}

# backlist : the receiver and the view files under the restart counter.  While the install is on trial (counter 0, 1
# or 2) the list /tsd/var/btcover.back names every patched file whose old file is kept beside it; the start script
# renames those back at the 4th start without a confirm.  Once confirmed (counter ok) the list goes away and the
# kept view files with it (they stay on the card); the kept receiver stays for the undo.
LIST=$X/tsd/var/btcover.back
backlist() {
	case "$TV" in
	0|1|2)
		if [ "$SB" != 3 ]; then
			rm -f $LIST
			say "  restart fall back: this unit's start script has the older block (screen only). Receiver and view file are NOT under the restart counter."
			return
		fi
		rm -f $LIST.new
		for f in $A $X/tsd/hmi/Resources/skin*/viewhandler.zip; do
			[ -f $f ] && [ -s $f.before_btcover ] || continue
			k=view; [ $f = $A ] && k=adapter
			fits $f $k
			[ $ST = 3 ] && echo "${f#$X}" >> $LIST.new
		done
		if [ -s $LIST.new ]; then
			mv -f $LIST.new $LIST; sync
			n=0; while read l; do n=$((n+1)); done < $LIST
			say "  restart fall back: screen, and $n more file(s) (receiver, view) go back by themselves at the 4th start without a confirm."
		else
			rm -f $LIST $LIST.new
		fi ;;
	ok)
		rm -f $LIST
		k=0
		for f in $X/tsd/hmi/Resources/skin*/viewhandler.zip.before_btcover; do [ -f $f ] && k=1; done
		if [ $k = 1 ]; then
			. $RW
			for f in $X/tsd/hmi/Resources/skin*/viewhandler.zip.before_btcover; do [ -f $f ] && rm -f $f; done
			sync
			. $RO
		fi
		say "  restart fall back: confirmed, nothing goes back by itself any more." ;;
	esac
}

if [ "$MODE" = undo ]; then
	say "btcover_files UNDO: 3 parts back, in reverse order"
	rm -f $LIST
	. $RW
	say "Step 3 of 3: full square"; square undo
	say "Step 2 of 3: receiver"; receiver undo
	sync
	. $RO
	say "Step 1 of 3: screen (own record screen_undoN.txt)"
	rm -f $T
	ksh $CARD/btcover_files_screen_undo.sh
	if [ -n "$BTCOVER_ONE" ]; then say "Files part: undo finished."
	else say "Undo finished. Restart the unit (hold the power knob about 10 s)."; fi
	sync; exit 0
fi

say "btcover_files: Bluetooth cover picture, 3 steps"
say "Step 1 of 3: screen (own record screenN.txt)"
ksh $CARD/btcover_files_screen.sh
$T probe $CAR > /dev/null 2>&1
if [ $? != 3 ]; then
	say "Step 1 did not end with a patched screen image. Steps 2 and 3 not started."
	rm -f $T; sync; exit 0
fi
TV=
[ -f $X/tsd/var/carifs.try ] && read TV < $X/tsd/var/carifs.try
if [ "$TV" = 3 ]; then
	say "The unit FELL BACK: it did not get a confirm in 3 starts and now runs its old files again."
	say "Steps 2 and 3 not started. Nothing changed by this run."
	say "To clean up: run the undo (MODE=undo). After that this entry can be tried again."
	rm -f $T; sync; exit 0
fi
say "  screen: patched image is on the unit."
. $RW
say "Step 2 of 3: receiver"; receiver install; r2=$?
if [ "$SQUARE" != no ]; then
	say "Step 3 of 3: full square"; square install; r3=$?
else
	say "Step 3 of 3: full square: left out (SQUARE=no). Not changed."; r3=1
fi
sync
. $RO
say "Result: screen OK, receiver $r2, full square $r3   (0 = OK, 1 = not done, 2 = skin not supported yet)"
verify
backlist
TV=
[ -f $X/tsd/var/carifs.try ] && read TV < $X/tsd/var/carifs.try
# BTCOVER_ONE = called by the one tool (toolbox_btcover.sh): it reads the STATE line and gives the closing words itself.
if [ -n "$BTCOVER_ONE" ]; then
	if [ "$TV" = ok ] && [ $VR = 0 ]; then echo "STATE files permanent $r2 $r3" >> $R; elif [ $VR = 0 ]; then echo "STATE files installed $r2 $r3" >> $R; else echo "STATE files wrong $r2 $r3" >> $R; fi
elif [ "$TV" = ok ] && [ $VR = 0 ]; then
	say "FINISHED. Everything is installed and permanent. Nothing more to do."
elif [ $VR = 0 ]; then
	say "NEXT: restart (hold the power knob about 10 s), check the unit, then run this entry ONE more time. That makes it permanent. Without it the screen, the receiver and the view file go back by themselves at the 4th start."
fi
rm -f $T; sync
exit 0
