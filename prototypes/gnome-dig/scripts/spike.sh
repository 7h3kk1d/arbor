#!/bin/bash
# gnome-dig: rebuild the performance spike and measure it.
#   scripts/spike.sh OUT_DIR [APP]      (APP: dig/appL by default)
# Makes a registry checkout holding the host's declarations (as swarm.py
# does), a checkout `dig` with spike/dig/*.p37 grafting it at deps/host,
# times the app natively (p37 bench), builds the play page into
# OUT_DIR/page, and times it live in headless Chrome (perf-browser.mjs).
# Run from prototypes/gnome-dig/ with the opam env.
set -eu
cd "$(dirname "$0")/.."
here=$(pwd); out=$(mkdir -p "$1" && cd "$1" && pwd); app=${2:-dig/appL}
export ARBOR_EVENTS=/dev/null
dune build bin/p37.exe webplay/main.bc.js
P=$here/_build/default/bin/p37.exe
rm -rf "$out/registry" "$out/dig"; mkdir -p "$out/registry" "$out/dig/dig"
python3 - "$out/registry" <<'PY'
import os, sys
src = open('scripts/swarm.py').read(); st = src.index('HOST = {'); en = src.index('\n}\n', st) + 2
ns = {}; exec(src[st:en], ns)
for n, t in ns['HOST'].items():
    f = os.path.join(sys.argv[1], n + '.p37'); os.makedirs(os.path.dirname(f), exist_ok=True); open(f, 'w').write(t)
PY
(cd "$out/registry" && $P init registry >/dev/null && $P status >/dev/null && $P release v1 >/dev/null)
cp spike/dig/*.p37 "$out/dig/dig/"
(cd "$out/dig" && $P init dig >/dev/null && $P graft deps/host "$out/registry@v1" >/dev/null && $P status | tail -1)
(cd "$out/dig" && $P bench "$app" dig/script --n 600)
scripts/play.sh "$out/dig" "$out/page" >/dev/null
node scripts/perf-browser.mjs "$out/page" "$app" 5 "$out/shot.png"
