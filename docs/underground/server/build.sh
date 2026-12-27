#!/bin/bash
# Compiles the server for Linux and packs it with the backoffice and the installer.
# Run it on Ubuntu 24.04 (WSL will do) from a copy of the source on a Linux disk:
#   docs/underground/server/build.sh <folder with opengfx*.tar> <folder with the NewGRF .tar files> <output folder>
# Players need the game of the same commit: the server refuses other versions.
set -euo pipefail
SRC=$(cd "$(dirname "$0")/../../.." && pwd)
GFX=$1; NEWGRF=$2; OUT=$3
BUILD=$SRC/../build-server
apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build git zlib1g-dev liblzma-dev libpng-dev libcurl4-openssl-dev >/dev/null
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPTION_DEDICATED=ON -DOPTION_TOOLS_ONLY=OFF
ninja -C "$BUILD" openttd
STAGE=$(mktemp -d)
P=$STAGE/openttd-server
mkdir -p "$P/game/newgrf"
cp "$BUILD/openttd" "$P/game/"
strip --strip-debug "$P/game/openttd"
for d in lang baseset ai game; do cp -r "$BUILD/$d" "$P/game/"; done
cp "$GFX"/opengfx*.tar "$P/game/baseset/"
cp "$NEWGRF"/*.tar "$P/game/newgrf/"
cp "$SRC/COPYING.md" "$P/game/"
cp -r "$SRC/docs/underground/backoffice" "$P/"
rm -rf "$P/backoffice/__pycache__"
cd "$SRC/docs/underground/server"
cp install.sh start.sh openttd.service openttd-backoffice.service openttd.cfg README.txt LEEME.txt "$P/"
sed -i 's/\r$//' "$P"/*.sh "$P"/*.service "$P"/openttd.cfg "$P"/backoffice/backoffice.py
chmod +x "$P"/*.sh
mkdir -p "$OUT"
tar -C "$STAGE" -czf "$OUT/openttd-server-linux.tar.gz" openttd-server
rm -rf "$STAGE"
ls -la "$OUT/openttd-server-linux.tar.gz"
