#!/bin/sh
# show.sh <gus> <scratch dir> -- prints the deck tests/data/print/deck.gs in
# every form as PostScript, PDF and PCL and checks the files with Ghostscript,
# qpdf, poppler and pcl.py, and that all text is on the pages in order.
GUS=$1; D=$2
HERE=$(dirname "$0")
DECK=$(cd "$HERE/../data/print" && pwd)/deck.gs
rm -rf "$D"; mkdir -p "$D/home"
HOME=$(cd "$D/home" && pwd); export HOME
fail=0
bad() { echo "FAILED: $*"; fail=1; }

# form <name> <pages> <width x height> <text>... -- the texts in this order.
form() {
	name=$1; n=$2; size=$3; shift 3
	f=$D/$name
	for t in ps pdf pcl; do
		"$GUS" show --pages "$name" --export $t -o "$f.$t" "$DECK" ||
			bad "gus show --pages $name --export $t"
	done
	gs -q -dNOPAUSE -dBATCH -sDEVICE=nullpage "$f.ps" > "$f.gs" 2>&1 || bad "gs $f.ps"
	[ -s "$f.gs" ] && { bad "gs has messages:"; head -20 "$f.gs"; }
	gs -q -dNOPAUSE -dBATCH -sDEVICE=pdfwrite -o "$f.gs.pdf" "$f.ps" > /dev/null 2>&1 ||
		bad "pdfwrite"
	qpdf --check "$f.pdf" > "$f.qpdf" 2>&1 || { bad "qpdf"; cat "$f.qpdf"; }
	python3 "$HERE/pcl.py" "$f.pcl" "$f.ps" "$n" || bad "$f.pcl"
	for p in "$f.pdf" "$f.gs.pdf"; do
		pdfinfo "$p" > "$f.info" 2> /dev/null
		grep -q "^Pages: *$n\$" "$f.info" || bad "$p: not $n pages"
		pdftotext -raw "$p" "$p.txt" || bad "pdftotext $p"
		tr -s ' \n\f' '   ' < "$p.txt" > "$p.flat"
		python3 - "$p.flat" "$@" <<-'EOT' || bad "text of $p"
		import sys
		t, pos = open(sys.argv[1], encoding="utf-8").read(), 0
		for want in sys.argv[2:]:
		    i = t.find(want, pos)
		    if i < 0:
		        sys.exit("missing or out of order: " + want)
		    pos = i + len(want)
		EOT
	done
	pdfinfo "$f.pdf" | grep -q "^Page size: *$size" || bad "$f.pdf: size"
}

ALL="Pumps for all|The year in numbers|Sales are up|12 per cent|valves, of all|Costs stayed flat (as planned)|For and against|quick|loud|Figures|North|3400|What they say|Best pump ever.|A customer|Code|int main(void)|Orders|May|Aug|Pumps|Valves|Regions|40%|North"
IFS='|'
A4L="841.89 x 595.276"; A4="595.276 x 841.89"
form slides 9 "$A4L" $ALL
form handout2 5 "$A4" $ALL
form handout4 3 "$A4" $ALL
form handout6 2 "$A4" $ALL
form notes 9 "$A4" "Sales are up" "Mention the customer." loud "The noise is a question"

# Text that finds no room is told on standard error; the file is there.
{ echo "%gus show 1"; echo "@slide Many"; i=0
while [ $i -lt 150 ]; do echo "@li item"; i=$((i + 1)); done; } > "$D/lost.gs"
"$GUS" show --export ps -o "$D/lost.ps" "$D/lost.gs" 2> "$D/lost.txt" ||
	bad "gus show with too much text"
grep -q "left out.*slide 1 on, 1 in all" "$D/lost.txt" || bad "no warning"
"$GUS" show --export ps -o "$D/ok.ps" "$DECK" 2> "$D/ok.txt"
[ -s "$D/ok.txt" ] && { bad "a warning without reason:"; cat "$D/ok.txt"; }

[ $fail -eq 0 ] && echo "print: a deck as slides, handouts and notes, all checks passed"
exit $fail
