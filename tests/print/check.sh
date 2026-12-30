#!/bin/sh
# check.sh <sample program> <scratch dir> -- prints the sample document and
# the report tests/data/print/report.gw as PostScript and PDF and checks both
# with Ghostscript, qpdf and poppler; the PCL file is compared with the
# PostScript one, piece by piece (pcl.py). The report is the fixture of gate G1:
# a 20-page report as PostScript and PDF.
SAMPLE=$1; D=$2
REPORT=$(cd "$(dirname "$0")/../data/print" && pwd)/report.gw
rm -rf "$D"; mkdir -p "$D/home"
# Never the settings and documents of whoever runs this.
HOME=$(cd "$D/home" && pwd); export HOME
fail=0
bad() { echo "FAILED: $*"; fail=1; }
pages() { pdfinfo "$1" 2> /dev/null | sed -n 's/^Pages: *//p'; }
size() { pdfinfo "$1" 2> /dev/null | sed -n 's/^Page size: *\([0-9.]* x [0-9.]*\).*/\1/p'; }

# print_both <base> <least pages> [argument] -- prints to <base>.ps and
# <base>.pdf, checks the files and sets n to the number of pages.
print_both() {
	s=$1; least=$2; shift 2
	"$SAMPLE" ps "$@" > "$s.ps" 2> "$s.n" || bad "sample ps $*: $(cat "$s.n")"
	n=$(cat "$s.n")
	"$SAMPLE" pdf "$@" > "$s.pdf" 2> "$s.n2" || bad "sample pdf $*: $(cat "$s.n2")"
	[ "$n" = "$(cat "$s.n2")" ] || bad "page counts of the two jobs differ"
	[ "$n" -ge "$least" ] || bad "only $n pages"

	gs -q -dNOPAUSE -dBATCH -sDEVICE=nullpage "$s.ps" > "$s.gs" 2>&1 ||
		bad "gs $s.ps"
	[ -s "$s.gs" ] && { bad "gs has messages:"; head -20 "$s.gs"; }
	gs -q -dNOPAUSE -dBATCH -sDEVICE=pdfwrite -o "$s.gs.pdf" "$s.ps" \
		> /dev/null 2>&1 || bad "pdfwrite"
	for f in "$s.pdf" "$s.gs.pdf"; do
		[ "$(pages "$f")" = "$n" ] || bad "$f: $(pages "$f") pages, not $n"
	done
	grep -q "^%%Pages: $n\$" "$s.ps" || bad "%%Pages"
	[ "$(grep -c '^%%Page: ' "$s.ps")" = "$n" ] || bad "%%Page comments"
	"$SAMPLE" pcl "$@" > "$s.pcl" 2> "$s.n3" || bad "sample pcl $*: $(cat "$s.n3")"
	python3 "$(dirname "$0")/pcl.py" "$s.pcl" "$s.ps" "$n" || bad "$s.pcl"
	qpdf --check "$s.pdf" > "$s.qpdf" 2>&1 ||
		{ bad "qpdf"; cat "$s.qpdf"; }
}

for v in "" landscape; do
	print_both "$D/sample$v" 15 $v

	# The text of all chapters in order, from both files.
	for f in "$s.pdf" "$s.gs.pdf"; do
		pdftotext -layout "$f" "$f.txt" || bad "pdftotext $f"
		tr -s ' \n\f' '   ' < "$f.txt" > "$f.flat"
		python3 - "$f.flat" "$n" <<-'EOF' || bad "text of $f"
		import sys
		t, n = open(sys.argv[1], encoding="utf-8").read(), sys.argv[2]
		pos = 0
		for c in range(1, 10):
		    for p in ("Chapter %d opens here", "words of chapter %d say",
		              "What chapter %d lists", "\u2022 The bullet stands",
		              "1. The numbered item %d has", "The table of chapter %d",
		              "Item Description Amount",
		              "the line printer in room %d", "Remarks on chapter %d",
		              "Closing words of chapter %d follow"):
		        want = p % c if "%d" in p else p
		        i = t.find(want, pos)
		        if i < 0:
		            sys.exit("missing or out of order: " + want)
		        pos = i
		    for p in ("Note of chapter %d on escapes: parentheses ( and ) end",
		              "Table note %d sits at the foot"):
		        if p % c not in t:
		            sys.exit("missing: " + p % c)
		if "Page %s of %s" % (n, n) not in t:
		    sys.exit("no page count in the footer")
		EOF
	done
done
[ "$(size "$D/sample.pdf")" = "595.276 x 841.89" ] || bad "size $(size "$D/sample.pdf")"
[ "$(size "$D/samplelandscape.pdf")" = "792 x 612" ] || bad "landscape size"

print_both "$D/report" 19 "$REPORT"
[ "$n" -le 22 ] || bad "report: $n pages"
[ "$(size "$D/report.pdf")" = "595.276 x 841.89" ] || bad "size of the report"
for f in "$D/report.pdf" "$D/report.gs.pdf"; do
	pdftotext -layout "$f" "$f.txt" || bad "pdftotext $f"
	python3 "$(dirname "$0")/report.py" "$REPORT" "$f.txt" "$n" ||
		bad "text of $f"
done

# Characters outside ASCII: what both files show is what the document says. Each
# glyph must be there: what a font lacks has no width in the page of gs.
R=$n
print_both "$D/latin" 1 "$(dirname "$REPORT")/latin.gw"
for f in "$D/latin.pdf" "$D/latin.gs.pdf"; do
	pdftotext -raw -enc UTF-8 "$f" "$f.txt" || bad "pdftotext $f"
	python3 "$(dirname "$0")/latin.py" "$(dirname "$REPORT")/latin.gw" "$f.txt" ||
		bad "text of $f"
done
pdfinfo "$D/latin.pdf" | grep -q "^Title: *Grüße aus Köln – €\$" ||
	bad "title: $(pdfinfo "$D/latin.pdf" | head -1)"
n=$R

[ $fail -eq 0 ] && echo "print: $(cat "$D/sample.n"), $(cat "$D/samplelandscape.n") and $n pages, all checks passed"
exit $fail
