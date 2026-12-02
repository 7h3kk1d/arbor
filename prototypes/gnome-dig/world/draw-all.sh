#!/bin/bash
# gnome-dig/world: every part of world/draw-check.mjs against its check term (world/app/PARTCheck.p37), compiled in play/gwapp/gw
#   world/draw-all.sh     (run from prototypes/gnome-dig, after scripts/world.sh play/gwapp; copies world/gnome and world/app in)
for d in world/gnome world/app; do cp $d/*.p37 play/gwapp/gw/w/; done
(cd play/gwapp/gw && P37_FUEL=1 ARBOR_EVENTS=/dev/null ../../../_build/default/bin/p37.exe status >/dev/null 2>&1)   # (the copies taken in before compiling)
T=${CLAUDE_JOB_DIR:+$CLAUDE_JOB_DIR/tmp}; T=${T:-/tmp}
for p in $(grep -o "^  [a-z]*: {$" world/draw-check.mjs | tr -d ' :{'); do
  f=$(ls world/app | grep -ix "${p}Check.p37" | head -1); [ -n "$f" ] || { echo "$p: no check"; continue; }; t=${f%.p37}
  (cd play/gwapp/gw && ../../../_build/default/bin/p37.exe wasm w/$t $T/dc-$p.wasm >/dev/null 2>&1) || { echo "$p: compile failed"; continue; }
  out=$(node --max-old-space-size=16000 world/draw-check.mjs $p $T/dc-$p.wasm 2>&1)
  echo "$p: $(echo "$out" | grep -c 'every call the same')/$(echo "$out" | grep -c '^view') views equal"
done
