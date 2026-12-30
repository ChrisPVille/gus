#!/bin/sh
# install.sh -- installs GUS from the directory that this file is in.
#
#   ./install.sh [-p PREFIX] [-d ROOT]      as root for the usual places
#   ./install.sh -u [-p PREFIX] [-d ROOT]   removes it
#
# PREFIX is /usr unless given. ROOT stands in front of it, to install into the
# root of a disk that is being made. Nothing is installed setuid or setgid, and
# the settings and documents of users are never touched.
prefix=/usr root= remove=
usage() { sed -n '2,/^prefix/s/^# *//p' "$0" >&2; exit 2; }
while getopts p:d:u o; do
	case $o in
	p) prefix=$OPTARG ;;
	d) root=$OPTARG ;;
	u) remove=1 ;;
	*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || usage
case $prefix in
/*) ;;
*) echo "install.sh: PREFIX must begin with /" >&2; exit 2 ;;
esac
to=$root${prefix%/}
names="write calc show notes cards cal plan term"

if [ -n "$remove" ]; then
	for n in $names; do
		# Only what is a link to gus.
		if [ -h "$to/bin/gus$n" ] && [ "$(readlink "$to/bin/gus$n")" = gus ]; then
			rm -f "$to/bin/gus$n"
		fi
	done
	rm -f "$to/bin/gus"
	rm -rf "$to/share/gus" "$to/share/doc/gus" "$to/share/examples/gus"
	echo "GUS is removed from $to"
	exit 0
fi

cd "$(dirname "$0")" || exit 1
if [ ! -f bin/gus ] || [ ! -f share/gus/gus.hlp ]; then
	echo "install.sh: bin/gus and share must be beside this script" >&2
	exit 1
fi
set -e
umask 022
mkdir -p "$to/bin"
# A copy under another name first: a session may be running the old one.
cp bin/gus "$to/bin/gus.new"
chmod 755 "$to/bin/gus.new"
mv -f "$to/bin/gus.new" "$to/bin/gus"
for n in $names; do
	if [ -e "$to/bin/gus$n" ] && [ ! -h "$to/bin/gus$n" ]; then
		echo "install.sh: $to/bin/gus$n is not ours and stays" >&2
	else
		rm -f "$to/bin/gus$n"
		ln -s gus "$to/bin/gus$n"
	fi
done
find share -type d | while read -r d; do
	mkdir -p "$to/$d"
done
find share -type f | while read -r f; do
	cp "$f" "$to/$f"
	chmod 644 "$to/$f"
done
echo "GUS is installed in $to; start it with gus"
