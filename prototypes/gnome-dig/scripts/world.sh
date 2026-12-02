#!/bin/bash
# gnome-dig: the Gnome world slice as a checkout, and a page that plays it.
#   scripts/world.sh OUT_DIR        then open OUT_DIR/play/play.html?app=w/play over http (python3 -m http.server)
# The checkout (OUT_DIR/gw) holds the host's types (deps/host, as game.sh grafts them) and world/gnome and world/app under w/.
# WASM_APP= (empty) runs it on the VM instead of compiled. Run from prototypes/gnome-dig/ with the opam env.
set -eu
cd "$(dirname "$0")/.."
here=$(pwd); out=$(mkdir -p "$1" && cd "$1" && pwd)
export ARBOR_EVENTS=/dev/null
dune build bin/p37.exe webplay/main.bc.js
P=$here/_build/default/bin/p37.exe
if [ ! -d "$out/gw/.arbor" ]; then
  rm -rf "$out/registry" "$out/gw"; mkdir -p "$out/registry" "$out/gw/w"
  python3 - "$out/registry" <<'PY'
import os, sys
src = open('scripts/swarm.py').read(); st = src.index('HOST = {'); en = src.index('\n}\n', st) + 2
ns = {}; exec(src[st:en], ns)
for n, t in ns['HOST'].items():
    f = os.path.join(sys.argv[1], n + '.p37'); os.makedirs(os.path.dirname(f), exist_ok=True); open(f, 'w').write(t)
PY
  (cd "$out/registry" && $P init registry >/dev/null && { $P status >/dev/null || true; } && $P release v1 >/dev/null)   # (a fresh registry's first status exits 1)
  (cd "$out/gw" && $P init gw >/dev/null && $P graft deps/host "$out/registry@v1" >/dev/null)
fi
mkdir -p "$out/gw/w"
cp world/gnome/*.p37 world/app/*.p37 "$out/gw/w/"
(cd "$out/gw" && $P status | tail -1)
WASM_APP=${WASM_APP-w/play} scripts/play.sh "$out/gw" "$out/play"
