#!/bin/bash
# gnome-dig: a page that plays the Gnome world slice from its checkout, world/gw.
#   scripts/world.sh OUT_DIR        then open OUT_DIR/play/play.html?app=w/play over http (python3 -m http.server)
# world/gw is the source: its terms are under w/, and it grafts the host's types (deps/host) from world/registry's releases.
# Edit there and run `p37 status` / `describe` / `new` in it; host type changes go through world/registry (release vN) and
# `p37 graft deps/host ../registry@vN`. WASM_APP= (empty) runs it on the VM instead of compiled. Run from prototypes/gnome-dig/.
set -eu
cd "$(dirname "$0")/.."
out=$(mkdir -p "$1" && cd "$1" && pwd)
export ARBOR_EVENTS=/dev/null P37_FUEL=${P37_FUEL-1}
dune build bin/p37.exe webplay/main.bc.js
(cd world/gw && ../../_build/default/bin/p37.exe status | tail -1)
WASM_APP=${WASM_APP-w/play} scripts/play.sh world/gw "$out/play"
