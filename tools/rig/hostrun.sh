#!/bin/sh
# hostrun.sh <builddir> <test>... -- run unit tests on the build host.
# Each test runs in its own scratch directory. Exit status 1 if any failed.
B=$(cd "$1" && pwd); shift
GUS_TOP=${GUS_TOP:-$(cd "$(dirname "$0")/../.." && pwd)}; export GUS_TOP
# The compiled help file, as if installed.
GUSLIB=${GUSLIB:-$B/../gen}; export GUSLIB
fail=0
for t in "$@"; do
	d="$B/run/$t"; rm -rf "$d"; mkdir -p "$d"
	if (cd "$d" && "$B/tests/$t" > out.txt 2>&1); then
		tail -n 1 "$d/out.txt"
	else
		cat "$d/out.txt"; echo "FAILED: $t (host)"; fail=1
	fi
done
[ $fail -eq 0 ] && echo "host: all $# tests passed"
exit $fail
