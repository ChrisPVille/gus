#!/bin/sh
# samples.sh <builddir> <directory> -- makes the sample documents (make samples).
#
# The program makes all of them itself: by importing what is in data/, and in
# sessions at the screen (samples.py). The clock stands still and the user is
# "tester", so the same program always makes the same bytes.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
B=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
H=$B/samples/home; rm -rf "$B/samples"; mkdir -p "$H"
. "$HERE/env.sh" "$B"
D=$HERE/data
cd "$B/samples"
$G write --import md --export gw -o report.gw "$D/report.md"
$G show --import md --export gs -o deck.gs "$D/deck.md"
$G cards --import csv contacts.grf < "$D/contacts.csv"
$G cal --import ics calendar.grf < "$D/calendar.ics"
$G plan --import ics plan.grf < "$D/plan.ics"
while IFS='|' read -r title tags text; do
	$G notes --add "$text" --title "$title" --tags "$tags" > /dev/null
done < "$D/notes.txt"
cat > run <<-EOT
	#!/bin/sh
	LD_PRELOAD=$B/release/relshim.so exec $B/release/gus "\$@"
EOT
chmod +x run
python3 "$HERE/samples.py" run .
# The journals beside the files stay behind: a sample begins without a history.
rm -rf "$OUT/notes"; mkdir "$OUT/notes"
cp report.gw budget.gc deck.gs contacts.grf calendar.grf plan.grf "$OUT"
cp "$H"/gus/notes/general/*.gw "$OUT/notes"
echo "samples: `ls "$OUT" "$OUT/notes" | grep -c '\.g'` documents in $2"
