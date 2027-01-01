#!/bin/sh
# cmmcrun.sh <builddir> <test>... -- run unit tests inside NetBSD on the
# CMMC-68 emulator. The tests are staged into an FFS image that the guest
# mounts read-write at /mnt; each runs in its own directory there, with HOME
# and TMPDIR below it (the guest's own disk is read-only).
# CMMC_FPU=none (or 68881, 68882) chooses the FPU card; t_fpu gets to know it.
B=$(cd "$1" && pwd); shift
HERE=$(cd "$(dirname "$0")" && pwd)
FPU=${CMMC_FPU:-68881}
# A program that is not there is no test passed (dependencies: see the Makefile;
# what a target does not build is left out there, by name).
none=
for t in "$@"; do [ -f "$B/tests/$t" ] || none="$none $t"; done
[ -z "$none" ] || { echo "cmmcrun.sh: no such test program in $B/tests:$none" >&2; echo "FAILED: tests (cmmc)"; exit 2; }
# The emulator runs as fast as one host processor allows and the tests of
# one guest run one after the other: with CMMC_JOBS=n (default: half the
# host's processors, at most 8) the tests are dealt out to n guests.
if [ -z "$CMMC_SHARD" ] && [ $# -gt 3 ]; then
	n=${CMMC_JOBS:-$(( $(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2) / 2 ))}
	[ "$n" -gt 8 ] && n=8
	[ "$n" -gt $# ] && n=$#
	if [ "$n" -gt 1 ]; then
		L=${B%/*}/log; mkdir -p "$L" || exit 2
		i=0; pids=
		while [ $i -lt $n ]; do
			set_i=; k=0
			for t in "$@"; do
				[ $((k % n)) -eq $i ] && set_i="$set_i $t"
				k=$((k + 1))
			done
			# shellcheck disable=SC2086
			CMMC_SHARD=$i sh "$0" "$B" $set_i > "$L/cmmc-$FPU-$i.log" 2>&1 &
			pids="$pids $!"; i=$((i + 1))
		done
		fail=0
		for p in $pids; do wait "$p" || fail=1; done
		i=0
		while [ $i -lt $n ]; do
			grep -v '^cmmc: all ' "$L/cmmc-$FPU-$i.log"; i=$((i + 1))
		done
		[ $fail -eq 0 ] || { echo "FAILED: tests (cmmc)"; exit 1; }
		echo "cmmc: all $# tests passed (FPU card: $FPU)"
		exit 0
	fi
fi
S="$B/stage"; [ "$FPU" = 68881 ] || S="$S-$FPU"
[ -z "$CMMC_SHARD" ] || S="$S-s$CMMC_SHARD"
rm -rf "$S"; mkdir -p "$S/bin" "$S/run" "$S/lib"
# The files of the library directory, as hostrun.sh has them.
for f in gus.hlp english.gsd english.gth english.phr spelltst.gsd spelltst.txt tmpl; do
	[ -e "$B/../gen/$f" ] && cp -R "$B/../gen/$f" "$S/lib/$f"
done
{
	echo 'GUSLIB=/mnt/lib; export GUSLIB'
	echo "GUSTEST_FPU=$FPU; export GUSTEST_FPU"
	echo 'cd /mnt/run; fail=0'
	for t in "$@"; do
		cp "$B/tests/$t" "$S/bin/$t"
		echo "mkdir -p $t/home $t/tmp; cd $t; HOME=/mnt/run/$t/home TMPDIR=/mnt/run/$t/tmp /mnt/bin/$t > out.txt 2>&1; rc=\$?; tail -n 1 out.txt; [ \$rc -eq 0 ] || { cat out.txt; echo \"FAILED: $t (cmmc)\"; fail=1; }; cd ..; rm -rf $t"
	done
	echo '[ $fail -eq 0 ] || exit 1'
	echo "echo \"cmmc: all $# tests passed (FPU card: $FPU)\""
} > "$S/run.sh"
[ -x "$B/gus" ] && cp "$B/gus" "$S/bin/gus"
exec python3 "$HERE/simrun.py" --stage "$S" --image "$S.fs" \
	--sim-arg=-fpu --sim-arg="$FPU" \
	--timeout ${CMMC_TIMEOUT:-1800} 'sh /mnt/run.sh'
