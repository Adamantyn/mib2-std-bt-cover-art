#!/bin/ksh
# btcover_files, screen step: Bluetooth music cover picture - screen part, made ON THE UNIT from the unit's own screen file.
#   The factory screen file /tsd/hmi/tsd.mibstd2.hmi.ifs is NEVER changed. The patched copy is written beside it as
#   tsd.mibstd2.hmi.car.ifs and is on trial: if the unit does not get confirmed within 3 starts, the 4th start uses
#   the factory file again by itself.
#   For that the start script /tsd/bin/system/startup gets one block (only if it does not have it yet); the old start
#   script is kept beside it as startup.before_btcover.
# Run 1: checks, patches, installs. Restart. Run 2 (same entry): confirms.   Undo: btcover_files_screen_undo.sh
# Record on the card: btcover_files/screenN.txt (status lines only).
CARD=$i
[ -z "$CARD" ] && CARD=/media/mp000
X=$BTCOVER_TEST_ROOT
D=$CARD/btcover_files
HMI=$X/tsd/hmi/tsd.mibstd2.hmi.ifs
CAR=$X/tsd/hmi/tsd.mibstd2.hmi.car.ifs
TRY=$X/tsd/var/carifs.try
ST=$X/tsd/bin/system/startup
RW=$X/tsd/etc/persistence/esd/scripts/util_mount.sh
RO=$X/tsd/etc/persistence/esd/scripts/util_mount_ro.sh
TOOL=$X/tmp/hmipatch
[ -n "$BTCOVER_TEST_TOOL" ] && TOOL=$BTCOVER_TEST_TOOL
n=1
while [ -f $D/screen$n.txt ]; do n=$((n+1)); done
R=$D/screen$n.txt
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
# later: words about the restart. Inside the one tool (BTCOVER_ONE) they go to the record only; it says them at its end.
later() { if [ -n "$BTCOVER_ONE" ]; then echo "$*" >> $R; else say "$*"; fi; }
end() { sync; exit 0; }
date > $R
say "screen step: cover picture on the Bluetooth music screen, patched on the unit"
if [ ! -f $D/hmipatch ]; then say "ERROR: btcover_files/hmipatch missing on the card. Nothing changed."; end; fi
if [ -z "$BTCOVER_TEST_TOOL" ]; then cat $D/hmipatch > $TOOL; chmod 755 $TOOL; fi
$TOOL same $D/hmipatch $D/hmipatch > /dev/null 2>&1
if [ $? != 0 ]; then say "ERROR: the tool does not run on this unit. Nothing changed."; end; fi
for f in $HMI $ST $RW $RO; do
	if [ ! -f $f ]; then say "ERROR: $f not found on the unit. Nothing changed."; end; fi
done
running() { pidin ar | grep mount_ifs | grep -q "hmi.car.ifs"; }
T=
[ -f $TRY ] && read T < $TRY
HAVE=no
if [ -f $CAR ]; then $TOOL probe $CAR > /dev/null 2>&1; [ $? = 3 ] && HAVE=yes; fi
$TOOL startupprobe $ST >> $R 2>&1; S=$?
say "Patched image on the unit: $HAVE. Start counter: ${T:-none}. Start script check: $S (3 = has the fall back, 5 = has the older one, 0 = can be added)"
if [ $HAVE = yes ]; then
	case "$T" in
	ok)	say "Already installed and confirmed. Nothing to do." ;;
	1|2|3)
		if running; then
			echo ok > $TRY; sync; read T < $TRY
			if [ "$T" = ok ]; then say "The patched image is running. CONFIRMED: it is now permanent (it stays over every restart)."; else say "ERROR: could not write the counter file."; fi
		else
			say "The unit is running the FACTORY image (it fell back after 3 starts). Not confirmed."
			say "Run the undo entry (btcover_files_screen_undo.sh), or this entry after the undo to try again."
		fi ;;
	0)	later "Not restarted yet. Restart (hold the power knob about 10 s), check the unit, then run this again to confirm." ;;
	*)	say "A patched image is on the unit but it is not in use (no counter file). Run the undo entry first." ;;
	esac
	end
fi
if [ $S != 0 -a $S != 3 -a $S != 5 ]; then say "ERROR: the start script of this unit has a shape the tool does not know. Nothing changed."; end; fi
# which file to patch: a confirmed car image (other changes of the owner) or the factory file
SRC=$HMI
if [ -f $CAR ]; then
	case "$T" in
	ok)	SRC=$CAR ;;
	*)	say "ERROR: another screen image is on trial on this unit (counter: ${T:-none}). Confirm or undo that one first. Nothing changed."; end ;;
	esac
fi
say "Patching $SRC (about 1 minute)..."
. $RW
rm -f $CAR.new
$TOOL patch $SRC $CAR.new >> $R 2>&1; P=$?
if [ $P = 4 ]; then
	# Code 4 = the class file inside this screen file was changed by an EARLIER mod and its zip checksum was left at
	# the factory value. "patchmod" accepts that one thing and checks every OTHER file in the screen program and the
	# whole-image checksum, so it goes on for a deliberate change and still stops on damage. A unit without such a
	# mod never gets here (plain "patch" ends with 0).
	say "The screen file carries an earlier mod (class checksum not updated). Checking all other files, then patching..."
	rm -f $CAR.new
	$TOOL patchmod $SRC $CAR.new >> $R 2>&1; P=$?
fi
if [ $P != 0 -o ! -f $CAR.new ]; then
	rm -f $CAR.new; sync
	. $RO
	say "The tool stopped (code $P), see the lines above in the record. Nothing changed."; end
fi
$TOOL probe $CAR.new > /dev/null 2>&1
if [ $? != 3 ]; then rm -f $CAR.new; sync; . $RO; say "ERROR: the new image does not read back as patched. Nothing changed."; end; fi
chmod 755 $CAR.new
if [ $S = 0 -o $S = 5 ]; then
	# Start script. A start script that loses its mode stops the unit from booting even when its content is right.
	# So: the new file starts as "cp -p" of the old one (same mode and owner), only its content is written, and
	# content, mode line, exec bit and shell syntax are all checked before and after the rename.
	GEN=$X/tmp/startup.gen
	rm -f $ST.new $GEN
	mode() { ls -l $1 | while read m rest; do echo $m; done; }
	M0=`mode $ST`
	if [ ! -x $ST -o -z "$M0" ]; then rm -f $CAR.new; sync; . $RO; say "ERROR: the start script of this unit is not executable (mode '$M0'). Nothing changed."; end; fi
	$TOOL startup $ST $GEN >> $R 2>&1; P=$?
	ksh -n $GEN > /dev/null 2>&1; K=$?
	[ -f $ST.before_btcover ] || cp -p $ST $ST.before_btcover
	cp -p $ST $ST.new
	[ $P = 0 -a $K = 0 ] && cat $GEN > $ST.new
	sync
	$TOOL same $ST.new $GEN > /dev/null 2>&1; A=$?
	$TOOL startupprobe $ST.new > /dev/null 2>&1; Q=$?
	$TOOL same $ST $ST.before_btcover > /dev/null 2>&1; B=$?
	M1=`mode $ST.new`; M2=`mode $ST.before_btcover`
	if [ $P != 0 -o $K != 0 -o $A != 0 -o $Q != 3 -o $B != 0 -o "$M1" != "$M0" -o "$M2" != "$M0" -o ! -x $ST.new ]; then
		rm -f $ST.new $CAR.new $GEN; sync
		. $RO
		say "ERROR: the new start script could not be made or checked ($P $K $A $Q $B '$M1' '$M2'). Start script not touched. Nothing changed."; end
	fi
	mv -f $ST.new $ST
	sync
	$TOOL same $ST $GEN > /dev/null 2>&1; A=$?
	M1=`mode $ST`
	if [ $A != 0 -o "$M1" != "$M0" -o ! -x $ST ]; then
		cp -p $ST.before_btcover $ST.new && mv -f $ST.new $ST
		sync   # "cp -p" has put the unit's own mode back; no fixed 0777 (some units have 0755)
		rm -f $CAR.new $GEN; sync
		say "ERROR after replacing the start script ($A '$M1'): the old one was put back. DO NOT RESTART before checking these two lines (both must start with $M0):"
		ls -l $ST $ST.before_btcover; ls -l $ST $ST.before_btcover >> $R 2>&1
		. $RO
		end
	fi
	rm -f $GEN
	say "Start script: fall back block added; content, mode ($M1) and syntax checked (old one kept as startup.before_btcover)."
fi
ls -l $ST >> $R 2>&1
[ -f $CAR ] && mv -f $CAR $CAR.before_btcover
mv -f $CAR.new $CAR
echo 0 > $TRY
sync
T=
read T < $TRY
$TOOL probe $CAR > /dev/null 2>&1; Q=$?
. $RO
if [ "$T" = 0 -a $Q = 3 ]; then
	say "Installed. The factory screen file was not changed."
	later "Restart (hold the power knob about 10 s)."
	later "IMPORTANT: when the unit is up and works, RUN THIS TOOLS ENTRY ONE MORE TIME. Only that makes it permanent."
	later "Without it the unit goes back to the factory screen at the 4th start."
	later "If it does not start well: restart it up to 3 times, the next start uses the factory screen again."
else
	say "ERROR after install (counter '$T', check $Q). Run the undo entry (btcover_files_screen_undo.sh) before restarting."
fi
end
