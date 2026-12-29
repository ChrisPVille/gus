#!/bin/sh
# run.sh DOSDIR COMPILER ARGUMENT... -- the overlay test: links four files as
# GUS.EXE is linked, with an area for one section and a bit, and runs them.
D=$1; shift
HERE=$(dirname "$0"); O=$D/overlay
rm -rf "$O"; mkdir -p "$O"
for m in ovlmain ovlb ovlc ovld; do
	OVL_HOT=$HERE/ovltest.hot python3 mk/ovl.py build "$O/$m.obj" "$HERE/$m.c" "$O/copy/$m.c" \
	    "$@" -i="$HERE" || exit 1
done
python3 mk/ovl.py link "ovlb ovlc ovld" "" "$O"/ovl[bcd].obj > "$O/ovl.lnk" || exit 1
sed 's/^option area=.*/option area=22k/' mk/dos.lnk > "$O/dos.lnk"
wlink option quiet @"$O/dos.lnk" option map="$O/t.map" name "$O/T.EXE" \
	file "$O/ovlmain.obj" @"$O/ovl.lnk" || exit 1
python3 mk/ovl.py check "$O/T.EXE" "$O/t.map" "$O"/ovl*.obj > "$O/check.txt" ||
	{ cat "$O/check.txt"; exit 1; }
cd "$O" && EMU2_DEBUG=dos EMU2_DEBUG_NAME=t timeout 120 "$EMU2" T.EXE < /dev/null 2> err.txt |
	tr -d '\r' > out.txt
cat out.txt; tail -n 1 out.txt | grep -q '^PASS'
