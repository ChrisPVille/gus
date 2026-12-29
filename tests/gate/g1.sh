#!/bin/sh
# g1.sh <builddir> -- gate G1 (make gate-g1): Write from the editor to paper
# on all targets. See g1.py for what the legs check.
#
#     tests/gate/g1.sh build                all legs
#     tests/gate/g1.sh build host cmmc      only these
exec python3 "$(dirname "$0")/g1.py" "$@"
