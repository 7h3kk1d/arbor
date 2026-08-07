# p20 — a guided demo of type abstraction, rich editors, data, and splices

This is a **script for demonstrating the prototype** — follow it top to bottom
(~20 minutes). Each act says *why the feature exists* (the bug it prevents or the
thing it makes possible), then the *exact steps* to run, then *what to point at*.

Three ideas, in order. First: **a type can hide how it's represented, and the type
system enforces that hiding** (Acts 1–8). Then: **a GUI for editing a value can
itself be an ordinary definition in the store** (Act 9), which is what the module
machinery was quietly building toward. Then p19's own two: **a GUI whose shape
follows a variable-length model** (Act 10, the table editor) and **the widget
vocabulary itself as definitions you can read and extend** (Act 11). The acts build up from "hide one type's
representation" to "hand someone a whole module whose representation they can
never see." It's all on a content-addressed substrate, so types and even
record-field names are content, not strings baked into your programs.

## Run it

```sh
eval $(opam env --switch=. --set-switch)
scripts/build-web.sh        # builds public/p18.js
open public/index.html      # three panes, no server, state resets on reload
```

Panes: **browser** (left — the namespace tree; click a name to inspect it, click
a module's ▸ to expand), **editor** (center — a *work area* that type-checks and
evaluates whatever you type, live), **detail** (right — the selected definition's
type, source, and value). You author by typing in the work area; nothing is saved
until you click **bind**.

Two kinds of hidden type appear, with distinct badges: **opaque** (the
representation exists but is hidden from consumers — `Counter.t`; it carries an
`edit` toggle, because *you* can reveal it to author against it) and **abstract**
(no representation at all — what you get from opening a module, e.g. `Box.t`;
there's nothing to reveal). Signatures get a **sig** badge.

Signatures get a **sig** badge; a definition that is a **rich editor** gets a
clickable **rich** badge (Act 9).

> Skipped in this tour (present in the namespace, not part of the story): the
> `*.Tests.*` bindings + the pass/fail tally, and `demo.nums`/lists. One test,
> `Counter.Tests.oops`, **fails on purpose** — it's there to show the red badge.

---

## Act 1 — Hide the representation (`Counter`)

**Why.** A "counter" is just an `Int` underneath. If you expose it *as* `Int`,
nothing stops a caller from writing `c * 2`, or stuffing in `-7`, or passing any
old number where a counter belongs. An **opaque type** makes the representation a
secret: callers get only the operations you publish, and the type checker holds
them to it.

**Do.**
1. In the work area, type:
   ```
   Counter.get (Counter.incr (Counter.incr Counter.empty))
   ```
   → live feedback `: Int` and `= 2`. This is the *published API* doing its job.
2. Now try to cheat — type:
   ```
   Counter.empty + 1
   ```
   → `error: type error …`. `Counter.empty` is a `Counter.t`, and `+` wants an
   `Int`. The `Int` representation is **not** reachable from out here.

**Point at.** Expand `Counter` in the browser and click `Counter.t`: its badge is
**opaque**, and the detail pane says *opaque type — opaque(…)* with its
**representation hidden from consumers**. The takeaway: the only way to get or
change a counter is through `empty` / `incr` / `get` — exactly the invariant you
wanted.

---

## Act 2 — But someone has to write `incr` (the editing context + sealing)

**Why.** `incr` obviously *does* need to touch the `Int` (`x + 1`). So who's
allowed? The answer is an **editing context**: you explicitly "open" the opaque
type's representation while authoring, and any definition that actually used it is
recorded as **sealed**. Definitions that only compose the public API are *not*
sealed. This is opacity enforced by the editor, not bundled into the type — and
the substrate can tell you, after the fact, exactly which definitions saw the
secret.

**Do.**
1. In the browser, find `Counter.t` and click its **edit** toggle (it lights up —
   the representation is now open *for you, while you author*).
2. Back in the work area, type `Counter.empty + 1` again → it now type-checks and
   shows `= 1` (with the type open, `Counter.t` *is* `Int`).
3. Put `peek` in the **name** box and click **bind**. The result badge reads
   **SEALED** — this definition needed the secret, so it's marked.
4. Click `Counter.t`'s **edit** toggle off. Type `Counter.empty + 1` once more →
   it's a type error again.

**Point at.** Click `Counter.t` in the browser: the detail pane lists its
**unsealing definitions** — `empty`, `incr`, `get`, `decr`, and now your `peek`.
Notice `bump2` is *not* in that list: `bump2 = \c. incr (incr c)` only uses the
public API, so it stayed an ordinary term. That list is *derived* by scanning, not
stored. Takeaway: "who can see the representation" is a first-class, auditable
question.

---

## Act 3 — Same bits, different type (`Celsius` vs `Kelvin`)

**Why.** This is the famous-bug act. Celsius and Kelvin are *both* "an `Int`
number of degrees" — identical representations — but confusing them crashed a Mars
orbiter. Two **opaque** types over the **same** representation are still
**distinct** (each was minted separately), so the checker refuses to let you mix
them. The only bridge is an explicit conversion.

**Do.**
1. Type the unit bug:
   ```
   Kelvin.value Celsius.freezing
   ```
   → `error`. `Kelvin.value` wants a `Kelvin.t`; `Celsius.freezing` is a
   `Celsius.t`. Same `Int` underneath, but the types keep them apart.
2. Go through the proper conversion:
   ```
   Kelvin.value (Temp.c_to_k Celsius.freezing)
   ```
   → `= 273`.

**Point at.** `Temp.c_to_k`'s type is `Celsius.t -> Kelvin.t` (select it in the
browser). Conversions are the *only* way across, and they're explicit. Takeaway:
"distinct by mint" turns a whole class of representation-confusion bugs into type
errors.

---

## Act 4 — Write it once, for any representation (`step`)

**Why.** You wrote counter code against `Counter.t`. Now there's `Tally.t` — the
same idea, but represented as `Int * Int` instead of `Int`. Do you copy-paste your
code? No: **System-F polymorphism** lets you write a function once, abstract over
the carrier type, and apply it to either. And because the carrier is abstract
*inside* the function, the function physically cannot inspect the representation —
so it's guaranteed to work the same for every instantiation (parametricity).

**Do.**
1. Step a `Counter` up:
   ```
   Counter.get (step [Counter.t] (Counter.incr, Counter.decr) Counter.empty true)
   ```
   → `= 1`.
2. The *same* `step`, applied to the `Int * Int`-backed `Tally`:
   ```
   Tally.get (step [Tally.t] (Tally.incr, Tally.decr) Tally.start false)
   ```
   → `= -1`.

**Point at.** Select `step`: its type is `forall t. (t -> t) * (t -> t) -> t ->
Bool -> t`. One definition, two representations, zero duplication — and `step`
never learns whether `t` is an `Int` or an `Int * Int`.

---

## Act 5 — A whole module as one value (`sig` / `struct` / `:>` → open)

**Why.** So far the abstract type and its operations are loose definitions tied
together only by names. p17 bundles them: a **signature** (`sig { type t,
empty: t, … }`) says what a module provides — including which type members are
hidden — a **struct** implements it, and **ascription `M :> S`** seals the
struct at the signature. The result is *one value* that carries its own hidden
type. A *factory* can then choose the representation at runtime — "fast" vs
"compact" — and hand back a working module without telling you which it picked.

**Do.**
1. Select `CounterSig` in the browser. The detail pane lists its components:
   `type t` (opaque), then `empty` / `incr` / `get` typed over `t`.
2. Select `counter.impl` — the implementation struct. Its type is the **fully
   manifest** sig: `sig { type t = Int, … }`, nothing hidden, and it has an
   extra member `raw` that `CounterSig` never mentions.
3. Select `counter.sealed` (`counter.impl :> CounterSig`) — same value, but its
   type is now `CounterSig`: `t` is hidden and **`raw` is gone** (width
   subtyping = private members).
4. Type just:
   ```
   mk_counter true
   ```
   Its type is `CounterSig`, and an **open as module** block appears that
   *previews every binding the open would create* — `.t`, `.empty`, `.incr`,
   `.get`, names recovered from the sig's own labels. Nothing to fill in.
5. Put `Fast` in the name box and click **open as module**. Expand `Fast` in
   the browser: `Fast.t` (abstract), `Fast.empty` / `Fast.incr` / `Fast.get`.
   ```
   Fast.get (Fast.incr (Fast.incr Fast.empty))
   ```
   → `= 2`.
6. Open `mk_counter false` as `Compact` — it's backed by `Int * Int`, but
   behaves identically, and `Fast.t` / `Compact.t` are *different* abstract
   types. (So are `Box.t` and `Box2.t`, both pre-opened from the *same*
   expression on load — opening is **generative**. Try `Box.get Box2.empty`.)

**Point at.** This is OCaml's `module Fast = (val mk_counter true)` — but
`mk_counter` needed no `pack`: each branch is just a struct ascribed at the one
`CounterSig`. Ascription mints nothing (re-author it and the hash is the same);
**opening** is what mints the fresh abstract type.

---

## Act 6 — A module hiding *two* types, and the bug it catches (`mk_calendar`)

**Why — the money moment.** Real modules hide more than one type. A calendar has
**dates** and **durations**, and they are *not* interchangeable: you can shift a
date by a duration, and subtract two dates to get a duration, but "date + date" is
nonsense. In p15 this took *nested* existentials peeled one level at a time; in
p17 it's just **one sig with two opaque components** — and one open gesture.

**Do.**
1. Type `mk_calendar 0`. The open preview shows **both** hidden types — `date`
   and `span`, named from their labels — plus the five operations. Name the
   module `Clock` and click **open as module**.
2. Do something sensible — shift the origin forward 30 days and measure the gap:
   ```
   Clock.length_of (Clock.between Clock.origin (Clock.shift Clock.origin (Clock.after 30)))
   ```
   → `= 30`.
3. Now do the nonsense — add two dates:
   ```
   Clock.shift Clock.origin Clock.origin
   ```
   → `error`. `Clock.shift` is `Clock.date -> Clock.span -> Clock.date`; you handed
   it a `Clock.date` where a `Clock.span` belongs.

**Point at.** Select `CalSig`: `type date, type span` side by side in one
signature. The distinction between the two hidden types is doing real work —
the "add two dates" bug can't even be written.

---

## Act 7 — Translucency: hide *some* types, expose others (`VecSig`)

**Why.** Hiding is per-component. A vector module wants its vector
representation hidden — but its *scalar* type is part of the contract: callers
must be able to write `smul 3 v` with a plain `3`. A **manifest** component
(`type scalar = Int`) stays transparent through sealing *and* opening; an
opaque one (`type v`) does not. That mix is what "translucent" means.

**Do.**
1. Select `VecSig`: `type scalar = Int` (manifest, equation shown) next to
   `type v` (opaque).
2. Expand `Vec` in the browser — `Vec.scalar` is bound to **`Int` itself**,
   while `Vec.v` is an abstract type.
3. Type:
   ```
   Vec.norm1 (Vec.smul 3 Vec.one)
   ```
   → `= 6`. The literal `3` feeds `smul` directly because `scalar` never
   stopped being `Int`; meanwhile nothing you write can inspect a `Vec.v`.

---

## Act 8 — Open *inside* a function (the p15 question, answered)

**Why.** Until now, opening was a top-level gesture — p15 recorded "no way to
open an existential inside a function body" as an open question. p17 adds the
term form: `open e as M in body`. It is **scoped like unpack**: the hidden
types live only inside the body (the checker rejects any attempt to leak one),
and *no* fresh type is minted — re-authoring the identical function gives the
identical hash, like every other term.

**Do.**
1. Select `total` and read its source:
   ```
   \m: CounterSig. open m as c in c#get (c#incr (c#incr c#empty))
   ```
   One function that consumes *any* counter module — whichever representation
   it secretly carries.
2. Type:
   ```
   total (mk_counter true) + total (mk_counter false)
   ```
   → `= 4`. Both witnesses, one consumer, no top-level open anywhere.
3. Try to leak the hidden type — type:
   ```
   \m: CounterSig. open m as c in c#empty
   ```
   → `error: … a hidden type would escape its scope`. The body's result may not
   mention `c`'s hidden type: outside the body, nothing could ever consume it.

**Point at.** `total`'s type is just `CounterSig -> Int` — the open left no
trace. Inside the body you can also write `c.empty` for `c#empty`, and annotate
with `c.t` (e.g. `\x: c.t. …`).

---

## Aside — records are also just data

Records aren't only module interfaces; they're ordinary values. Type:
```
Geom.taxicab { x = 10, y = 20 }
```
→ `= 30`. `Geom.taxicab` is `\p: Geom.Point. p#x + p#y` — `#` projects a field.
The field names `x` / `y` are content-addressed **labels** (declaring
`Geom.Point` minted them): rename a label and every record that uses it keeps its
hash, and two record types that mention the same `x` share one label.

---

## Act 9 — A GUI that is just a definition (`Paint.*`, `Geom.pointEditor`)

**Why.** Text is a bad way to pick a colour. Every act so far has been about
hiding representations from *code*; this one is about the fact that some values
want a *surface* rather than syntax — and that the surface should be something a
user can write, not something the editor's author baked in.

The prior art is Hazel's **livelits** (Omar et al., PLDI 2021), which fill typed
*holes* with GUIs. Ours produce *definitions you bind* instead, which is what
makes them cheap here — see `docs/design/13-rich-editors.md` for the divergence.

**A rich editor is an ordinary module.** Click **Paint.rgbSig** in the browser:

```
sig { type model = Paint.Color,
      init:   model,
      view:   model -> Ui[model],
      expand: model -> Paint.Color,
      absorb: Paint.Color -> model }
```

Nothing about that is special to the substrate. `Paint.rgb` is a `struct` ascribed to
it with `:>` — Act 5's gesture, unchanged. The only thing that makes it an
*editor* is a mark in the aspect store, and the only thing that makes it apply to
a term is that its **expansion type** (`Color`) equals the term's type.

### 9a — Use one

Click the cyan **editor** badge on `Paint.rgb`. Three sliders and a colour patch appear
in the editor pane. Drag them; the patch follows, and the `model:` and
`expands to:` lines under it update on every move.

Type a name (say `mycolor`) and click **commit**. It appears in the browser.
Click it — the detail pane shows `: Color`, and its **source** is:

```
Paint.rgb#expand { b = 200, g = 80, r = 120 }
```

That is the whole persistence mechanism. The committed term is *literally* the
application of the editor's `expand` to the stored model, so the term's own
structure records which editor made it and from what state. Nothing else was
stored — no hidden metadata, no editor-side file.

Two things now mark it in the browser. Its row carries a green **made: rgb**
badge — clicking that reopens the editor with the *exact* model recovered from
that application node — and the detail pane's **rich editors for this term (2)**
row highlights `Paint.rgb` for the same reason. An editor and a value it made are
badged differently on purpose: `editor` means "this *is* a GUI", `made:` means
"this *came from* one".

### 9b — Two editors, one type

Now click `Paint.teal` — a colour **written by hand**, not made by any editor:

```
{ b = 160, g = 160, r = 0 }
```

Its detail pane still offers two editors, neither highlighted. Both `Paint.rgb`
and `Paint.gray` declare `expand: model -> Paint.Color`, so both apply; dispatch
is by type, not by name, and it's plural. Open `Paint.rgb` on it — the sliders
arrive preloaded, via the provider's own `absorb`.

Now open **`Paint.gray`** on the same term. Its model is a *single* `Int`, so
absorbing a full colour throws two channels away. That is deliberate: no
round-trip law is imposed on `absorb`/`expand`, because a one-channel editor is
a legitimate thing to write. What the substrate guarantees is only that the
result still has type `Color`.

### 9c — Editors compose

Click the **editor** badge on `Paint.duo`. Six sliders and two patches. Its
`view` never mentions a slider:

```
\m: Paint.Duo. Ui.col [Paint.Duo] [|
  Ui.map [Paint.Color] [Paint.Duo] (\c: Paint.Color. { lo = c, hi = m#hi })
    (Paint.rgb#view m#lo),
  Ui.map [Paint.Color] [Paint.Duo] (\c: Paint.Color. { lo = m#lo, hi = c })
    (Paint.rgb#view m#hi) |]
```

It **calls `Paint.rgb#view` twice** — ordinary module projection and function
application, exactly as `total` called into a module in Act 8. `Ui.map` is Elm's
`Html.map`: it reindexes a `Ui[Color]` into a `Ui[Duo]` by post-composing onto the
embedded handlers, which is what makes the top three sliders write to `lo` and the
bottom three to `hi`. Drag the first one and watch `hi` stay put.

Without it, a `view : Model -> Ui[Model]` could only ever contain widgets over its
*own* model, and embedding another editor's GUI would not typecheck. In p18
`@wmap` was a substrate primitive; click **`Ui.map`** in the browser and read it —
Act 11 is about that.

### 9d — An `expand` that actually computes

Everything so far had `expand = \m. m` — the model *was* the value. Open
**`Paint.gradient`**. Two embedded `Paint.rgb` editors (endpoints), a toggle, and
a strip of five patches.

Its expansion type is **`List Paint.Color`**, not `Paint.Color` — a different
type, so it does *not* appear among the editors offered for a colour. And its
`expand` is `Paint.stops`, which interpolates:

```
Paint.mix = \x: Paint.Color. \y: Paint.Color. \k: Int.
  { r = x#r + (y#r - x#r) mul k div 4, … }
```

(`div` is p18's addition — without division, an `expand` could only rearrange its
model, never compute from it.)

Drag an endpoint and the whole strip re-interpolates. Hit the toggle and the
stops reverse. Watch the `expands to:` line: five colours, marching from one
endpoint to the other.

The preview strip is the part worth pointing at. It is not a hand-drawn
approximation of the output — the view *folds the very same `Paint.stops`* the
expansion uses into a row of swatches:

```
Ui.row [Paint.GradM] (fold (Paint.stops m) (nil [Ui[Paint.GradM]])
        (\c: Paint.Color. \acc: List Ui[Paint.GradM].
           cons (Ui.swatch [Paint.GradM] c#r c#g c#b) acc))
```

So the preview cannot disagree with what committing will mean. That is a property
you get from the GUI being ordinary code over the same definitions, not a
separate rendering path.

Its `absorb` is faithful where `Paint.gray`'s was lossy: it recovers the first
element by folding-to-head and the last with a `(found, value)` pair
accumulator, so both endpoints survive a round trip.

### 9e — When the GUI genuinely beats the text

Open **`Geom.pointEditor`**. Drag inside the square: **one gesture sets both
coordinates**. The two sliders underneath edit the same model and stay in sync.

This is the smallest honest case for the whole premise. Two sliders and a drag
pad are equally expressive over `{ x, y }` — but only one of them lets you say
"there". `Ui.pad`'s handler is curried (`Int -> Int -> m`) precisely so a single
interaction produces a single new model rather than two.

### 9f — And back to text, any time

Every row in the browser has a small **src** button, and the detail pane has
**open in editor**. Either one pretty-prints that definition into the work area
with its name prefilled, so you can edit it as text and re-bind.

Try it on `Paint.mix`. Note what comes back is *regenerated* from the stored
tree, not remembered source — binders are renamed (`x`, `y`, `z`), and every
ordinary form round-trips to the **same hash**. A `Seal` is the exception: it has
no surface syntax, so the work area reports a parse error rather than pretending.

The filter box above also searches **hashes**, and while filtering it reveals an
**unnamed** section — the store holds ~140 definitions no name points at
(intermediate types, superseded terms). Paste a hash fragment to find one.

**What isn't here.** The GUI cannot contain a *client* expression (a livelit
"splice") — that needs holes, which this line dropped at p12. And nothing
evaluates live inside the GUI beyond the model itself, which is the paper's
headline "liveness" property and needs an evaluator for incomplete programs.
Both are written up in `docs/prototypes/p18-rich-editors/00-scope.md`.

---

## Act 10 — A GUI whose *shape* follows its model (`Tab.editor`)

**Why.** Every editor in Act 9 has a fixed layout: three sliders, or two, or five
patches. `Paint.gradient` has exactly five stops because its `expand` could not
*loop* — p18's language had `fold` over lists and nothing that could build one. A
table is the smallest thing that breaks that: rows arrive and leave, and the GUI
has to be a function of how many there are.

**Do.**
1. Click the **editor** badge on `Tab.editor`. Two text fields appear, each with an
   `x`, and a row of three buttons.
2. Click **+ num**. A *slider* appears — a different widget, because the cell is a
   different variant arm.
3. Type in the first field. Watch `model:` — only that cell changes.
4. Drag the slider. Only its cell changes.
5. Click the `x` on row 1. The row goes; the ones after it shift up.
6. Click **reset**. Three fresh rows.

**Point at.** Four p19 features are load-bearing here, and the browser has each:

```
Tab.Cell  = variant { ctext: Str, cnum: Int }
Tab.Model = { rows: List Tab.Cell }
```

- **The variant decides the widget.** `Tab.cellView` is a `case` over the cell:
  `ctext s -> Ui.field …`, `cnum n -> Ui.slider …`. The *type* of the data chooses
  the *surface*, which is the whole premise of a rich editor turned one level
  inward.
- **`fix` generates.** `Tab.blank n` builds n rows. `fold` can only consume a list
  that already exists; making one from a number needs term recursion. This is why
  p19 added `Fix` — and why it added a **fuel budget** at the same time, since the
  interface evaluates on every keystroke and one divergent term would hang the
  browser with no way back.
- **`{ m with rows = … }`.** Every handler rebuilds the model; p18 made you write
  every field. Read `Tab.cellView` and note the update is one field wide. It is
  pure sugar — the stored term is a `Let` plus a full literal, hash-identical to
  writing it out.
- **Lists have no destructuring.** Only `fold`. So an *indexed* rebuild folds into
  a **function of the index** and applies it to `0`:

```
Tab.setAt = \i: Int. \c: Tab.Cell. \rows: List Tab.Cell.
  (fold rows (\k: Int. nil [Tab.Cell])
     (\x: Tab.Cell. \acc: Int -> List Tab.Cell. \k: Int.
        if k == i then cons c (acc (k + 1)) else cons x (acc (k + 1)))) 0
```

  That is the load-bearing trick of the whole editor. `Tab.removeAt` is the same
  shape with the `cons` dropped.

One more thing to click: **`Tab.app`**, a System-F append used at *both*
`List Tab.Cell` and `List Ui[Tab.Model]` — the same definition, two
instantiations, in a program that actually needed both.

---

## Act 11 — The widget vocabulary is itself definitions (`Ui.*`)

**Why.** In p18 the answer to "who decides what widgets exist?" was: the
substrate's author. `@slider` was a term constructor with a rule in the checker, a
rule in the evaluator, a case in the parser and a case in the printer. A user could
write any *view* they liked, from a fixed vocabulary — decentralized extensibility
for editors, but not for widgets.

**Do.**
1. Scroll the browser to the bottom. Under the tree there is a **type synonyms**
   section — `Ui[m]` and `UiF[m, w]`, with the text that declared them. They have
   no hash: `Ui[m]` denotes a function from types to types, and only types of kind
   `*` are definitions.
2. Expand **`Ui`** in the tree. Nine constructors, `Ui.mapList`, and `Ui.map`.
   Click `Ui.slider` and read its type: `forall m. Int -> (Int -> m) -> Ui[m]`.
   Click **src** on it:

```
/\m. \at: Int. \on: Int -> m.
  fold [Ui[m]] (inject [UiF[m, Ui[m]]] uslider { at = at, on = on })
```

   A widget is a value of a recursive variant. That is all it ever was.
3. Now click **`Ui.map`** — the one that could not have been a definition in p18,
   because it is polymorphic *and* structural at once. `fix` + `unfold` + `case` +
   `fold`, one arm per widget kind. **This is the widget interpreter, in the
   store.** Act 9c's composition runs through it.
4. In the work area, type a widget by hand and watch the feedback:

```
Ui.row [Int] [| Ui.slider [Int] 3 (\n: Int. n), Ui.label [Int] "hi" |]
```

   → `: Ui[Int]`. Then look at what that printing depends on: nothing in the stored
   bytes says "widget", so `Ui[Int]` is folded back from a memo of the expansions
   the *resolver* performed. Ask for one it has never expanded — a widget over a
   model type nobody has written `Ui[…]` for — and it shows you the nine-armed `mu`
   in full. Writing the notation once (which declaring a provider sig does) is
   enough. Abbreviations are notation, and notation is exactly what content
   addressing forgets.

**Point at.** What actually moved. The substrate lost a type constructor, ten term
constructors, and their rules in four passes; it gained nothing — `Variant`, `Mu`
and `Forall` were already there for the table editor. What the host still knows is
a set of **tag names**, resolved through the namespace exactly as the rich-editor
protocol resolves `view` — `web/widget_view.ml`, about two hundred lines of "what a
slider looks like".

So the boundary moved rather than vanished, and it is worth being precise about
where it sits now:

- a **composite** widget (a labelled slider, a table row, a combinator like
  `Ui.mapList`) is a definition, and needs no host change at all;
- a **new primitive** (a date picker, a canvas) is *also* a legitimate definition —
  add an arm to `UiF`, write a constructor, and it type-checks, evaluates, and maps
  through `Ui.map` — but until some interface learns to draw it, it renders as a
  named placeholder saying so. Try it: declare your own vocabulary with an extra
  arm and put one in a view.

That is the honest end state. "The vocabulary is fixed by the substrate" became
"the vocabulary is definitions; *pixels* are fixed by an interface", which is the
same relationship `Prim(Add)` has to the host's arithmetic.

---

## Act 12 — A document that embeds another definition (splices)

**Why.** Everything committed so far is self-contained: an editor's output is a value,
copied out of its model. But a document often wants to *refer* to something — this
colour is the brand colour, this total is computed elsewhere — and copying loses the
connection. Livelits call the client's code inside a GUI a **splice**, and reach it with
typed holes. In a content-addressed store you do not need a hole: the document can just
name the definition.

### 12a — Open a document that has splices

`Json.spliced` is an ordinary document that mentions two other definitions:

```
Json.total   = Json.num 42
Json.tagline = Json.str "spliced"
Json.spliced = Json.obj [| Json.field "n" Json.total,
                           Json.field "t" Json.tagline,
                           Json.field "own" (Json.num 1) |]
```

**Do.** Type `Json.spliced` in the browser filter and click the name. In the detail pane,
under **rich editors for this term**, click `Json.editor`.

**Point at.** The GUI shows `42` as a slider and `"spliced"` as a text field — the spliced
*values*, live, because evaluating a reference is ordinary evaluation. And under the tree,
next to `model:`, a line reads:

```
splices: Json.tagline, Json.total
```

That line is the interface telling you something arbor cannot see. The document holds
*hashes*; only the namespace knows their names, so `Ops.splices_of` reads the model's
references and looks them up.

### 12b — The two rules of editing around a splice

**Do.** Change the third field's key (`own`) to something else. Watch the `splices:` line
— unchanged. Editing a *sibling* leaves references alone.

Now drag the slider that is showing `42`. The `splices:` line loses `Json.total`.

**Point at.** Editing *through* a splice **detaches** it, and nothing in the code makes
that happen: a rewritten subtree is a fresh value, so it has no provenance, while its
siblings still carry theirs. `Json.total` is untouched — you forked away from it.

### 12c — Make a splice

Each child row has a dashed box reading **splice a definition…** — the picker.

**Do.** Click it, type `Json.total`, and press **Enter**. (Enter or clicking away, not
per-keystroke: a name is resolved when you finish typing it.) That child becomes the
spliced definition, and the `splices:` line grows.

**Two things to know.** The name must be exact — `Json.total`, not `total`; resolution
here is exact-match. And the box is always *blank*, even where a splice already sits: the
document holds a hash, so nothing in the tree knows which definition a subtree came from.
The `splices:` line is where you read that.

**Do (the failure).** Type `nonsense` and press Enter → the feedback pane says
`splice: no definition named 'nonsense'`. Now type `Paint.teal` — a definition that
exists, but is a `Paint.Color`, not a `Json`. The feedback says the interaction was
refused.

**Point at.** The picker performs **no type check**. It does not know what type that
position expects and does not need to: it hands the value to the widget's handler, the
handler builds an action, and the *store* type-checks the action term when it is ingested.
So a mis-typed splice is refused by the substrate and reported by the interface — the
division of labour everywhere else in this prototype.

### 12d — Commit, and see the dependency

**Do.** Name it `mydoc` and click **commit**. Click `mydoc` in the browser.

**Point at.** The detail pane shows `splices (n): …`. The committed term is
`Json.editor#expand mydoc-model`, the model references `Json.total`, and `Json.total` is
where it always was — nothing was copied, and nothing dangles. Delete the *name*
`Json.total` (the ✕ on its chip in the detail pane) and the document is unharmed: it holds
the hash, not the name.

**What isn't here.** The splice is **closed** — `Json.total` cannot mention a variable
belonging to the document that splices it. That is the other half of the paper's
property #3, and `docs/prototypes/p20-splices/open-questions.md` argues it may reduce to
references as well (such a splice *is a function* of those variables), given an editor
that needs it.

### 12e — Type `32 + 15` where the slider says 47

The picker splices a definition that already exists. The gesture people actually want is
finer: **give a single number or string by writing an expression**, so the document holds
`32 + 15` rather than the 47 you would otherwise drag to.

**Do.** Reopen `Json.spliced` in `Json.editor`. Beside the slider showing `42` is a
second, dashed box — the **expression box**. Type `32 + 15` and press **Enter**.

The slider jumps to `47`, `model:` reads `jnum 47`, and the `splices:` line gains an entry
with no name — `#06a8242b7fe2` or similar. That is your expression: an ordinary stored
definition, unnamed, which the document now references.

**Do (the part that shows it is real).** Edit a *sibling* — change the `own` key. The
expression box still reads `32 + 15`.

**Point at.** That text did not come from the input remembering what you typed; the widget
was re-rendered from the model. It came from the *document*: the interface asks
`Ui_vocab.origin` which definition the payload value came from, and pretty-prints its
source. Drag the slider instead and the box goes to a bare `47` — you replaced the
expression with a literal, per node, and the sibling expression is unaffected.

**Do.** Name it and commit, then reopen it from the `made:` badge. The box reads
`32 + 15` again. The expression survived a round trip through the store because the
*model* holds a reference to it, not a copy of its value.

**Point at, finally.** Nothing in the editor knows about this. `Json.aNum` is

```
\n: Int. fold [Json.Act] (inject [Json.ActF[Json.Act]] setNum n)
```

— it *places* the number it is handed without ever eliminating it, so a value tagged with
its origin rides straight through the handler, through the action, into the document, and
`Reify` writes it back as a `Ref`. The editor's author did not opt in, and the vocabulary
gained no arm. **An `Int` position is a splice position already**; what was missing was
somewhere to type an expression, which is an interface affordance.

Every scalar widget has one, so this subsumes the picker for scalars: `Json.total` typed
into an expression box is the same splice the picker would make.

---

## The through-line

1. Hide a representation, and the checker enforces it (`Counter`).
2. Touching the representation is an explicit, auditable act (editing context →
   sealing).
3. Two types can share a representation yet stay distinct (`Celsius`/`Kelvin`).
4. Abstract over the representation to write code once (`step`, System-F).
5. A whole module is one value: a struct sealed at a signature (`:>`), private
   members dropped, opened with every name recovered from the sig's labels
   (`mk_counter`).
6. One signature can hide several types at once, and their distinctness catches
   real bugs (`mk_calendar`).
7. Hiding is per-component: manifest type members stay transparent through
   sealing and opening (`VecSig`).
8. Opening works *inside* a function body too — scoped, escape-checked, and
   mint-free (`total`).
9. And a module can be a **GUI**: dispatched by the type it produces, plural per
   term, composed by ordinary application, and committed as a term that records
   its own provenance (`Paint.rgb` / `gray` / `duo`). Its `expand` can compute
   (`Paint.gradient`), its preview can be built from the very function the
   expansion uses, and a drag pad can do what two sliders cannot
   (`Geom.pointEditor`) — while the text route stays one click away.
10. With variants, recursion and text, a GUI's **shape** can follow its model
   rather than being fixed by its author (`Tab.editor`).
11. And the widget vocabulary is not the substrate's either: it is a recursive
   variant plus ten definitions, `Ui.map` included, extensible without touching
   the language (`Ui.*`).
12. A document can **embed another definition** rather than copying its value — a
   splice — and that needs no holes, no quotation and no new type. It needs only that
   a value remember which definition it came from, so storing it keeps the reference
   (`Json.spliced`). Which means a *number* can be given as `32 + 15`: any position a
   widget fills without inspecting is a splice position already, and the editor is
   none the wiser.

Everything above is content-addressed: the opaque and abstract types, the module
values, and the record-field labels are all definitions in one store, referenced
by hash, with human-readable names living only in the namespace.
