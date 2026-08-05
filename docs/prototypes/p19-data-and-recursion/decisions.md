# p19 — decisions

ADR-lite. Append-only; a reversal gets a new dated entry rather than an edit.

## 2026-08-04 — Variant tags are labels

**Decision.** A sum type is `Tnode.Variant(list((label-hash, ty-hash)))`, canonical
by sorted label hash. Constructor tags are drawn from the same minted `Label` sort
as record fields, so a tag name shared with a field *is* that field's label.

**Why.** design/11 proposed one label sort serving field names, variant tags,
constructor names and method names; this is the first prototype in a position to
test it, and it needed no new machinery. `Variant` is `Record` with a different
elimination rule — order-insensitive, rename-stable, and sharing-by-name.

**Cost, stated.** Tag names live in a flat label namespace, so `ctext` in one
variant and `ctext` in another are the same label whether or not that was intended.
That is the same trade record fields already made (p16), and the same escape hatch
applies: bind a differently-named label.

## 2026-08-04 — Recursive types are isorecursive

**Decision.** `Mu(body)` with explicit `fold [Mu] e` / `unfold e` coercions that
erase at runtime, rather than equirecursive types with implicit unrolling.

**Why.** Content addressing settles it. An equirecursive type is a cyclic graph:
hashing one requires computing a fixpoint first, and comparing two requires a
bisimulation. `Mu(body)` is acyclic, hashes like every other node, and leaves
`equal_ty` a structural walk. The usual ergonomic argument for equirecursive types
never gets to be the deciding one here.

**Cost, stated.** Every construction and destruction of a recursive value carries a
coercion, which is visible in `ui_vocab.re`'s constructors
(`fold [Ui[m]] (inject [UiF[m, Ui[m]]] … )`).

## 2026-08-04 — `Fix` for term recursion, and a fuel budget with three outcomes

**Decision.** `Fix(ty, body)` where `body` is a function of the recursive value
itself (so no name is stored). The evaluator carries a step budget, and `run`
reports `Value | Stuck_at | Exhausted | Too_deep`.

**Why.** `Mu` makes `Y` encodable, but `Fix` is far more usable and the budget
bounds it either way. The budget is not a nicety: the interface evaluates on every
keystroke and render, so one divergent term without it hangs the browser with no
way back. `Exhausted` must not be `Stuck` — a stuck term is wrong, an exhausted
budget means only "not yet", and a caller may legitimately retry. `Too_deep`
catches the *host* `Stack_overflow`, which is not optional: uncaught, it escapes
the DOM handler and the interface silently stops updating.

**Cost, stated.** The budget (100_000) is tuned to the host's own stack limit
rather than to anything about arbor, because the evaluator is not tail-recursive.
Raising it does not buy deeper recursion; it lets the host crash first. A CEK-style
evaluator would make the budget the only limit.

## 2026-08-04 — CBV requires `fix`'s body to be a function literal

**Decision.** `Fix(_, Node.Lam(...))` ties the knot directly (the closure's captured
environment contains that closure); any other body is `Stuck` with a message saying
so.

**Why.** Two wrong turns, recorded because they look right. Re-evaluating the `Fix`
node from inside the closure body misaligns every de Bruijn index past the binder.
And `lazy` does not help, because building the environment list is strict —
`[Lazy.force(self), ...env]` forces the knot before `eval` runs. Requiring a
literal function is the same restriction OCaml's `let rec` imposes, and saying so is
better than diverging: `fix f: Int. f` has no value to compute.

## 2026-08-04 — Record update is sugar, not a node

**Decision.** `{ e with x = v }` resolves into `Let(e, Record_lit(all fields))`,
taking `x` from the update and the rest by projection from the bound base. No new
node, no new type, no traversal cases.

**Why.** The stored form is hash-identical to writing the literal out by hand,
which is the property that makes the sugar safe: two programs that mean the same
thing *are* the same definition. The `Let` also means `e` is evaluated once rather
than once per unmentioned field.

**Note.** The binder's name is unlexable (it contains a space), so no surface
identifier can reach or shadow it.

## 2026-08-04 — Parameterized type synonyms are notation, expanded at resolution

**Decision.** `type Ui[m] = …` records `(params, body, source-text)` in the
namespace — not the store. `Ui[T]` is expanded by the resolver before anything is
hashed, so `Ui[Colour]` and its expansion are literally the same definition.
Nothing ever acquires kind `* -> *`.

**Why.** This was the one thing the widget migration needed, and it is much smaller
than what it was first mistaken for. Higher-kinded quantification was never the
blocker (`forall m. mu w. …` already type-checked); the blocker was that a
parameterized type could not be *named*. OCaml and SML do exactly this and are
likewise not higher-kinded; when you genuinely need to abstract over a constructor,
the answer there (and here) is a functor over a sig with a type member.

**Consequences accepted.** (a) A synonym has no hash, so it cannot be a definition,
cannot be bound by `rebind`, and does not appear in the namespace tree — the
browser lists synonyms separately, showing the source text, which is the one thing
the store cannot keep. (b) An abbreviation is **not recoverable** from a stored
type; the printer folds it back only from `Namespace.expansions`, a session-local
memo of expansions the resolver performed.

**Rejected.** (a) *A `Tnode.Lambda`/kind system* — F-omega, for a printing and
brevity problem. (b) *Making the synonym a definition with its own hash* — there is
nothing of kind `*` to hash. (c) *An occurs check or depth limit in the expander* —
unnecessary, because declaration rules cycles out first. Three checks, all at
declaration: the body may not mention the name being declared (a syntactic check,
whose message points at `mu`, which is the tool the user actually wants); the body
is resolved eagerly with the old definition out of scope, so a redefinition cannot
sneak a self-reference in through the back door; and that eager resolution also
mints the labels the body declares. Declare-before-use then makes indirect cycles
unrepresentable rather than detected, so the expander itself is a plain
substitution.

## 2026-08-04 — The widget vocabulary moves into the store; `Tnode.Widget` and the ten `W*` constructors are retired

**Decision.** Delete the substrate's notion of a widget. `Ui[m] = mu w. UiF[m, w]`
is a stored datatype, its nine constructors and `Ui.map` are stored polymorphic
definitions (`src/ui_vocab.re`), and a rich editor's `view` returns `Ui[model]`
resolved through the namespace's synonym table. Encoding tags 0x1b–0x21, 0x23,
0x24, 0x2a (terms) and 0x1c (types) are retired, not reused.

**Why.** p18 recorded this as its largest limit: the `view` was user-authored but
the vocabulary was not, so decentralized extensibility held for editors and not for
widgets. Once variants + `Mu` + System-F existed for the table editor, the
vocabulary needed nothing else — and `Ui.map`, the one operation that genuinely
*could not* have been a user definition in p18 (polymorphic and structural at
once), became fifteen lines of arbor.

**What it cost.** Explicit type application at every constructor use
(`Ui.slider [Paint.Color] …`), because arbor has no inference.

**What it did not cost.** Nothing was added to the substrate for it. The p18
round-trip obligation got *easier* — the ten widget printing cases that needed
sigils and annotations are gone, and a widget prints as `App`/`TyApp`/`Ref`, which
already round-tripped.

**Where the boundary is now, precisely.** An interface must know a set of tag
*names*, resolved through the namespace exactly as the rich-editor protocol
resolves `view`. Composite widgets and combinators are definitions and need no host
change; a new *primitive* is a legitimate definition that renders as a named
placeholder until an interface learns to draw it. `Ui_vocab.decode` is a plain
reader over ordinary values — no evaluator, no checker, no hash — which is the
difference from p18's `Eval.widget`.

**Rejected.** (a) *Keeping the built-ins alongside a stored vocabulary* — two ways
to say the same thing, and the finding would have been muddled. (b) *Making the
renderer table-driven from the store* (a definition mapping tags to some primitive
drawing vocabulary) — that only moves the fixed vocabulary down a level; something
must bottom out in pixels, and pretending otherwise would be dishonest. (c)
*Hard-coding the vocabulary name `Ui` in the protocol* — it is a defaulted
parameter instead, so the protocol names its vocabulary the way it names its
components.

## 2026-08-04 — The demo editors live in `src/`, and `seed` reports its failures

**Decision.** Move the rich-editor bootstrap content out of `web/substrate.ml` into
`src/demo_editors.ml`, returning a list of failures rather than silently dropping
them. The test suite seeds it into a fresh store.

**Why.** The seeded editors are the most intricate arbor code in the prototype, and
until now the only way to know they still worked was to open the browser and click.
A native test can check that every provider is recognized, every view renders, the
table editor's GUI follows its model through a click, and every seeded test passes.
A definition quietly missing from the namespace is the failure mode that costs the
most time to notice, so the editor pane shows the failures too.

**Note.** This is an operational decision about the prototype's own testability
rather than a substrate design commitment; it is recorded here because it changed
where code lives.

## 2026-08-04 (later) — A synonym is a content-addressed definition

**Decision.** Reverses consequence (a) of the previous entry. A parameterized type
synonym is a fourth `Definition.t` sort (`Synonym(Syn.t)`, sort byte `'S'`) holding
`{arity, body}`, where the body is an ordinary stored type whose free `TVar`s are
its parameters — declaration position p is `TVar(arity - 1 - p)`, a telescope with
the last parameter innermost, exactly as nested `Forall`s read. It has a hash, it
binds through `Namespace.rebind` like anything else, and the notation memo keys by
that hash. `Namespace.syns`, the `src` text field, and `forget_expansions` are gone.

**Why.** Asked directly whether synonym names were content-addressed or renamable
like everything else, and they were not: one name each, no aliases, no rename, and
a memo keyed by a *string* that a redefinition could turn into a lie (fixed once by
invalidation, in the entry above — the fix worked but the keying was the problem).

The distinction that made this cheap is the one the previous entry missed. Hashing
the type **function** does need F-omega: a type-level lambda, kinds, type-level
beta. Hashing the **abbreviation** needs none of it — an arity and a body with free
variables are both things the type language already had, and expansion is
substitution. `Typecheck.retarget`, the parallel telescope substitution written for
ascription and open, does it unchanged: `ws` = the arguments indexed by TVar,
`drop` = the arity, `lift` = 0. **No new substitution machinery, no kind judgment,
and nothing ever acquires kind `* -> *`** — expansion still happens at resolution
and a synonym is still not a type.

**What it bought.** Aliases (`Widget[m] = mu w. UiF[m, w]` declared separately IS
`Ui`, same hash, verified in the browser); rename-by-rebinding, with the notation
following the rename because the printer looks the name up now; a memo that cannot
go stale; and the stored source text is unnecessary, because the declaration is
regenerated by `Pretty.synonym` — which round-trips, extending p18's obligation
from terms to declarations.

**What it cost, stated.** (a) Parameter names are dropped and regenerated, so
`type Ui[m]` and `type Ui[model]` are the same definition — consistent with every
other binder here, and a real change in what a declaration's text means. (b) A name
now resolves to a hash whose definition is *not a type*, so `Definition.Type` sites
gain a case and "bound but unusable bare" replaces "not in the namespace at all" as
the failure mode (`needs_args` carries the message). (c) One genuine subtlety, found
in the browser: a synonym's body, read under its own parameters, IS that synonym
applied to its own parameters, so the memo folds `Ui`'s body back to `Ui[t]` and the
declaration printed as `type Ui[t] = Ui[t]` — correct and useless. `Pretty` suppresses
notation at the root of a body print; there is a regression test.

**What it revises.** p19's finding that "notation is what content addressing
forgets" was too strong. Notation is forgotten only if you decline to address it;
what content addressing genuinely forgets is the *names* — of the synonym and of its
parameters — which is the same thing it forgets everywhere else.

## 2026-08-05 — Unit is the empty record

**Decision.** `{}` is a type and a value, added as two parser productions. No new
`Tnode`, no new `Node`, no tag, no checker rule, no evaluator case. The bootstrap
binds the name `Unit`, so every empty record prints as `Unit`.

**Why.** A record's fields are labels; a record with no labels carries no
information and has exactly one value. Unit is therefore already in the type
language and only the grammar was refusing to write it — `ty_field_list` and
`lit_field_list` both required at least one field. `\x: {}` and `\x: Unit` resolve to
the same hash, because `Unit` is a name for `Record([])` and nothing else.

**What it unblocked.** `Ui.button`'s handler becomes `{} -> m` instead of the
vestigial `Bool -> m` invoked with `true`, and — the reason it mattered now — half of
a realistic action type carries no payload (`addText`, `addNum`, `reset`). A `Bool`
in each of those would have been the wart repeated six times.

**Rejected.** A primitive `Tnode.Unit` with its own tag: eight files of traversal
cases for a type the label sort already gives us. Recorded because the cheap answer
was only visible after p16 made fields labels.

## 2026-08-05 — MVU is optional, and replace is its degenerate case

**Decision.** A provider may declare two more sig components:

    type action = A,  view: model -> Ui[action],  update: action -> model -> model

A provider without them is unchanged in meaning, because it is the SAME protocol
with `action = model` and `update = \a. \m. a` — which is exactly what "a handler
returns the new model" says. `Rich_editor.provider` gains `mvu: option(mvu)`; the
five existing editors are untouched and `Tab.editor` is ported.

**Why the vocabulary needed no change.** `Ui[m]` is parametric in what its handlers
RETURN, not in "the model". `Ui[Action]` was already well-typed, and `Ui.map` is
Elm's `Html.map`, which maps *messages* — p19 had simply been instantiating it at
the model type. The MVU shape was latent in the vocabulary from the start.

**Why it was blocked until now.** p18 listed this under "entangled with adding
variants": an action type is a variant, and there were no sum types to write one
with. p19's variants paid for it.

**Why `action` is manifest.** `update : action -> model -> model` mentions it in the
domain, so avoidance would refuse to project `update` out of a sealed module if it
were opaque — the same argument that forced `model` manifest, minus the
serializability half (actions are consumed immediately, never stored).

**The finding, which is not the one expected.** MVU's advertised benefit is that a
handler stops rebuilding the whole model. The real one is about WHERE the fold
happens, and it was found by clicking twice quickly in the browser rather than by
reasoning.

A replace-style handler closes over the model as of its render, so it is a constant
function of the current model and two interactions against one rendered widget
cannot compose — the second silently wins. Actions remove that from the *handler*.
But folding the action inside the DOM handler reintroduces it one level up, because
the widget tree also closed over the model when it was rendered: three `+ num`
clicks in one tick added **one** row. Storing the action and folding it in the
interface's own state-update step — where the current model is whatever the state
says — fixes it: three clicks in one tick now add three rows.

So the division of labour is the point. **The substrate supplies `update`; the
interface owns the fold.** An interface that applies `update` anywhere a render-time
value is in scope has not actually gained anything. `Rich_editor` reflects this by
exposing `interact` (apply handler, store what came out) and `fold_action` (fold one
stored action into a model) separately, with `step` as the convenience composition
for callers that hold the current model already — tests, a REPL, any
non-incremental interface.

**Also visible in the ported editor.** `Tab.cellView`, `Tab.rowView` and
`Tab.controls` stopped taking the model — `Tab.controls` is now a *constant* — because
a view that emits actions needs only the data it draws. That is the same reason
composition gets simpler: `Ui.map [inner] [outer] Wrap` instead of a model rebuild
capturing the outer model.

**Cost, stated.** Six actions cost a variant declaration plus a six-arm `update`, and
every action construction carries `inject [Tab.Action] …` because there is no
inference. Whether that trade is right for a three-slider editor is exactly why the
pair is optional rather than required.

## 2026-08-05 — A value carries whatever its term form cannot reconstruct

**Decision.** `Eval.VFold(mu, v)` and `Eval.VNil(elem)` carry type information, joining
`VInject(vty, tag, v)`. The isorecursive coercions are no longer erased at runtime —
`fold` wraps, `unfold` strips — and the empty list keeps its element type.

**Why.** Both were found by the JSON tree editor, the first editor whose *model* is
recursive, and both are the same failure: `Reify` could not rebuild a term the
evaluator had thrown information away from.

- A `Json` document evaluated to the same value as its unrolling, so reify emitted the
  unrolling and every nested position whose type says `Json` rejected it
  (`init did not reify: type mismatch`).
- `setObj` produces an empty object, and `Node.Nil` needs an element type that `VNil`
  did not have (`cannot reify an empty list: its element type is not recoverable` —
  observed in the browser as a retype button that silently did nothing).

**The general shape, which is the finding.** In a content-addressed substrate
**reification is part of the semantics**: an interaction's result must become a stored
definition, so a value has to retain whatever its term form cannot reconstruct. That
makes "what does the evaluator erase?" a question with consequences beyond
performance, and it is answered per-form:

| term form | erased? | why it is fine or not |
|---|---|---|
| `Inject(vty, …)` | no — `VInject` carries `vty` | p19 got this right first time |
| `Fold_mu(mu, …)` | was, now no | a recursive model could not round-trip |
| `Nil(elem)` | was, now no | an empty container could not be stored |
| `Lam(ann, …)` | yes | reify refuses closures anyway — the serializability rule |
| `TyLam`/`TyApp` | yes | a polymorphic value in a model would reify with a free `TVar`; no model is polymorphic, so this is latent rather than fixed |
| `Struct` | yes (type members) | a module in a model would lose them; models are data |

**Cost, stated.** Three value forms now mention types, which is a smell if you read
values as "the semantics" — but the alternative is the type-directed reify the header
of `reify.re` has always named, threading an expected type through every case. The
cheap version was cheap because `VInject` had already set the precedent.

## 2026-08-05 — The JSON tree editor: a recursive action type is the path

**Decision.** `Json.Act = mu a. variant { …, into: { at: Int, sub: a } }`, and a
parent's view maps each child's actions through `Json.aInto k`.

**Why.** A tree needs to address a node by a PATH, and this gets one without inventing
path machinery: `Ui.map` composes the wraps as the tree nests, so a widget three levels
down emits `into{2, into{0, setStr "x"}}` without any node knowing where it sits.
`Json.update`'s `into` arm is the mirror image — descend by rebuilding the addressed
child with `upd r#sub` applied to it. The test that matters drives a widget found by
walking the *rendered* tree and checks the result equals applying the path action
directly, which is the claim "the view built the right path" rather than "update works".

**Consequences worth naming.**

- This is the first editor to need recursion on *both* sides. `Mu` was added for the
  widget vocabulary and the table's cells; here it is the model, the action type, the
  view (`fix`) and the update (`fix`) at once.
- `Json.onArr`/`Json.onObj` — rewrite a container, pass anything else through —
  compose: `onObj f (onArr g j)` handles whichever container `j` is. That keeps the
  exhaustive six-arm `case` in two places instead of six, and is the closest thing to a
  traversal combinator the language can express today.
- Both editors independently defined `snoc`/`updAt`/`dropAt`. There is no library
  layer, and two editors is where that starts to show.
