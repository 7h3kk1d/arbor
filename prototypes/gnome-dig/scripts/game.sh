#!/bin/bash
# gnome-dig: build the game as a checkout with a history, and two pages for it.
#   scripts/game.sh OUT_DIR        then serve OUT_DIR over http (python3 -m http.server)
#     OUT_DIR/play/play.html?app=dig/play     play it (compiled to WebAssembly; WASM_APP= for the VM)
#     OUT_DIR/code/index.html                 its code in the workbench (text to value, history)
# The checkout (OUT_DIR/dig) is built from spike/dig in the order the game
# was made, one change each, so the workbench's history shows it.
# Run from prototypes/gnome-dig/ with the opam env.
set -eu
cd "$(dirname "$0")/.."
here=$(pwd); out=$(mkdir -p "$1" && cd "$1" && pwd)
export ARBOR_EVENTS=/dev/null
dune build bin/p37.exe webplay/main.bc.js webmain/main.bc.js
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
cd "$out/dig"
$P init dig >/dev/null
$P graft deps/host "$out/registry@v1" >/dev/null
step() {  # step MESSAGE FILE...: copy those terms in, one change
  msg=$1; shift
  for f in "$@"; do mkdir -p "dig/$(dirname "$f")"; cp -R "$here/spike/dig/$f" "dig/$f"; done
  $P describe "$msg" >/dev/null; $P new >/dev/null
}
step "the ground and one step: Dig.hz's rules ported (levels, digging, boulders, animals, monsters, sunlight, water, the lantern, the love blast)" \
  Rock.p37 Mon.p37 Animal.p37 Game.p37 w.p37 h.p37 next.p37 absi.p37 quot.p37 dx.p37 dy.p37 inside.p37 at.p37 setAt.p37 cell.p37 \
  rockAt.p37 monAt.p37 awakeAt.p37 animalAt.p37 countGems.p37 levelOf.p37 roll.p37 sunlit.p37 settle.p37 toward.p37 moveMons.p37 ray.p37 step.p37
step "Hazel plays: the robot, and its games checked against dig/plain.js" marks.p37 robot.p37 robotTrace.p37 test
step "the page as an app: messages, the model, held keys, the robot switch, frames a second" \
  Msg.p37 Model.p37 Fx.p37 fxInit.p37 fxStep.p37 init.p37 keyDir.p37 update.p37 subs.p37 script.p37 robotScript.p37
step "views for measuring: shapes, a painting, heavier paintings, layers" view.p37 paint.p37 paintX2.p37 paintX3.p37 paintL.p37 app.p37 app2.p37 appX2.p37 appX3.p37 appL.p37
rest=$(cd "$here/spike/dig" && ls | grep -v -x -e test $(cd "$out/dig/dig" && ls | sed 's/^/-e /'))
step "the look: Scene.hz's trees, roots, mycelium and burrows, and the page's drawing" $rest
$P log | head -8
$P status | tail -1
cd "$here"
WASM_APP=${WASM_APP-dig/play} scripts/play.sh "$out/dig" "$out/play" >/dev/null
mkdir -p "$out/code"
cp public/index.html public/styles.css "$out/code/"
cp _build/default/webmain/main.bc.js "$out/code/p37.js"; chmod u+w "$out/code/p37.js"
CWM="${CWM:-$HOME/Projects/compositional-window-management}"
cp "$CWM/packages/element/dist/cwm-element.iife.js" "$out/code/"
[ -f public/shell.js ] && cp public/shell.js "$out/code/" || cp "$HOME/Projects/arbor-p37/prototypes/p37-typed-modules/public/shell.js" "$out/code/"
# the game's checkout instead of the demo's app (web/model.ml reads window.PARTY); no demo tour
(cd "$out/dig" && $P export "$out/code/party.js" --history >/dev/null)
python3 - "$out/code/index.html" <<'PY'
import sys; p = sys.argv[1]; s = open(p).read()
s = s.replace('<script src="p37.js"></script>', '<script src="party.js"></script>\n    <script src="p37.js"></script>')
for x in ['<script src="driver.js.iife.js"></script>', '<script src="tour.js"></script>']: s = s.replace(x, '')
open(p, 'w').write(s)
PY
echo "built $out/play and $out/code"
