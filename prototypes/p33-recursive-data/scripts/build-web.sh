#!/bin/bash
# Build the jsoo bundle and copy it, with the <cwm-workspace> element, into
# public/ alongside index.html. Run from prototypes/p33-recursive-data/:
#   eval $(opam env --switch=. --set-switch) && scripts/build-web.sh
# The element comes from the compositional-window-management repo (built with
# `npm run build:element` there); set CWM to point elsewhere.
set -eu
cd "$(dirname "$0")/.."
CWM="${CWM:-$HOME/Projects/compositional-window-management}"
dune build webmain/main.bc.js
rm -f public/p33.js
cp _build/default/webmain/main.bc.js public/p33.js
chmod u+w public/p33.js
cp "$CWM/packages/element/dist/cwm-element.iife.js" public/cwm-element.iife.js
# the tour's overlay library, from the same repo's node_modules (its demo uses it)
cp "$CWM/node_modules/driver.js/dist/driver.js.iife.js" public/driver.js.iife.js
cp "$CWM/node_modules/driver.js/dist/driver.css" public/driver.css
echo "built public/p33.js ($(wc -c <public/p33.js | tr -d ' ') bytes) and copied cwm-element.iife.js, driver.js"
echo "open public/index.html in a browser."
