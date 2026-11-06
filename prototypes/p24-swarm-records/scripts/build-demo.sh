#!/bin/sh
# Generate public/trace.js for the browser replay, then open public/index.html
# (no server needed).
set -e
cd "$(dirname "$0")/.."
eval $(opam env --switch=. --set-switch)
dune build
dune exec demo/demo.exe -- --json public/trace.js
echo "open $(pwd)/public/index.html"
