#!/bin/sh
# parts.sh <parts program> <scratch dir> -- prints the document of parts.c with
# all drivers and checks the files with Ghostscript, qpdf and poppler, and with
# the parsers of this directory (pcl.py, marks.py, escp.py).
PARTS=$1; D=$2; T=$(cd "$(dirname "$0")" && pwd); PIC=$T/picture.eps
rm -rf "$D"; mkdir -p "$D/home"
HOME=$(cd "$D/home" && pwd); export HOME
fail=0
bad() { echo "FAILED: $*"; fail=1; }
pages() { pdfinfo "$1" 2> /dev/null | sed -n 's/^Pages: *//p'; }
# print <driver> <file> <picture> [plain]: the file has 4 pages, 7 on a grid.
print() {
	d=$1; f=$2; shift 2
	"$PARTS" "$d" "$@" > "$D/$f" 2> "$D/n" || bad "$f: $(cat "$D/n")"
	n=$(cat "$D/n")
}
for v in "" plain; do
	print ps "p$v.ps" "$PIC" $v
	[ "$n" = 4 ] || bad "$n pages in PostScript"
	print pdf "p$v.pdf" "$PIC" $v
	[ "$n" = 4 ] || bad "$n pages in PDF"
	gs -q -dNOPAUSE -dBATCH -sDEVICE=pdfwrite -o "$D/p$v.gs.pdf" "$D/p$v.ps" \
		> "$D/gs" 2>&1 || bad "gs p$v.ps"
	[ -s "$D/gs" ] && { bad "gs has messages:"; head -20 "$D/gs"; }
	gs -q -dNOPAUSE -dBATCH -sDEVICE=nullpage "$D/p$v.pdf" > "$D/gs" 2>&1 ||
		bad "gs p$v.pdf"
	[ -s "$D/gs" ] && { bad "gs has messages:"; head -20 "$D/gs"; }
	qpdf --check "$D/p$v.pdf" > "$D/qpdf" 2>&1 || { bad qpdf; cat "$D/qpdf"; }
	python3 "$T/marks.py" "$D/p$v.pdf" > "$D/marks" || bad "marks of p$v.pdf"
	for f in "p$v.pdf" "p$v.gs.pdf"; do
		[ "$(pages "$D/$f")" = 4 ] || bad "$f: $(pages "$D/$f") pages"
		# Column by column; the picture only shows in PostScript.
		pdftotext "$D/$f" "$D/$f.txt" || bad "pdftotext $f"
		tr -s ' \n\f' '   ' < "$D/$f.txt" | sed 's/- \([a-z]\)/\1/g' > "$D/$f.flat"
		for w in "Two Columns Columns, page 1 A table, page 1 A picture, page 3" \
			"want kerning. Here a footnote" "Alpha note at the foot of its column." \
			"After the table." "Sideways 3 of 4" "page 3, and page ?" \
			"comprehensive investigations of hyphenation, particularly within narrow columns"; do
			grep -qF "$w" "$D/$f.flat" || bad "$f has no: $w"
		done
	done
	grep -q "INSIDE THE PICTURE" "$D/p$v.gs.pdf.flat" || bad "no picture in p$v.ps"
	grep -q "picture.eps" "$D/p$v.pdf.flat" || bad "no frame in p$v.pdf"
	# Both with the frame.
	print ps "f$v.ps" none.eps $v
	print pcl "f$v.pcl" none.eps $v
	python3 "$T/pcl.py" "$D/f$v.pcl" "$D/f$v.ps" 4 > "$D/pcl" || bad "f$v.pcl"
done
small=$(($(wc -c < "$D/p.pdf") * 100 / $(wc -c < "$D/pplain.pdf")))
[ "$small" -lt 45 ] || bad "compression to $small per cent only"
for d in text fx lq; do
	print $d "p.$d" "$PIC"
	[ "$n" = 7 ] || bad "$n pages with $d"
done
[ "$(tr -dc '\f' < "$D/p.text" | wc -c)" = 6 ] || bad "form feeds in p.text"
for d in fx lq; do
	python3 "$T/escp.py" "$D/p.$d" 7 > "$D/$d.txt" || bad "p.$d"
	grep -q "Here  a  footnote\[1\] is called" "$D/$d.txt" || bad "$d: text"
	grep -q "T h e   T a b l e" "$D/$d.txt" || bad "$d: double width"
done
grep -q '┌─*┬─*┬─*┐' "$D/lq.txt" || bad "lq: line characters"
grep -q '|Item  *|Description  *| Amount|' "$D/fx.txt" || bad "fx: table"
[ $fail -eq 0 ] && echo "parts: $(cat "$D/marks" | cut -d' ' -f2-), PDF $small per cent of plain, all checks passed"
exit $fail
