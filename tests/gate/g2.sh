#!/bin/sh
# g2.sh <builddir> [options] -- gate G2 (make gate-g2): a week of work on each
# target, vignettes, and four users on one CMMC-68. See g2.py. G2_JOBS is how
# many legs run at the same time.
#
#     tests/gate/g2.sh build                            everything
#     tests/gate/g2.sh build --target cmmc --day 3      one day again
#     tests/gate/g2.sh build --vignette 0               all vignettes
exec python3 "$(dirname "$0")/g2.py" "$@"
