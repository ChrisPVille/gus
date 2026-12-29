#!/bin/sh
# sizes.sh <build> <m68k-size> -- code and data per library, both targets.
B=$1; MSIZE=$2
echo "cmmc68 (bytes: text data bss) per library"
for d in "$B"/cmmc/obj/src/*/; do
	[ -d "$d" ] || continue
	$MSIZE "$d"*.o 2>/dev/null | awk -v n="$(basename "$d")" \
	    'NR>1 {t+=$1; d+=$2; b+=$3} END {printf "  %-8s %8d %7d %7d\n", n, t, d, b}'
done
[ -f "$B/cmmc/gus" ] && $MSIZE "$B/cmmc/gus" | awk 'NR>1 {printf "  %-8s %8d %7d %7d\n", "gus", $1, $2, $3}'
echo "dos (bytes of object files) per library"
for d in "$B"/dos/obj/src/*/; do
	[ -d "$d" ] || continue
	printf "  %-8s %8d\n" "$(basename "$d")" "$(cat "$d"*.obj | wc -c)"
done
[ -f "$B/dos/gus.exe" ] && printf "  %-8s %8d\n" gus.exe "$(wc -c < "$B/dos/gus.exe")"
exit 0
