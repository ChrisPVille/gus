#!/bin/sh
# dosrun.sh <builddir> <test>... -- run DOS unit tests under emu2 (8086 +
# DOS emulator). Each test runs with a scratch directory as drive C:.
# Test names longer than 8 characters are copied to T<n>.EXE.
B=$(cd "$1" && pwd); shift
EMU2=${EMU2:-emu2}
fail=0; n=0
for t in "$@"; do
	n=$((n + 1))
	d="$B/run/$t"; rm -rf "$d"; mkdir -p "$d"
	cp "$B/tests/$t.exe" "$d/T$n.EXE"
	# On DOS shared files lie in the program's directory.
	[ -f "$B/../gen/gus.hlp" ] && cp "$B/../gen/gus.hlp" "$d/GUS.HLP"
	case $t in t_spell*)
		cp "$B/../gen/english.gsd" "$d/ENGLISH.GSD"
		cp "$B/../gen/spelltst.gsd" "$d/SPELLTST.GSD"
		cp "$B/../gen/spelltst.txt" "$d/SPELLTST.TXT" ;;
	esac
	if (cd "$d" && EMU2_DRIVE_C="$d" EMU2_DEFAULT_DRIVE=C EMU2_CWD='C:\' \
	    timeout ${DOS_TIMEOUT:-300} "$EMU2" "T$n.EXE" < /dev/null > out.txt 2> err.txt) &&
	    tail -n 1 "$d/out.txt" | grep -q '^PASS'; then
		tail -n 1 "$d/out.txt" | tr -d '\r'
	else
		tr -d '\r' < "$d/out.txt"; tail -n 5 "$d/err.txt"
		echo "FAILED: $t (dos)"; fail=1
	fi
done
[ $fail -eq 0 ] && echo "dos: all $# tests passed"
exit $fail
