# gnome-dig — decisions

Dated, append-only; a reversal gets a new entry.

## 2026-12-01 — a side quest off p37, named, not numbered (user)

The user: build a version of Matthew Hammer's Gnome dig in arbor with a swarm, in a new
worktree and branch, the prototype called "gnome dig" rather than a number. Gnome dig (not
Gnome world, whose 8,000 lines of JavaScript are most of it). Based on p37 for its swarm
harness and typed modules.

## 2026-12-01 — apps can paint; 60 Hz is the target (user)

The user: give it drawing access so it can build the game; spike the performance first; aim
for 60 Hz. Drawing is a canvas-2D command list (`Node.Paint`, `Draw`) rather than richer SVG
shapes, so the real page's drawing ports call for call and the browser paints in one canvas.

## 2026-12-01 — layers, a frame loop and VM caches (made alone, from the spike)

From the spike's measurements (00-scope.md, findings 2–5): `Draw.Layer` for static pictures,
with lazily computed commands; one `requestAnimationFrame` loop for timers and drawing; caches
in the VM for code, globals and float literals. Each was measured before and after.
