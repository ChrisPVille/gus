#!/bin/sh
# g2.sh <builddir> [options] -- gate G2 (make gate-g2): a week of work on each
# target, and four users on one CMMC-68. See g2.py.
#
#     tests/gate/g2.sh build                            everything
#     tests/gate/g2.sh build --target cmmc --day 3      one day again
exec python3 "$(dirname "$0")/g2.py" "$@"
