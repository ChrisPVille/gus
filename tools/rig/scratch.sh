#!/bin/sh
# scratch.sh <builddir> <name> -- prints the directory in which tests of this build
# directory keep their files. GUS_SCRATCH=disk: <builddir>/<name>, as it always was.
# GUS_SCRATCH=<directory>: below that. Else below /dev/shm if it is there (a file system
# in memory: nothing goes to a disk), else <builddir>/<name>. One place for each build
# directory, so that two trees do not meet.
B=$(cd "$1" && pwd) || exit 2
case ${GUS_SCRATCH:-} in
disk) echo "$B/$2"; exit 0 ;;
'') r=/dev/shm; [ -d "$r" ] && [ -w "$r" ] || { echo "$B/$2"; exit 0; } ;;
*) r=$GUS_SCRATCH ;;
esac
k=$(printf %s "$B" | cksum | cut -d' ' -f1)
d=$r/gus-$(id -u)/$k/$2
mkdir -p "$d" && chmod 700 "$r/gus-$(id -u)" && echo "$d"
