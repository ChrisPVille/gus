#!/bin/sh
# hostrun.sh <builddir> <test>... -- run unit tests on the build host.
# Each test runs in its own scratch directory, HOST_JOBS of them at a time.
# Exit status 1 if any failed.
#
# hostrun.sh --try <builddir> <program> [<argument>...] -- run gus, a test or a
# benchmark of <builddir> by hand, in the current directory, but with the
# user's settings and documents in <builddir>/home:
#
#     tools/rig/hostrun.sh --try build/me/host gus plan --import tasks.ics
#
# Neither ever touches ~/.gus or ~/gus: HOME and TMPDIR lie in <builddir>.
try=; [ "$1" = --try ] && { try=1; shift; }
ONE=; [ "$1" = --one ] && { ONE=$2; shift 2; }
B=$(cd "$1" && pwd) || exit 2; shift
GUS_TOP=${GUS_TOP:-$(cd "$(dirname "$0")/../.." && pwd)}; export GUS_TOP
# The compiled help file, as if installed.
GUSLIB=${GUSLIB:-$B/../gen}; export GUSLIB
export HOME TMPDIR
# A pointer to an automatic that is used after its function returned is an error.
ASAN_OPTIONS=detect_stack_use_after_return=1${ASAN_OPTIONS:+:$ASAN_OPTIONS}; export ASAN_OPTIONS
if [ -n "$try" ]; then
	HOME=$B/home TMPDIR=$B/home/tmp; mkdir -p "$TMPDIR" || exit 2
	p=$1; shift
	for d in "$B" "$B/tests" "$B/bench"; do
		[ -f "$d/$p" ] && [ -x "$d/$p" ] && exec "$d/$p" "$@"
	done
	echo "hostrun.sh: no program $p in $B" >&2; exit 2
fi
# The tests do not depend on one another: HOST_JOBS of them run at a time (default:
# the number of processors; 1: one after the other). What they say comes in the order
# of the command line.
J=${HOST_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)}
case $J in ''|*[!0-9]*|0*) echo "hostrun.sh: HOST_JOBS=$J is no number from 1 on" >&2; exit 2;; esac
one() {
	t=$1; d="$B/run/$t"
	# Another run with this build directory waits here until its turn.
	exec 9> "$B/run/$t.lock"; command -v flock > /dev/null && flock 9
	rm -rf "$d"; mkdir -p "$d/home" "$d/tmp"
	HOME=$d/home TMPDIR=$d/tmp
	if (cd "$d" && "$B/tests/$t" > out.txt 2>&1 9>&-); then
		tail -n 1 "$d/out.txt" > "$R/$t"
	else
		{ cat "$d/out.txt"; echo "FAILED: $t (host)"; } > "$R/$t"
		: > "$R/failed"
	fi
	exec 9>&-
}
[ -n "$ONE" ] && { R=$ONE; one "$1"; exit 0; }
# A program that is not there is no test passed (dependencies: see the Makefile;
# what a target does not build is left out there, by name).
none=
for t in "$@"; do [ -f "$B/tests/$t" ] || none="$none $t"; done
[ -z "$none" ] || { echo "hostrun.sh: no such test program in $B/tests:$none" >&2; echo "FAILED: tests (host)"; exit 2; }
mkdir -p "$B/run" && R=$(mktemp -d "$B/run/results.XXXXXX") || exit 2
trap 'rm -rf "$R"' EXIT
trap 'exit 130' INT TERM
# The longest, 10 to 30 s, begin first, so that none is left alone at the end.
LONG="t_lkser t_desk_files t_calc_ui t_calc_rui t_tui_loop t_notes t_wr_find t_wr_struc t_cards t_wr_note t_show t_plan_ui t_docpow t_desk_pack t_wr"
first() {
	for t in "$@"; do
		case " $LONG " in *" $t "*) echo "0 $t" ;; *) echo "1 $t" ;; esac
	done | sort -s -n -k 1,1 | cut -d ' ' -f 2
}
[ "$J" -gt 1 ] && first "$@" | xargs -P "$J" -n 1 "$0" --one "$R" "$B"
for t in "$@"; do
	[ "$J" -gt 1 ] || one "$t"
	cat "$R/$t" || { echo "FAILED: $t (host)"; : > "$R/failed"; }
done
[ -e "$R/failed" ] && exit 1
echo "host: all $# tests passed"
