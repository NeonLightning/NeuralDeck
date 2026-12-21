#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cmake -S . -B "$tmp/build"
g++ -std=c++20 -Isrc -I"$tmp/build/generated" tests/ssh_profiles.cpp src/credentials.cpp \
  $(pkg-config --cflags --libs gtk+-3.0 vte-2.91 libsoup-3.0 libsodium) -o "$tmp/test"
HOME="$tmp" ND_TEST_HOME="$tmp" GDK_BACKEND=x11 xvfb-run -a "$tmp/test"
