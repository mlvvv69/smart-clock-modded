#!/bin/sh
# Build Bascule Smart Clock for Windows (.exe) and Linux (x86-64), from Linux:
#   sh bascule/build.sh
# Static, no dependencies: copy the program anywhere (with platform-tools beside it on Windows).
set -e
cd "$(dirname "$0")"
GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -ldflags "-s -w" -o Bascule-SmartClock.exe .
GOOS=linux GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -ldflags "-s -w" -o bascule-smartclock .
ls -l Bascule-SmartClock.exe bascule-smartclock
