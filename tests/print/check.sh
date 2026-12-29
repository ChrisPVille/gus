#!/bin/sh
# check.sh <sample program> <scratch dir> -- prints the sample document as
# PostScript and PDF and checks both with Ghostscript, qpdf and poppler.
SAMPLE=$1; D=$2
rm -rf "$D"; mkdir -p "$D"
fail=0
bad() { echo "FAILED: $*"; fail=1; }
pages() { pdfinfo "$1" 2> /dev/null | sed -n 's/^Pages: *//p'; }
size() { pdfinfo "$1" 2> /dev/null | sed -n 's/^Page size: *\([0-9.]* x [0-9.]*\).*/\1/p'; }

for v in "" landscape; do
	s="$D/sample$v"
	"$SAMPLE" ps $v > "$s.ps" 2> "$s.n" || bad "sample ps $v: $(cat "$s.n")"
	n=$(cat "$s.n")
	"$SAMPLE" pdf $v > "$s.pdf" 2> "$s.n2" || bad "sample pdf $v: $(cat "$s.n2")"
	[ "$n" = "$(cat "$s.n2")" ] || bad "page counts of the two jobs differ"
	[ "$n" -ge 15 ] || bad "only $n pages"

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
	qpdf --check "$s.pdf" > "$s.qpdf" 2>&1 ||
		{ bad "qpdf"; cat "$s.qpdf"; }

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

[ $fail -eq 0 ] && echo "print: $n and $(cat "$D/sample.n") pages, all checks passed"
exit $fail
