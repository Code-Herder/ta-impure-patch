#!/usr/bin/env bash
# Serve the prototype and print where to open it. The page is ES modules, which a browser will
# not load from a file:// address.   ./run.sh [port]      HOST=0.0.0.0 ./run.sh   to reach it from another device
cd "$(dirname "$0")" || exit 1
PORT="${1:-8791}"
HOST="${HOST:-127.0.0.1}"
echo "Perpetual Obliteration rules prototype: http://$HOST:$PORT/"
exec python3 -m http.server "$PORT" --bind "$HOST"
