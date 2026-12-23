#!/bin/sh
# Build the dashboard and the clock's agent, from Linux (Go 1.22 or newer):
#   BUILD=$HOME/sc-build sh dashboard/build.sh
# Static binaries, no dependencies:
#   $BUILD/clock-agent                    the clock's side (aarch64): tools/mkrootfs.sh
#                                         installs it, and update packages carry it
#   $BUILD/dashboard/smartclock-dashboard-amd64, -arm64
#                                         the dashboard, for the home server (ZimaOS on a
#                                         PC: amd64; on a Raspberry Pi or a ZimaBoard 2: see
#                                         uname -m there): dashboard/LISEZMOI.md
set -eu
cd "$(dirname "$0")"
BUILD=${BUILD:?set BUILD to the build directory}
mkdir -p "$BUILD/dashboard"
export CGO_ENABLED=0
GOOS=linux GOARCH=arm64 go build -trimpath -ldflags "-s -w" -o "$BUILD/clock-agent" ./cmd/clock-agent
for arch in amd64 arm64; do
	GOOS=linux GOARCH=$arch go build -trimpath -ldflags "-s -w" \
		-o "$BUILD/dashboard/smartclock-dashboard-$arch" ./cmd/smartclock-dashboard
done
ls -l "$BUILD/clock-agent" "$BUILD"/dashboard/smartclock-dashboard-*
