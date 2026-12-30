#!/bin/sh
# write.sh <gus> <scratch dir> -- prints documents of Write that have a
# structure: contents, references, an index, tables that go over a page,
# sections, pictures, hyphenation. Checks the PostScript and PDF files with
# Ghostscript, qpdf and poppler, and where the text is on the pages.
GUS=$1; D=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$D"; mkdir -p "$D/home"; D=$(cd "$D" && pwd)
HOME=$D/home; export HOME
case $GUS in /*) ;; *) GUS=$PWD/$GUS;; esac
cp "$HERE/picture.eps" "$D/pic.eps"
fail=0
bad() { echo "FAILED: $*"; fail=1; }

# make <name> [option]... -- x.gw to x.ps, x.pdf, x.txt (per page)
make_() {
	f=$D/$1; shift
	for t in ps pdf pcl; do
		"$GUS" write --export $t --date 2026-01-02 "$@" -o "$f.$t" "$f.gw" ||
			bad "gus write --export $t $f.gw"
	done
	gs -q -dNOPAUSE -dBATCH -sDEVICE=nullpage "$f.ps" > "$f.gs" 2>&1 || bad "gs $f.ps"
	[ -s "$f.gs" ] && { bad "gs has messages:"; head -20 "$f.gs"; }
	qpdf --check "$f.pdf" > "$f.qpdf" 2>&1 || { bad "qpdf"; cat "$f.qpdf"; }
	pdftotext -layout "$f.pdf" "$f.txt" || bad "pdftotext $f.pdf"
	pdftotext -bbox "$f.pdf" "$f.box" 2> /dev/null || bad "pdftotext -bbox $f.pdf"
	qpdf --qdf --object-streams=disable "$f.pdf" "$f.qdf" 2> /dev/null
}

many() { i=1; while [ $i -le $1 ]; do echo "$2" | sed "s/#/$i/g"; i=$((i + 1)); done; }
LONG="@p Paragraph # goes on for some lines so that the pages fill up: the quick brown fox jumps over the lazy dog, and the dog does not mind that at all, being lazy and rather old."

# ---- contents, references, index, tables, footnotes, a picture ----
{
cat <<'EOT'
%gus write 1
%title Mills
%author Ann Lee
%page a4 margins=25mm
@title Mills by \f{author}
@toc levels=2
@toc1 Old	99
@h1 Water\f{xe Water}\f{bm water}
@p See \f{ref wind} on page \f{pageref wind}, and note \f{noteref late}.\fn{First note.}\fn{Second note.}
@h2 Wheels
@p A wheel\f{xe Water:Wheels} turns.
EOT
many 30 "$LONG"
cat <<'EOT'
@h1 Wind\f{bm wind}
@h3 Sails
@p Sails\f{xe Sails} and more\fn{Late note.}\f{bm late}. \f{xe Water}
@table cols=30mm,*,25mm align=l,l,-
@th Number	Name	Price
EOT
many 60 "@tr #	Item # with a name that is so long that it needs two lines in its narrow cell, even here	1.50"
cat <<'EOT'
@tr Sum	of all	=SUM(ABOVE)
@tr Twice	that	=C62*2
@image w=60mm h=60mm	pic.eps
@caption A picture
@p Behind it\f{xe Sails}.
@h1 Index
@index cols=2
@index end
@p The end.
EOT
} > "$D/mills.gw"
make_ mills
python3 - "$D/mills" <<'EOT' || bad "mills"
import re, sys
f = sys.argv[1]
page = open(f + ".txt", encoding="utf-8").read().split("\f")[:-1]
flat = [" ".join(p.split()) for p in page]
bad = []
def need(ok, what):
    if not ok:
        bad.append(what)
def on(text):
    return [i + 1 for i, p in enumerate(flat) if text in p]
need("Mills by Ann Lee" in flat[0], "author")
# The contents say where the headings are.
where = {h: [n for n in on(h) if re.search(r"^ *" + h + " *$", page[n - 1], re.M)]
         for h in ("Water", "Wheels", "Wind", "Index")}
for h, w in where.items():
    m = re.search(r"^ *" + h + r" +(\d+)$", page[0], re.M)
    need(m and w and int(m.group(1)) == w[0], "contents: %s %s %s" % (h, m and m.group(0), w))
need("Old" not in flat[0] and "Sails" not in flat[0], "old or too deep entries")
w = where["Wind"][0] if where["Wind"] else 0
need("See Wind on page %d, and note 3.1,2" % w in flat[0], "references: " + flat[0][:300])
need("1 First note." in flat[0] and "2 Second note." in flat[0], "footnotes")
# The table goes over several pages with its header on each.
rows = [n for n in range(1, len(page) + 1) if "Item " in flat[n - 1]]
need(len(rows) >= 3, "table pages %s" % rows)
for n in rows:
    need("Number Name Price" in flat[n - 1], "no header on page %d" % n)
need(re.search(r"Sum\s+of all\s+90\.00", " ".join(flat)), "sum")
need(re.search(r"Twice\s+that\s+180\.00", " ".join(flat)), "sum of a sum")
need("=SUM" not in " ".join(flat), "a formula is printed")
last = " ".join(p for p in flat if "Wheels, 1" in p) or "none"
s = on("Behind it")[0]
need("Sails, %d, %d" % (w, s) in last, "index: " + last)
need("Water, 1-%d" % w in last and "Wheels, 1" in last, "index of parts: " + last)
need(last.find("Sails,") < last.find("Water,"), "index is not sorted")
pdf = open(f + ".qdf", "rb").read().decode("latin-1")
need(pdf.count("/Subtype /Link") >= 6, "%d links" % pdf.count("/Subtype /Link"))
for t in ("Water", "Wheels", "Wind", "Sails", "Index"):
    need("/Title (%s)" % t in pdf, "outline: " + t)
sys.exit("\n".join(bad) if bad else 0)
EOT
grep -q "INSIDE THE PICTURE" "$D/mills.ps" || bad "the picture is not in mills.ps"

# ---- sections ----
{
echo "%gus write 1"
echo "%page a4 margins=25mm"
echo "%header |Front|"
many 3 "$LONG"
echo "@section start=here cols=2 gutter=8mm line=0.5mm"
many 24 "@p Column text # begins here and it fills some narrow lines so that it goes on and on."
printf '@section start=page restart=1\ta5 landscape top=15mm bottom=15mm left=20mm right=20mm\tWide||\t|Page &p|\n'
echo "@p On a wide page."
printf '@section start=odd\ta4\t\t|&p|\n'
echo "@h1 Tail"
} > "$D/sect.gw"
make_ sect
pdfinfo -f 1 -l 9 "$D/sect.pdf" | grep "size:" > "$D/sect.sizes"
python3 - "$D/sect" <<'EOT' || bad "sect"
import re, sys
f = sys.argv[1]
page = open(f + ".txt", encoding="utf-8").read().split("\f")[:-1]
flat = [" ".join(p.split()) for p in page]
size = [re.findall(r"[\d.]+", l)[1:] for l in open(f + ".sizes")]
bad = []
if "Front" not in flat[0]: bad.append("header")
box = open(f + ".box").read()
first = box.split("<page ")[1]
xs = [float(x) for x in re.findall(r'xMin="([\d.]+)"[^>]*>Column<', first)]
if not (min(xs) < 100 and max(xs) > 300):
    bad.append("no two columns: %s" % xs)
wide = [i for i, p in enumerate(flat) if "On a wide page." in p]
if not wide or "Page 1" not in flat[wide[0]] or "Wide" not in flat[wide[0]]:
    bad.append("restarted section: %s" % flat)
elif [round(float(x)) for x in size[wide[0]]] != [595, 420]:
    bad.append("paper %s" % size[wide[0]])
elif len(page) != wide[0] + 3 or "Tail" not in flat[-1] or "3" not in flat[-1]:
    bad.append("odd page: %s" % flat[wide[0]:])
sys.exit("\n".join(bad) if bad else 0)
EOT

# ---- widows, keep with next ----
i=30
while [ $i -le 38 ]; do		# the paragraph ends at every place of a page
	{ echo "%gus write 1"; echo "%page a4 margins=25mm"
	many $i "@p:k Line #"
	echo "@p Aaa Bbb \b{one} the quick brown fox jumps over the lazy dog, and the dog does not mind that at all, being lazy and rather old, and then the fox does it once more because it likes to jump, and that is all it wants to do on this day, or on the next, and the one after that is a Sunday anyway, when dogs sleep long."
	echo "@h2 Head $i"; echo "@p After the head."; } | sed 's/^@p:k/@p/' > "$D/w$i.gw"
	"$GUS" write --export pdf -o "$D/w.pdf" "$D/w$i.gw"
	pdftotext -layout "$D/w.pdf" "$D/w.txt"
	python3 - "$D/w.txt" <<-'EOT' || bad "widows, $i lines"
	import sys
	pages = open(sys.argv[1], encoding="utf-8").read().split("\f")[:-1]
	for p in pages:
	    l = [x.strip() for x in p.split("\n") if x.strip()]
	    if l and l[-1].startswith("Head"):
	        sys.exit("a heading ends a page")
	    if len(pages) > 1 and l and l[-1].startswith("Aaa"):
	        sys.exit("one line alone at the end of a page")
	    if p is not pages[0] and l and l[0].endswith("sleep long.") :
	        sys.exit("one line alone at the start of a page")
	EOT
	i=$((i + 1))
done

# ---- hyphenation ----
W="@p:l Internationalization characteristically misunderstood representation of organizational responsibilities throughout communication departments notwithstanding"
{ echo "%gus write 1"; echo "%lang en"; echo "%page a4 left=80mm right=80mm"; many 6 "$W"; } > "$D/plain.gw"
sed 's/^%page .*/& hyphen/' "$D/plain.gw" > "$D/hyph.gw"
make_ plain; make_ hyph
a=$(grep -c -- '-$' "$D/plain.txt"); b=$(grep -c -- '-$' "$D/hyph.txt")
[ "$a" -eq 0 ] && [ "$b" -ge 6 ] || bad "hyphenation: $a and $b lines end with a hyphen"

# ---- other formats get the values ----
"$GUS" write --export md -o "$D/mills.md" "$D/mills.gw"
grep -q "| Sum | of all | 90.00 |" "$D/mills.md" || bad "Markdown: $(grep Sum "$D/mills.md")"
grep -q "See Wind on page" "$D/mills.md" || bad "Markdown: references"
grep -q "{xe\|{bm\|cols=" "$D/mills.md" && bad "Markdown: marks are left"

[ $fail -eq 0 ] && echo "print: structured documents of Write, all checks passed"
exit $fail
