#!/bin/sh
# hostrun.sh <builddir> <test>... -- run unit tests on the build host.
# Each test runs in its own scratch directory. Exit status 1 if any failed.
#
# hostrun.sh --try <builddir> <program> [<argument>...] -- run gus, a test or a
# benchmark of <builddir> by hand, in the current directory, but with the
# user's settings and documents in <builddir>/home:
#
#     tools/rig/hostrun.sh --try build/me/host gus plan --import tasks.ics
#
# Neither ever touches ~/.gus or ~/gus: HOME and TMPDIR lie in <builddir>.
try=; [ "$1" = --try ] && { try=1; shift; }
B=$(cd "$1" && pwd) || exit 2; shift
GUS_TOP=${GUS_TOP:-$(cd "$(dirname "$0")/../.." && pwd)}; export GUS_TOP
# The compiled help file, as if installed.
GUSLIB=${GUSLIB:-$B/../gen}; export GUSLIB
export HOME TMPDIR
if [ -n "$try" ]; then
	HOME=$B/home TMPDIR=$B/home/tmp; mkdir -p "$TMPDIR" || exit 2
	p=$1; shift
	for d in "$B" "$B/tests" "$B/bench"; do
		[ -f "$d/$p" ] && [ -x "$d/$p" ] && exec "$d/$p" "$@"
	done
	echo "hostrun.sh: no program $p in $B" >&2; exit 2
fi
fail=0
for t in "$@"; do
	d="$B/run/$t"; rm -rf "$d"; mkdir -p "$d/home" "$d/tmp"
	HOME=$d/home TMPDIR=$d/tmp
	if (cd "$d" && "$B/tests/$t" > out.txt 2>&1); then
		tail -n 1 "$d/out.txt"
	else
		cat "$d/out.txt"; echo "FAILED: $t (host)"; fail=1
	fi
done
[ $fail -eq 0 ] && echo "host: all $# tests passed"
exit $fail
