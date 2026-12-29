#!/bin/sh
# cmmcrun.sh <builddir> <test>... -- run unit tests inside NetBSD on the
# CMMC-68 emulator. The tests are staged into an FFS image that the guest
# mounts read-write at /mnt; each runs in its own directory there.
B=$(cd "$1" && pwd); shift
HERE=$(cd "$(dirname "$0")" && pwd)
S="$B/stage"; rm -rf "$S"; mkdir -p "$S/bin" "$S/run"
{
	echo 'cd /mnt/run'
	for t in "$@"; do
		cp "$B/tests/$t" "$S/bin/$t"
		echo "mkdir $t; cd $t; /mnt/bin/$t > out.txt 2>&1; rc=\$?; tail -n 1 out.txt; [ \$rc -eq 0 ] || { cat out.txt; echo \"FAILED: $t (cmmc)\"; touch /mnt/failed; }; cd .."
	done
	echo '[ -f /mnt/failed ] && exit 1'
	echo "echo \"cmmc: all $# tests passed\""
} > "$S/run.sh"
[ -x "$B/gus" ] && cp "$B/gus" "$S/bin/gus"
exec python3 "$HERE/simrun.py" --stage "$S" --image "$B/stage.fs" \
	--timeout ${CMMC_TIMEOUT:-600} 'sh /mnt/run.sh'
