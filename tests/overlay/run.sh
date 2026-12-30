#!/bin/sh
# run.sh DOSDIR COMPILER ARGUMENT... -- the overlay tests: small programs that
# are linked as GUS.EXE is linked, with less room for the sections.
D=$1; shift
HERE=$(dirname "$0"); O=$D/overlay; WLINK=${WLINK:-wlink}
rm -rf "$O"; mkdir -p "$O"

# build MODULE... -- compiles them.
build() {
	for m in "$@"; do
		OVL_HOT=$HERE/ovltest.hot python3 tools/mk/ovl.py build "$O/$m.obj" "$HERE/$m.c" \
		    "$O/copy/$m.c" $CC -i="$HERE" || exit 1
	done
}

# run NAME AREA MAIN MODULE... -- a section for each module, an overlay area of
# AREA; links, checks and runs $O/NAME.EXE.
run() {
	t=$1; area=$2; main=$3; shift 3; objs=
	for m in "$@"; do objs="$objs $O/$m.obj"; done
	build "$main" "$@"
	python3 tools/mk/ovl.py link "$O/$t.lnk" "$*" "$main" "gate=1" "$O/$main.obj" $objs || exit 1
	sed "s/^option area=.*/option area=$area/" tools/mk/dos.lnk > "$O/$t-dos.lnk"
	"$WLINK" option quiet @"$O/$t-dos.lnk" option map="$O/$t.map" name "$O/$t.EXE" \
		file "$O/$main.obj" @"$O/$t.lnk" || exit 1
	python3 tools/mk/ovl.py check "$O/$t.EXE" "$O/$t.map" "$O/$main.obj" $objs > "$O/$t.txt" ||
		{ cat "$O/$t.txt"; exit 1; }
	(cd "$O" && EMU2_DEBUG=dos EMU2_DEBUG_NAME=$t timeout 120 "$EMU2" "$t.EXE" \
		< /dev/null 2> "$t.err" | tr -d '\r' > "$t.out")
	cat "$O/$t.out"
	tail -n 1 "$O/$t.out" | grep -q '^PASS' || exit 1
}

CC="$*"
run T 22k ovlmain ovlb ovlc ovld
run MANY 6k ovlmany ovlm1 ovlm2 ovlm3 ovlm4
run GATE 24k ovlgate ovlg1 ovlg2 ovlg3
grep -q " calls through gates" "$O/GATE.txt" || { echo "FAILED: no gates in GATE.EXE"; exit 1; }
