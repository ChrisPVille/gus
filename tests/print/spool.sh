#!/bin/sh
# spool.sh <gus> <scratch dir> -- printing through the spooler (PR-4). An "lpr"
# of this script stands first in $PATH: it notes how it was called and keeps
# what came. Every module that prints is asked to, with the printer of the
# settings and with another one, and the pages must be those of an export.
# Then the spooler refuses: gus has to say so and to fail.
GUS=$1; D=$2
TOP=$(cd "$(dirname "$0")/../.." && pwd)
rm -rf "$D"; mkdir -p "$D/home/.gus" "$D/bin" "$D/got"
D=$(cd "$D" && pwd)
HOME=$D/home; export HOME
unset GUSLPR
PATH=$D/bin:$PATH; export PATH
fail=0
bad() { echo "FAILED: $*"; fail=1; }

cat > "$D/bin/lpr" <<EOT
#!/bin/sh
echo "\$*" > "$D/got/called"
cat > "$D/got/data"
[ -f "$D/refuse" ] && { echo "lpr: no such printer" >&2; exit 1; }
exit 0
EOT
chmod +x "$D/bin/lpr"

# check <file> <arguments of lpr> <what gus was told>...
check() {
	want=$1 args=$2; shift 2
	rm -f "$D/got/called" "$D/got/data"
	"$GUS" "$@" > "$D/out" 2>&1 || { bad "gus $*"; cat "$D/out"; }
	[ "$(cat "$D/got/called" 2>&1)" = "$args" ] ||
		bad "gus $*: lpr was called with '$(cat "$D/got/called" 2>&1)', not '$args'"
	# Dates of the making may differ by a second.
	for c in "$want" "$D/got/data"; do sed '/^%%CreationDate/d' "$c" > "$c.cmp"; done
	cmp "$want.cmp" "$D/got/data.cmp" || bad "gus $*: not what an export gives"
}

for x in write:report.gw calc:budget.gc show:deck.gs cards:contacts.grf \
    cal:calendar.grf plan:plan.grf; do
	m=${x%%:*}; f=$D/${x#*:}
	cp "$TOP/samples/${x#*:}" "$f"
	printf 'print.driver=ps\n' > "$HOME/.gus/gus.ini"
	"$GUS" $m --export ps -o "$D/$m.ps" "$f" 2> "$D/out" || { bad "export of $f"; cat "$D/out"; }
	head -c 11 "$D/$m.ps" | grep -q '^%!PS-Adobe-' || bad "$m.ps is no PostScript"
	check "$D/$m.ps" "" $m --print "$f"
	printf 'print.driver=ps\nprinter=laser two\n' > "$HOME/.gus/gus.ini"
	check "$D/$m.ps" "-P laser two" $m --print "$f"
	check "$D/$m.ps" "-P other" $m --print --printer other "$f"
	touch "$D/refuse"
	"$GUS" $m --print "$f" > "$D/out" 2>&1 && bad "gus $m --print: the spooler refused, and gus is content"
	[ -s "$D/out" ] || bad "gus $m --print: no message when the spooler refused"
	rm "$D/refuse"
done
[ $fail -eq 0 ] && echo "print: six modules through the spooler, all checks passed"
exit $fail
