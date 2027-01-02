#!/bin/sh
# fuzz.sh <builddir> <sessions>|<minutes>m <first seed> [<type>...] -- random
# sessions of several people on one document (tests/unit/t_xffuzz.c), for each type:
# write, records, calc. FUZZ_JOBS processes at a time (default: three quarters of the
# processors), which share the seeds. With minutes, each type gets these, and all types
# run side by side.
#
# A session that fails is printed as the line that runs it again, in a directory of
# its own, through tools/rig/hostrun.sh --try; -v behind it shows each step.
B=$(cd "$1" && pwd) || exit 2; n=$2 seed=$3; shift 3
top=$(cd "$(dirname "$0")/../.." && pwd)
types=${*:-write records calc}; set -- $types
J=${FUZZ_JOBS:-$(( $(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4) * 3 / 4 ))}
each=$((J / $#)); [ "$each" -lt 2 ] && each=2
case $n in *m) part=$n ;; *) part=$(( (n + each - 1) / each )) ;; esac
# The sessions write and sync journals all the time: in memory where the machine has a
# file system there (GUS_SCRATCH names another place; "disk" means the build directory),
# so that hours of fuzzing do not wear a disk. A failed run says where its files are.
d=$("$top/tools/rig/scratch.sh" "$B" fuzz) || exit 2; rm -rf "$d"; mkdir -p "$d" || exit 2
echo "fuzz: seed $seed, $n for each of: $types"
for t in $types; do
	i=0
	while [ $i -lt $each ]; do
		mkdir -p "$d/$t$i"
		# In every other one people are away for long, and machines stop.
		away=; [ $((i % 2)) -eq 1 ] && away=away
		# Far apart: no two processes have the same session.
		( cd "$d/$t$i" && "$top/tools/rig/hostrun.sh" --try "$B" t_xffuzz \
			$away fuzz $t $part $((seed + i * 50000000)) > ../$t$i.out 2>&1 ||
			: > "$d/failed" ) &
		i=$((i + 1))
	done
done
wait
for t in $types; do
	cat "$d/$t"*.out | awk -v t=$t '$1 == t ":" && $3 == "sessions," {
		for (i = 2; i < NF; i++) if ($i + 0 == $i && $(i + 1) !~ /^[0-9]/) {
			k = $(i + 1); sub(",", "", k); if (!(k in s)) o[++m] = k; s[k] += $i } }
		END { printf "%s:", t; for (i = 1; i <= m; i++) printf " %d %s%s", s[o[i]], o[i], i < m ? "," : "\n" }'
done
[ -e "$d/failed" ] || { echo "fuzz: no failures"; exit 0; }
grep -ha "^FAIL\|^shortest\|ERROR\|runtime error" "$d"/*.out
echo "fuzz: FAILED, see $d"
exit 1
