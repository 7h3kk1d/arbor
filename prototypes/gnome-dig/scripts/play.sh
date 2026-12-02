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
# gnome-dig: WASM_APP=PATH compiles that app to WebAssembly (p37 wasm), carried in app-wasm.js; the page runs
# it compiled (its model, update, view and subscriptions in the module). Without it, the VM runs every app.
if [ -n "${WASM_APP:-}" ] && ARBOR_EVENTS=/dev/null _build/default/bin/p37.exe -C "$party" wasm "$WASM_APP" "$out/app.wasm" >/dev/null; then
  if [ -f node_modules/binaryen/package.json ]; then node lower/opt.mjs "$out/app.wasm" "$out/app.wasm" >/dev/null || true; fi
  printf 'window.APP_WASM_PATH = %s;\nwindow.APP_WASM = "%s";\n' "\"$WASM_APP\"" "$(base64 < "$out/app.wasm" | tr -d '\n')" > "$out/app-wasm.js"
  echo "compiled $WASM_APP to WebAssembly ($(wc -c < "$out/app.wasm" | tr -d ' ') bytes)"
else
  echo "window.APP_WASM = null;" > "$out/app-wasm.js"
fi
echo "open $out/play.html"
