#!/bin/bash
# gnome-dig/world: every part of world/draw-check.mjs against its check term (w/PARTCheck in the checkout world/gw), compiled there
#   world/draw-all.sh [PART…]     (run from prototypes/gnome-dig; FORCE=1: run every part again)
# A part found equal is kept (world/.draw-results) under a key: its check term's linked hash (the term and everything it uses,
# `p37 hash`), with the compiler (p37 itself), the page's app.js, the checker (draw-check.mjs, fdlibm.mjs) and the page's
# recorded state (world/ref). While none of those changed it is not run again; it says "(kept)". A part not equal always runs.
P=../../_build/default/bin/p37.exe
(cd world/gw && P37_FUEL=1 ARBOR_EVENTS=/dev/null $P status >/dev/null 2>&1)   # (the working copy recorded before compiling)
T=${CLAUDE_JOB_DIR:+$CLAUDE_JOB_DIR/tmp}; T=${T:-/tmp}
R=world/.draw-results; touch $R
parts=$(grep -o "^  [a-zA-Z]*: {$" world/draw-check.mjs | tr -d ' :{')
[ $# -gt 0 ] && parts="$*"
# (what every part's result depends on besides its own term)
common=$( { md5 -q _build/default/bin/p37.exe; md5 -q "$HOME/Projects/hazeljs-examples/world/app.js"; md5 -q world/draw-check.mjs world/fdlibm.mjs;
            find world/ref -type f -print0 | sort -z | xargs -0 md5 -q; } | md5 -q)
# (each part's check term, and its linked hash: one p37 call for all)
: > $T/da-terms
for p in $parts; do f=$(ls world/gw/w | grep -ix "${p}Check.p37" | head -1); [ -n "$f" ] && echo "$p w/${f%.p37}" >> $T/da-terms; done
(cd world/gw && ARBOR_EVENTS=/dev/null P37_FUEL=1 $P hash $(cut -d' ' -f2 $T/da-terms) 2>/dev/null) > $T/da-hashes
kept=0; ran=0
for p in $parts; do
  t=$(awk -v p=$p '$1 == p {print $2}' $T/da-terms); [ -n "$t" ] || { echo "$p: no check"; continue; }
  h=$(awk -v t=$t '$2 == t {print $1}' $T/da-hashes)
  key=$(echo "$common $h" | md5 -q)
  line=$(grep "^$p $key " $R | head -1)
  if [ -z "$FORCE" ] && [ -n "$line" ] && [ -n "$h" ] && [ "$h" != "-" ]; then echo "${line#* * } (kept)"; kept=$((kept+1)); continue; fi
  (cd world/gw && ARBOR_EVENTS=/dev/null $P wasm $t $T/dc-$p.wasm >/dev/null 2>&1) || { echo "$p: compile failed"; continue; }
  out=$(node --max-old-space-size=16000 world/draw-check.mjs $p $T/dc-$p.wasm 2>&1)
  eq=$(echo "$out" | grep -c 'every call the same'); n=$(echo "$out" | grep -c '^view')
  res="$p: $eq/$n views equal"; echo "$res"; ran=$((ran+1))
  grep -v "^$p " $R > $R.tmp; mv $R.tmp $R
  [ "$eq" = "$n" ] && [ "$n" -gt 0 ] && echo "$p $key $res" >> $R
done
echo "($ran run, $kept kept)" >&2
