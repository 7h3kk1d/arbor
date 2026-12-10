# p19 — Data, recursion, and a widget vocabulary in the store: scope

**Thesis.** p18 left two things on the table, and they turn out to be the same
thing. Its rich editors could not express a GUI whose *shape* depends on its model
(a table: rows arrive and leave), because the language had no way to *build* a
list — only to fold one. And its widget **vocabulary** was substrate-fixed: a
`Tnode.Widget`, ten `Node.t` constructors, and rules for each in the checker, the
evaluator, the parser and the printer, so decentralized extensibility held for
editors and not for widgets.

Give the language data and recursion — **variants**, **isorecursive `Mu`**,
**`Fix`**, **`Str`** — and both fall out. The table editor becomes writable, and
the widget vocabulary becomes an ordinary recursive datatype with ordinary
constructor functions. The migration needed one piece of *notation* that did not
exist: **parameterized type synonyms** (`Ui[m]`).

Forks `p18-rich-editors`. Code: `prototypes/p19-data-and-recursion/`.

## Substrate deltas

Added:

- **`Tnode.Str`** (tag 0x1d) and `Node.StrLit` (0x22) + `Prim(Concat)` (0x06) — a
  primitive text type. A GUI cannot render a caption without it.
- **`Tnode.Variant(list((label, ty)))`** (tag 0x1e), `Node.Inject(vty, tag, e)`
  (0x25), `Node.Case(scrut, arms)` (0x26). Constructor tags are **labels** — the
  same minted sort record fields use — so `Variant` is `Record` with a different
  elimination rule: canonical by sorted label hash, order-insensitive, and a tag
  name shared with a record field *is* that field's label.
- **`Tnode.Mu(body)`** (tag 0x1f), `Node.Fold_mu(mu, e)` (0x27),
  `Node.Unfold_mu(e)` (0x28) — **isorecursive**, with explicit coercions that erase
  at runtime.
- **`Node.Fix(ty, body)`** (0x29) — term recursion; `body` is a function of the
  recursive value itself, so `Fix` needs no name.
- **An evaluator fuel budget** with three outcomes beyond a value: `Stuck_at`
  (wrong), `Exhausted` (the step budget ran out — "not yet"), and `Too_deep` (the
  *host* stack ran out first).
- **Record update** `{ e with x = v }` — pure sugar, resolved into a `Let` plus a
  full record literal, so it is hash-identical to writing the literal by hand.
- **Parameterized type synonyms** as a fourth definition sort — `Definition.Synonym`
  (`syn.re`, sort byte `'S'`) holding `{arity, body}` with the parameters as free
  `TVar`s, `Store.ingest_synonym`, `Resolver.declare_synonym` / `expand_synonym`,
  `Surface_ty.App`, a `main_ty_decl` parser entry (`type Ui[m] = …`), the REPL's
  `:type`, the web type form, and `Namespace.expansions` (the notation memo, keyed
  by the synonym's hash). Expansion reuses `Typecheck.retarget` unchanged.
- **`src/ui_vocab.re`** — the widget vocabulary as *stored definitions*, plus a
  host-side `decode` over ordinary values.
- **`src/demo_editors.ml`** — the seeded rich-editor demo content, moved out of
  `web/` so the test suite can seed it and check it.
- **`{}` — unit as the empty record** (two parser productions; the bootstrap binds
  `Unit`). A record's fields are labels, so a record with none has exactly one value;
  no node, tag, or rule was needed. `Ui.button`'s handler is `{} -> m`.
- **`Eval.VFold(mu, v)` and `Eval.VNil(elem)`** — the isorecursive coercions stop
  being erased and the empty list keeps its element type, because `Reify` needs both.
  See finding 12.
- **The JSON tree editor** (`src/demo_editors.ml`) — a recursive model, a recursive
  action type, and paths built by `Ui.map`. See finding 13.
- **Optional MVU** — a provider may add `type action = A` and
  `update: action -> model -> model`, with `view: model -> Ui[action]`. Absent, a
  provider means what it did before, because that is the same protocol with
  `action = model` and `update = \a. \m. a`. `Rich_editor` splits into `interact`
  (apply a handler, store what it produced) and `fold_action` (fold one stored action
  into a model), with `step` composing them.

Removed (tags retired, not reused):

- **`Tnode.Widget`** (0x1c) and the **ten `Node.t` widget constructors**
  (0x1b–0x21, 0x23, 0x24, 0x2a), with their cases in `equal_ty`, `normalize_type`,
  `shift_ty`, `subst_ty`, `occurs_tvar`, `retarget`, `normalize_term`, `synth`,
  `eval`, `Pretty.ty_to_string`, `Pretty.term_prec`, `Surface`, `Surface_ty`, the
  lexer, and the parser.
- **`Eval.VWidget`** and its host-side `widget` tree, plus `wmap`,
  `compose_handler`, `compose_handler2`, `widget_spine`.
- **The `@` sigil** — no longer part of the language.
- **`Reify`'s widget refusal** — subsumed by its closure refusal.

## The vocabulary, in full

```
type UiF[m, w] = variant {
  uslider: { at: Int, on: Int -> m },
  utoggle: { at: Bool, on: Bool -> m },
  ufield:  { at: Str, on: Str -> m },
  ubutton: { text: Str, on: Bool -> m },
  upad:    { x: Int, y: Int, on: Int -> Int -> m },
  uswatch: { r: Int, g: Int, b: Int },
  ulabel:  Str,
  urow:    List w,
  ucol:    List w }
type Ui[m] = mu w. UiF[m, w]

Ui.slider : forall m. Int -> (Int -> m) -> Ui[m]        -- and eight more
Ui.mapList: forall a. forall b. (Ui[a] -> Ui[b]) -> List Ui[a] -> List Ui[b]
Ui.map    : forall a. forall b. (a -> b) -> Ui[a] -> Ui[b]
```

Splitting the layer (`UiF`) from the fixed point (`Ui`) is the ordinary
base-functor idiom, and here it is load-bearing rather than stylistic: `inject`
needs the *unrolled* variant type, which is exactly `UiF[m, Ui[m]]`.

## Findings

**1. `Ui.map` is the measure of the migration.** It is Elm's `Html.map`, and in
p18 it *had* to be a substrate primitive: polymorphic and structural at once, over
a datatype the substrate owned. In p19 it is fifteen lines of `fix` + `unfold` +
`case` + `fold`. The widget interpreter's one interesting job now lives in the
store, and widget composition (`Paint.duo` embedding `Paint.rgb#view`) runs through
user code.

**2. What was missing was notation, not type theory.** The exploratory test in
p19's earlier commit established that the datatype, its values, an arbor traversal
over it, and even a fully polymorphic `wmap` all *already* worked — `forall m. mu
w. …` is accepted, so the polymorphic type was expressible. The blocker was that
`Ui a` was a **parse error**: no way to name a parameterized type. Without it every
occurrence expanded inline and the polymorphic map cost ~1000 characters. A
synonym is eliminable — `Ui[Colour]` and its expansion are the same definition, so
nothing acquires kind `* -> *`, and there is no kind judgment, no type-level beta,
no F-omega. OCaml and SML do exactly this and are likewise not higher-kinded.

**3. The boundary moved rather than vanished, and where it sits now is the
interesting part.** The substrate knows nothing about widgets. What an interface
must know is a set of **tag names** (`uslider`, `urow`, …), resolved through the
namespace exactly as the rich-editor protocol resolves `view` — one file,
`web/widget_view.ml`, of "what a slider looks like in a browser". Consequently:

- a **composite** widget (labelled slider, table row, `Ui.mapList`) is a
  definition and needs no host change;
- a **new primitive** is also a legitimate definition — add an arm to `UiF`, write
  a constructor, and it type-checks, evaluates and maps through `Ui.map` — but it
  renders as a *named placeholder* until some interface learns to draw it.

That is the same relationship `Prim(Add)` has to the host's arithmetic. The claim
"the vocabulary is user-definable" is true; the claim "pixels are user-definable"
is not, and the placeholder is where the difference shows.

**4. Notation is forgotten only if you decline to address it.** This finding was
first written as "notation is what content addressing forgets", and that was too
strong — the correction is the more interesting version.

A *type* carries no trace of the synonym that produced it, so `Pretty.ty` needs
`Namespace.expansions`: a session-local memo of expansions the resolver performed,
which means a type that arrived by instantiating a `forall` (the checker's `TyApp`
substitution) prints as its full unrolling until someone writes the notation once
(declaring a provider sig does). That part stands.

But the *abbreviation* is addressable, and separating the two is the whole insight.
Hashing the type **function** would need F-omega — a type-level lambda, kinds,
type-level beta. Hashing the **abbreviation** needs an arity and a body with free
type variables, both of which the type language already had; expansion is
substitution, and `Typecheck.retarget` (written for ascription and open) does it
unchanged. So a synonym is a definition: it has a hash, several names may denote it,
renaming is rebinding, and the memo keys by the hash rather than by a string — which
is what makes it incapable of lying. What content addressing forgets is the *names*
— of the synonym and of its parameters — exactly as it forgets every other binder
name. See `decisions.md`, "A synonym is a content-addressed definition".

Two consequences worth keeping in view. `type Ui[m]` and `type Ui[model]` are the
same definition, since parameter names are binder names. And a synonym's body, read
under its own parameters, *is* that synonym applied to its own parameters — so the
memo folds it back and a declaration prints as `type Ui[t] = Ui[t]` unless notation
is suppressed at the root of a body print. That degeneracy is inherent, not a bug in
the memo.

**5. Expansion cycles are unrepresentable, structurally.** A synonym's body is
resolved once, at declaration, and stored — so by the time the name is bound there
is no textual expansion left to loop, and the expander is a plain substitution with
no occurs check and no depth limit. Resolving the body eagerly also mints the labels
it declares (a declaration is a mint site, as for every other type declaration). A
body that mentions the name being declared is still rejected, but only to keep the
error useful: it could not loop either way (it would simply mean the previous
definition of that name), and it is almost always someone reaching for recursion,
which is what `mu` is for.

**6. Isorecursive because content addressing chose it.** An *equirecursive* type is
a cyclic graph: you cannot hash a cycle without first computing a fixpoint, nor
compare two of them without a bisimulation. `Mu(body)` is acyclic, hashes like any
other node, and leaves `equal_ty` a structural walk. This is a case where the
storage model settled a type-theory question that is usually argued on ergonomics.

**7. A fuel budget is mandatory once recursion exists, and needs three outcomes.**
The interface evaluates on every keystroke and every render, so one divergent term
without a budget hangs the browser with no way back. `Exhausted` is deliberately
not `Stuck`: a stuck term is wrong, an exhausted budget only means "not yet".
`Too_deep` (catching the host's `Stack_overflow`) is the belt to that braces —
learned the hard way, when a 1_000_000-step budget let a deep term overflow the JS
stack inside a DOM handler and the interface silently stopped updating.

**8. Labels serve as constructor tags with no new machinery**, cashing in
design/11's "one label sort serving field names, variant tags, constructor names,
method names". Two variants sharing a tag name share its label — intentional
sharing, exactly as for record fields.

**9. Moving the demo content into `src/` made it testable.** The six seeded editors
are the most intricate arbor code in the prototype (a `view` that cases on a
variant, an indexed list rebuild folded into a function of the index, a `fix` that
generates rows), and until p19 the only way to know they still worked was to open
the browser and click. `src/demo_editors.ml` + one test now checks that every
provider is recognized, every view renders, the table editor's GUI follows its
model through a click, and every seeded test passes. `seed` returns its failures
rather than raising, and the editor pane shows them — a definition quietly missing
from the namespace is the failure mode that costs the most time to notice.

**10. MVU's benefit is about where the fold happens, not about handler shape.** The
advertised win is that a handler stops rebuilding the whole model. The real one, found
by clicking a button twice quickly rather than by reasoning:

A replace-style handler closes over the model as of its render, so it is a *constant
function* of the current model and two interactions against one rendered widget cannot
compose — the second silently wins. Actions remove that from the handler. But folding
the action inside the DOM handler puts it straight back one level up, because the
widget tree also closed over the model when it was rendered: three `+ num` clicks in
one tick added **one** row. Storing the action and folding it in the interface's own
state-update step — where the current model is whatever the state says — makes three
clicks add three rows.

**The substrate supplies `update`; the interface owns the fold.** An interface that
applies `update` anywhere a render-time value is in scope has gained nothing, which is
why `Rich_editor` exposes `interact` and `fold_action` separately instead of one
`step`. The secondary, visible effect is that an action-emitting view needs only the
data it draws: `Tab.cellView`, `Tab.rowView` and `Tab.controls` stopped taking the
model, and `Tab.controls` became a constant.

**12. Reification is part of the semantics, so values carry what terms need.** Two
failures, one shape, both found by the first editor with a *recursive model*. A `Json`
document evaluated to the same value as its unrolling, so reify emitted the unrolling
and every nested position typed `Json` rejected it. And `setObj` produces an empty
object, which could not be stored at all because `Node.Nil` needs an element type that
`VNil` had discarded — visible in the browser as a retype button that silently did
nothing.

Both were fixed by carrying the type in the value, which `VInject` had already
established as the pattern. The generalization is the useful part: **"what does the
evaluator erase?" is not only a performance question here**, because an interaction's
result must become a stored definition. `Lam`'s annotation and `TyLam` stay erased —
reify refuses closures anyway, and no model is polymorphic — but that is now a stated
position rather than an accident.

**13. A recursive action type IS a path.** The table editor addresses a cell with one
index; a tree needs a path, and `Json.Act = mu a. variant { …, into: { at: Int, sub: a } }`
gets one with no path machinery. A parent maps its child's actions through
`Json.aInto k`, and `Ui.map` composes those wraps as the tree nests — so a widget three
levels down emits `into{2, into{0, setStr "x"}}` without any node knowing its own
position. This is the first thing here that needs recursion on both sides at once: the
model (`Mu`), the action type (`Mu`), the view (`fix`) and the update (`fix`).

Two smaller notes. `Json.onArr`/`Json.onObj` compose (`onObj f (onArr g j)` rewrites
whichever container `j` is), which keeps the exhaustive six-arm `case` in two places
instead of six — the nearest thing to a traversal combinator the language can express.
And both editors independently defined `snoc`/`updAt`/`dropAt`: there is no library
layer, and two editors is where that begins to hurt.

**14. The table editor's load-bearing trick is a fold into a function.** Lists have
only `fold` and no destructuring, so an *indexed* rebuild folds into a function of
the index and applies it to `0`:

```
Tab.setAt = \i: Int. \c: Tab.Cell. \rows: List Tab.Cell.
  (fold rows (\k: Int. nil [Tab.Cell])
     (\x: Tab.Cell. \acc: Int -> List Tab.Cell. \k: Int.
        if k == i then cons c (acc (k + 1)) else cons x (acc (k + 1)))) 0
```

And `Tab.app` is one System-F append used at both `List Tab.Cell` and
`List Ui[Tab.Action]` — System-F earning its keep rather than decorating a demo.

## Limits

- **No inference, so every constructor use carries its type argument**:
  `Ui.slider [Paint.Color] m#r h` where p18 wrote `@slider m#r h`. This is the
  visible cost of the migration.
- **A new *primitive* widget still needs a host renderer case.** Extending `UiF`
  is legitimate and checked; drawing the result is not. See finding 3.
- **Notation is not recoverable from a stored type** except through the expansion
  memo. See finding 4.
- **The evaluator is not tail-recursive.** The 100_000-step budget is tuned to land
  just below the host stack's own limit under js_of_ocaml (~2000 levels of arbor
  recursion, at a measured ~50 steps per level); raising it only lets the host
  crash first. A CEK-style evaluator would make the budget the only limit.
- **Still no splices and no liveness** (p18's limits, unchanged): the GUI cannot
  contain a *client* sub-expression (that needs holes), and nothing evaluates live
  inside it beyond the model.
- **MVU is available but only one editor uses it.** `Tab.editor` is ported; the five
  `Paint`/`Geom` editors stay replace-style, which is the honest state of the
  experiment rather than an oversight — six actions cost a variant plus a six-arm
  `update`, and for three sliders over a colour that is not obviously worth it.
- **`Str` has no operations beyond `++` and `==`.** No length, no slicing, no
  conversion to or from `Int` — so a text cell cannot be validated or parsed inside
  arbor.
- ~~**No `Unit`.**~~ Fixed: `{}` is the empty record, and the empty record is unit.
- **Variants must be eliminated exhaustively and have no default arm**, since there
  is no way to inhabit an arbitrary result type.

## What p17/p18 still holds

Everything in `docs/prototypes/p17-translucent-modules/00-scope.md` (the rank rule,
ascription, n-ary and local open, frozen opened types, blocked module-producing
functors) and in `docs/prototypes/p18-rich-editors/00-scope.md` (the five-component
provider sig, dispatch by expansion type, `absorb` with no round-trip law, `model`
manifest rather than opaque, the invocation as `App(Ref(expand), Ref(model))`)
carries forward. The one p18 change is that `view`'s codomain is `Ui[model]`,
resolved through the namespace, with `~vocab` to point the protocol at a different
vocabulary.
