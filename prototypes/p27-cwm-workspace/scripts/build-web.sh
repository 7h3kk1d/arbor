#!/bin/bash
# Build the jsoo bundle and copy it, with the <cwm-workspace> element, into
# public/ alongside index.html. Run from prototypes/p27-cwm-workspace/:
#   eval $(opam env --switch=. --set-switch) && scripts/build-web.sh
# The element comes from the compositional-window-management repo (built with
# `npm run build:element` there); set CWM to point elsewhere.
set -eu
cd "$(dirname "$0")/.."
CWM="${CWM:-$HOME/Projects/compositional-window-management}"
dune build webmain/main.bc.js
rm -f public/p27.js
cp _build/default/webmain/main.bc.js public/p27.js
chmod u+w public/p27.js
cp "$CWM/packages/element/dist/cwm-element.iife.js" public/cwm-element.iife.js
echo "built public/p27.js ($(wc -c <public/p27.js | tr -d ' ') bytes) and copied cwm-element.iife.js"
echo "open public/index.html in a browser."
