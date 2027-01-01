#!/bin/sh
# dosrun.sh <builddir> <test>... -- run DOS unit tests under emu2 (8086 +
# DOS emulator). Each test runs with a scratch directory as drive C:.
# Test names longer than 8 characters are copied to T<n>.EXE.
ONE=; [ "$1" = --one ] && { ONE=1; shift; }
B=$(cd "$1" && pwd); shift
EMU2=${EMU2:-emu2}
# The tests do not depend on one another: DOS_JOBS of them run at a time
# (default: three quarters of the host's processors; each keeps one busy).
J=${DOS_JOBS:-$(( $(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2) * 3 / 4 ))}
[ "$J" -lt 1 ] && J=1
# These take the longest, 15 to 45 s: they begin first, so that none is left alone
# at the end. One that is missing here only costs time.
LONG="t_recidx t_desk_files t_calc_ui t_calc_file t_calc_rui t_wr_find t_notes t_cards t_wr_note t_wr t_plan_ui t_wr_struc t_show"
one() {
	t=$1; n=$2
	d="$B/run/$t"; rm -rf "$d"; mkdir -p "$d"
	cp "$B/tests/$t.exe" "$d/T$n.EXE"
	# On DOS shared files lie in the program's directory.
	[ -f "$B/../gendos/gus.hlp" ] && cp "$B/../gendos/gus.hlp" "$d/GUS.HLP"
	case $t in t_spell*)
		cp "$B/../gen/english.gsd" "$d/ENGLISH.GSD"
		cp "$B/../gen/spelltst.gsd" "$d/SPELLTST.GSD"
		cp "$B/../gen/spelltst.txt" "$d/SPELLTST.TXT" ;;
	t_wr_style) cp "$B/../gen/english.phr" "$d/ENGLISH.PHR" ;;
	t_wr_thes) cp "$B/../gen/english.gth" "$d/ENGLISH.GTH" ;;
	esac
	if (cd "$d" && EMU2_DRIVE_C="$d" EMU2_DEFAULT_DRIVE=C EMU2_CWD='C:\' \
	    timeout ${DOS_TIMEOUT:-300} "$EMU2" "T$n.EXE" < /dev/null > out.txt 2> err.txt) &&
	    tail -n 1 "$d/out.txt" | grep -q '^PASS'; then
		tail -n 1 "$d/out.txt" | tr -d '\r' > "$d/result.txt"
	else
		{ tr -d '\r' < "$d/out.txt"; tail -n 5 "$d/err.txt"
		  echo "FAILED: $t (dos)"; } > "$d/result.txt"
	fi
}
[ -n "$ONE" ] && { one "$1" "$2"; exit 0; }
# A program that is not there is no test passed (dependencies: see the Makefile;
# what a target does not build is left out there, by name).
none=
for t in "$@"; do [ -f "$B/tests/$t.exe" ] || none="$none $t.exe"; done
[ -z "$none" ] || { echo "dosrun.sh: no such test program in $B/tests:$none" >&2; echo "FAILED: tests (dos)"; exit 2; }
n=0
for t in "$@"; do
	n=$((n + 1))
	case " $LONG " in *" $t "*) echo "0 $t $n" ;; *) echo "1 $t $n" ;; esac
done | sort -s -n -k 1,1 | cut -d ' ' -f 2- | xargs -P "$J" -L 1 "$0" --one "$B"
fail=0
for t in "$@"; do
	[ -s "$B/run/$t/result.txt" ] || { echo "FAILED: $t (dos): it left no result"; fail=1; continue; }
	cat "$B/run/$t/result.txt"
	grep -q '^FAILED' "$B/run/$t/result.txt" && fail=1
done
[ $fail -eq 0 ] && echo "dos: all $# tests passed"
exit $fail
