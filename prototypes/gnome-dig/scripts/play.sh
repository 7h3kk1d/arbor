#!/bin/bash
# After phase 5: a page that plays a party's apps, from disk (no server).
#   scripts/play.sh PARTY_DIR OUT_DIR      then open OUT_DIR/play.html
# Builds the player (webplay/), exports the party's objects (p37 export, read
# only), and copies the page. Run from prototypes/p37-typed-modules/ with the opam env.
set -eu
cd "$(dirname "$0")/.."
party=$(cd "$1" && pwd); mkdir -p "$2"; out=$(cd "$2" && pwd)
dune build webplay/main.bc.js bin/p37.exe
cp _build/default/webplay/main.bc.js "$out/play.js"; chmod u+w "$out/play.js"
ARBOR_EVENTS=/dev/null _build/default/bin/p37.exe -C "$party" export "$out/party.js"
cp public/play.html "$out/play.html"
echo "open $out/play.html"
