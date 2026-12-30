#!/bin/sh
# latin.sh <gus> <scratch dir> -- letters with accents from every module that
# prints: a name has to be in the PDF file, in PostScript as Ghostscript reads it,
# in PCL (Windows Latin 1) and in the pages of a line printer, in UTF-8 and with
# print.charset in code page 850 and in ASCII.
GUS=$1; D=$2
rm -rf "$D"; mkdir -p "$D/home/.gus"
D=$(cd "$D" && pwd)
HOME=$D/home; export HOME
INI=$HOME/.gus/gus.ini
fail=0
bad() { echo "FAILED: $*"; fail=1; }
NAME='J\374rgen \305s\366'          # in the set of the suite
UTF='Jürgen Åsö'

# has <file> <word in printf's escapes> -- both words of it, on any line
has() {
	for w in $2; do
		LC_ALL=C grep -aqF "$(printf "$w")" "$1" || return 1
	done
}

# check <name> <argument>... -- the arguments are those of gus before the file
check() {
	n=$1 f=$2; shift 2
	T=text; case $1 in cards|cal|plan) T=prn;; esac
	: > "$INI"
	for x in pdf ps pcl $T; do
		"$GUS" "$@" --export $x -o "$D/$n.$x" "$f" 2> "$D/err" ||
			{ bad "$n: export $x: $(cat "$D/err")"; return; }
	done
	gs -q -dNOPAUSE -dBATCH -sDEVICE=pdfwrite -o "$D/$n.gs.pdf" "$D/$n.ps" \
		> "$D/err" 2>&1 || bad "$n: gs: $(head -3 "$D/err")"
	for p in "$D/$n.pdf" "$D/$n.gs.pdf"; do
		pdftotext -enc UTF-8 "$p" "$p.txt"
		has "$p.txt" "$UTF" || bad "$n: not in $p"
	done
	has "$D/$n.pcl" "$NAME" || bad "$n: not in the PCL file"
	has "$D/$n.$T" "$UTF" || bad "$n: not in the lines"
	echo print.charset=cp850 > "$INI"
	"$GUS" "$@" --export $T -o "$D/$n.850" "$f"
	has "$D/$n.850" 'J\201rgen \217s\224' || bad "$n: not in code page 850"
	echo print.charset=ascii > "$INI"
	"$GUS" "$@" --export $T -o "$D/$n.asc" "$f"
	has "$D/$n.asc" 'Jurgen Aso' || bad "$n: not in ASCII"
}

put() { printf "$1" > "$D/$2"; }

put "%%gus write 1\n@p Dear $NAME\n" l.gw
check write "$D/l.gw" write
put "$NAME,12\nOther,7\n" l.csv
: > "$INI"
"$GUS" calc --import csv --export gc -o "$D/l.gc" "$D/l.csv" || bad "calc import"
check calc "$D/l.gc" calc
put "# $NAME\n\n- $NAME\n" l.md
"$GUS" show --import md --export gs -o "$D/l.gs" "$D/l.md" || bad "show import"
check show "$D/l.gs" show
check handout "$D/l.gs" show --pages handout2
put "BEGIN:VCARD\nVERSION:2.1\nN:\305s\366;J\374rgen\nFN:$NAME\nADR:;;1 Road;Town;;;\nEND:VCARD\n" l.vcf
"$GUS" cards --import vcf "$D/c.grf" < "$D/l.vcf" > /dev/null || bad "cards import"
check cards "$D/c.grf" cards
check labels "$D/c.grf" cards --labels
check envelopes "$D/c.grf" cards --envelopes dl
put "BEGIN:VCALENDAR\nVERSION:2.0\nBEGIN:VEVENT\nUID:1\nDTSTART:20261229T100000\nDTEND:20261229T110000\nSUMMARY:$NAME\nEND:VEVENT\nEND:VCALENDAR\n" l.ics
"$GUS" cal --import ics "$D/e.grf" < "$D/l.ics" > /dev/null || bad "cal import"
check cal "$D/e.grf" cal --from 2026-12-29 --view agenda
"$GUS" plan --add "$(printf "$NAME")" "$D/p.grf" > /dev/null || bad "plan add"
check plan "$D/p.grf" plan --view list
[ $fail -eq 0 ] && echo "print: accents from six modules, all checks passed"
exit $fail
