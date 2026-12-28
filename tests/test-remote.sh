#!/bin/sh
# What the dashboard's À distance page sends a clock (web/remote.js), in node or in macOS's jsc.
#   sh tests/test-remote.sh
set -eu
PROJ=$(cd "$(dirname "$0")/.." && pwd)
JSC=/System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/jsc
SRC=$PROJ/dashboard/cmd/smartclock-dashboard/web/remote.js
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
if command -v node > /dev/null; then
	cat "$SRC" "$PROJ/tests/remote-test.js" > "$T/all.js"
	node "$T/all.js" > "$T/log" 2>&1 || :
elif [ -x "$JSC" ]; then
	"$JSC" "$SRC" "$PROJ/tests/remote-test.js" > "$T/log" 2>&1 || :
else
	echo "FAIL: neither node nor jsc here"; exit 1
fi
cat "$T/log"
grep -qx PASS "$T/log"
