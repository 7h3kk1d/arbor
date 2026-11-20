#!/bin/bash
# Build the jsoo bundle and copy it, with the <cwm-workspace> element, into
# public/ alongside index.html. Run from prototypes/p28-contexts/:
#   eval $(opam env --switch=. --set-switch) && scripts/build-web.sh
# The element comes from the compositional-window-management repo (built with
# `npm run build:element` there); set CWM to point elsewhere.
set -eu
cd "$(dirname "$0")/.."
CWM="${CWM:-$HOME/Projects/compositional-window-management}"
dune build webmain/main.bc.js
rm -f public/p28.js
cp _build/default/webmain/main.bc.js public/p28.js
chmod u+w public/p28.js
cp "$CWM/packages/element/dist/cwm-element.iife.js" public/cwm-element.iife.js
echo "built public/p28.js ($(wc -c <public/p28.js | tr -d ' ') bytes) and copied cwm-element.iife.js"
echo "open public/index.html in a browser."
