#!/bin/bash
# Starts the game with the newest savegame there is, or with a new map when there is none.
DATA=/var/lib/openttd
last=$(find "$DATA/save" -name '*.sav' -size +0 -printf '%T@ %p\n' 2>/dev/null | sort -rn | head -1 | cut -d' ' -f2-)
cd /opt/openttd || exit 1
if [ -n "$last" ]; then
	echo "Going on with $last"
	exec ./openttd -c "$DATA/openttd.cfg" -D 0.0.0.0:3979 -g "$last"
fi
echo "Making a new map"
exec ./openttd -c "$DATA/openttd.cfg" -D 0.0.0.0:3979 -g
