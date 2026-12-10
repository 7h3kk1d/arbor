#!/bin/bash
# Build the jsoo bundle and copy it into public/ alongside index.html.
# Run from prototypes/p18-rich-editors/:
#   eval $(opam env --switch=. --set-switch) && scripts/build-web.sh
set -eu
cd "$(dirname "$0")/.."
dune build webmain/main.bc.js
rm -f public/p18.js
cp _build/default/webmain/main.bc.js public/p18.js
chmod u+w public/p18.js
echo "built public/p18.js ($(wc -c <public/p18.js | tr -d ' ') bytes)"
echo "open public/index.html in a browser."
