# env.sh -- read by the scripts here: the program in a world that is always the
# same. $1 is the build directory, H an empty home directory below it.
# 2026-10-13 09:40, a Tuesday. It has to lie before the day a file is made:
# relshim.c lets no file be younger.
REL_TIME=1791884400 REL_USER=tester TZ=UTC LC_ALL=C HOME=$H TMPDIR=$H/tmp
GUSLIB=$1/gen LOGNAME=tester USER=tester
export REL_TIME REL_USER TZ LC_ALL HOME TMPDIR GUSLIB LOGNAME USER
unset GUSTERM GUSMEM GUSLPR
mkdir -p "$TMPDIR"
G="env LD_PRELOAD=$1/release/relshim.so $1/release/gus"
