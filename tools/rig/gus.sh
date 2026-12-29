#!/bin/sh
# <builddir>/host/gus: runs <builddir>/host/bin/gus, but never on the settings
# and documents of the user whose machine this is (~/.gus, ~/gus). A HOME that
# is a scratch directory (below the build directory or /tmp) stays, any other
# becomes <builddir>/host/home. This is of the build only: the program itself
# goes by HOME, as installed.
B=$(cd "$(dirname "$0")" && pwd -P) || exit 2
h=$(cd "${HOME:-/nonexistent}" 2>/dev/null && pwd -P)
case $h/ in
"${B%/*}"/*/* | /tmp/?*/) ;;
*)	HOME=$B/home TMPDIR=$B/home/tmp; mkdir -p "$TMPDIR" || exit 2
	export HOME TMPDIR
	echo "gus: a build, with $HOME as the home directory" >&2 ;;
esac
GUSLIB=${GUSLIB:-$B/../gen}; export GUSLIB
exec "$B/bin/gus" "$@"
