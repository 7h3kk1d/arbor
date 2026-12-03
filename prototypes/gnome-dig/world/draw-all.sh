#!/bin/bash
# gnome-dig/world: every part of world/draw-check.mjs against its check term (w/PARTCheck in the checkout world/gw), compiled there
#   world/draw-all.sh     (run from prototypes/gnome-dig)
(cd world/gw && P37_FUEL=1 ARBOR_EVENTS=/dev/null ../../_build/default/bin/p37.exe status >/dev/null 2>&1)   # (the working copy recorded before compiling)
T=${CLAUDE_JOB_DIR:+$CLAUDE_JOB_DIR/tmp}; T=${T:-/tmp}
for p in $(grep -o "^  [a-zA-Z]*: {$" world/draw-check.mjs | tr -d ' :{'); do
  f=$(ls world/gw/w | grep -ix "${p}Check.p37" | head -1); [ -n "$f" ] || { echo "$p: no check"; continue; }; t=${f%.p37}
  (cd world/gw && ../../_build/default/bin/p37.exe wasm w/$t $T/dc-$p.wasm >/dev/null 2>&1) || { echo "$p: compile failed"; continue; }
  out=$(node --max-old-space-size=16000 world/draw-check.mjs $p $T/dc-$p.wasm 2>&1)
  echo "$p: $(echo "$out" | grep -c 'every call the same')/$(echo "$out" | grep -c '^view') views equal"
done
