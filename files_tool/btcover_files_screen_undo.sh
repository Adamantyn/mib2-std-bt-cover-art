#!/bin/ksh
# btcover_files, screen step undo: takes the patched screen image out of use. The factory screen file was never changed.
#   - a screen image that was there before (tsd.mibstd2.hmi.car.ifs.before_btcover) comes back and stays confirmed;
#   - otherwise the patched copy and the counter file are removed: the unit uses the factory screen file.
#   - the start script goes back to startup.before_btcover ONLY when no car image is left and that file exists.
CARD=$i
[ -z "$CARD" ] && CARD=/media/mp000
X=$BTCOVER_TEST_ROOT
D=$CARD/btcover_files
CAR=$X/tsd/hmi/tsd.mibstd2.hmi.car.ifs
TRY=$X/tsd/var/carifs.try
ST=$X/tsd/bin/system/startup
RW=$X/tsd/etc/persistence/esd/scripts/util_mount.sh
RO=$X/tsd/etc/persistence/esd/scripts/util_mount_ro.sh
TOOL=$X/tmp/hmipatch
[ -n "$BTCOVER_TEST_TOOL" ] && TOOL=$BTCOVER_TEST_TOOL
n=1
while [ -f $D/screen_undo$n.txt ]; do n=$((n+1)); done
R=$D/screen_undo$n.txt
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
say "screen step undo"
if [ ! -f $D/hmipatch -o ! -f $RW -o ! -f $RO ]; then say "ERROR: tool or unit helper scripts missing. Nothing changed."; end; fi
if [ -z "$BTCOVER_TEST_TOOL" ]; then cat $D/hmipatch > $TOOL; chmod 755 $TOOL; fi
HAVE=no
if [ -f $CAR ]; then $TOOL probe $CAR > /dev/null 2>&1; [ $? = 3 ] && HAVE=yes; fi
if [ $HAVE != yes ]; then say "No patched image of this tool on the unit. Nothing changed."; end; fi
. $RW
if [ -f $CAR.before_btcover ]; then
	mv -f $CAR.before_btcover $CAR
	echo ok > $TRY
	sync
	say "The screen image from before is back (confirmed). Restart."
else
	rm -f $TRY
	rm -f $CAR
	sync
	say "Patched image and counter removed: the unit uses the factory screen file."
	if [ -f $ST.before_btcover ]; then
		$TOOL startupprobe $ST.before_btcover > /dev/null 2>&1
		if [ $? = 0 ]; then
			M0=`ls -l $ST | while read m rest; do echo $m; done`
			cp -p $ST.before_btcover $ST.new; sync
			M1=`ls -l $ST.new | while read m rest; do echo $m; done`
			if $TOOL same $ST.new $ST.before_btcover > /dev/null 2>&1 && [ -n "$M0" -a "$M1" = "$M0" -a -x $ST.new ] && ksh -n $ST.new > /dev/null 2>&1; then mv -f $ST.new $ST; fi
			rm -f $ST.new
			sync
			M1=`ls -l $ST | while read m rest; do echo $m; done`
			if $TOOL same $ST $ST.before_btcover > /dev/null 2>&1 && [ "$M1" = "$M0" -a -x $ST ]; then rm -f $ST.before_btcover; say "Start script: the old one is back (content and mode $M1 checked)."; else say "Start script left as it is, mode $M1 (the fall back block does nothing without the patched image)."; fi
		fi
	fi
	later "Restart."
fi
ls -l $ST >> $R 2>&1
sync
. $RO
end
