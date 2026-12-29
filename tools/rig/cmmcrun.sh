#!/bin/sh
# cmmcrun.sh <builddir> <test>... -- run unit tests inside NetBSD on the
# CMMC-68 emulator. The tests are staged into an FFS image that the guest
# mounts read-write at /mnt; each runs in its own directory there.
# CMMC_FPU=none (or 68881, 68882) chooses the FPU card; t_fpu gets to know it.
B=$(cd "$1" && pwd); shift
HERE=$(cd "$(dirname "$0")" && pwd)
FPU=${CMMC_FPU:-68881}
S="$B/stage"; [ "$FPU" = 68881 ] || S="$S-$FPU"
rm -rf "$S"; mkdir -p "$S/bin" "$S/run" "$S/lib"
[ -f "$B/../gen/gus.hlp" ] && cp "$B/../gen/gus.hlp" "$S/lib/gus.hlp"
for f in english.gsd spelltst.gsd spelltst.txt; do
	[ -f "$B/../gen/$f" ] && cp "$B/../gen/$f" "$S/lib/$f"
done
{
	echo 'GUSLIB=/mnt/lib; export GUSLIB'
	echo "GUSTEST_FPU=$FPU; export GUSTEST_FPU"
	echo 'cd /mnt/run; fail=0'
	for t in "$@"; do
		cp "$B/tests/$t" "$S/bin/$t"
		echo "mkdir $t; cd $t; /mnt/bin/$t > out.txt 2>&1; rc=\$?; tail -n 1 out.txt; [ \$rc -eq 0 ] || { cat out.txt; echo \"FAILED: $t (cmmc)\"; fail=1; }; cd ..; rm -rf $t"
	done
	echo '[ $fail -eq 0 ] || exit 1'
	echo "echo \"cmmc: all $# tests passed (FPU card: $FPU)\""
} > "$S/run.sh"
[ -x "$B/gus" ] && cp "$B/gus" "$S/bin/gus"
exec python3 "$HERE/simrun.py" --stage "$S" --image "$S.fs" \
	--sim-arg=-fpu --sim-arg="$FPU" \
	--timeout ${CMMC_TIMEOUT:-1800} 'sh /mnt/run.sh'
