# p20 — open questions

Running list. Answered items keep their entry with the answer.

## Open splices — do they need holes either?

p20's splices are **closed**: the referenced definition stands alone, so it cannot
mention variables from the site that splices it. Hazel's splices can — `$slider` inside a
function body may splice `x + 1` where `x` is a parameter — and that is what the hole
apparatus is for.

The lambda-lifting move suggests holes may not be needed here either. A splice mentioning
the client's variables *is a function of them*: store `\x. x + 1` as a closed definition
and have the expansion apply it at the splice site. Then the type is `A -> T` rather than
`T`, the reference machinery is unchanged, and liveness is still ordinary evaluation once
you have something to pass.

What that needs, and why it is a successor rather than a stretch goal:

- the editor must know the splice's **arity and argument types**, which means the model's
  type at that position becomes `A -> T` — a design choice per editor rather than a
  substrate feature;
- it must know **what to pass**, which is the real content of "the client's context": in
  Hazel the context is implicit at the splice site; here it would have to be data the
  editor holds;
- and the ergonomics are worse in the obvious case — a user who wants `x + 1` must
  somehow author `\x. x + 1` and know that `x` is what the editor will supply.

Worth attempting only alongside a concrete editor that needs it. A spreadsheet is the
obvious candidate: a cell whose formula is a function of the sheet.

## Rebinding drift: should a splice pin or follow?

The model holds a hash, so editing the spliced definition under the same name leaves the
document pointing at the old one — **pinned**, in p11's vocabulary. That is safe and
sometimes wrong: a user who edits `Json.total` probably expects documents that splice it
to change.

p11 built the alternative already (`Store.callers_of`, `Store.multi_rebind`, the
`follow-clean:v1` dry-run aspect) but p12 dropped that line. The question is whether a
splice should record the *name* alongside the hash so an interface can offer to follow,
which reintroduces exactly the drift content addressing removes — or whether following is
a namespace-level operation over `Store.references`, applied to documents rather than
stored in them. The second sounds right and needs no format change.

## Quotation, if a view ever needs to see its own splices

Rejected for p20 (see `decisions.md`) because nothing needed it. It becomes necessary the
moment a *view* wants to render a splice differently from the value it stands for —
"show me the name, not the number". Today that is impossible: a view cannot tell a
referenced subtree from an inlined one.

The design is written up in this prototype's plan: `Tnode.Quoted(T)`, `Node.Quote(h)` /
`Node.Unquote(e)`, `Eval.VQuote(h)`, with `Reify` mapping `VQuote(h)` to `Quote(h)`. Note
it would coexist with `VRef` rather than replace it: `VRef` is provenance on an ordinary
value, `Quoted` is a *type* that says "a name for a definition", and only the second can
be cased on.

## Should `absorb` open a document by reference?

`Eval.run` forces its result, which means `absorb_into` on a term `t` (with
`absorb = \j. j`) reifies the whole document rather than producing `Ref(t)`. Without the
forcing it would produce the latter: opening an editor on a definition would model it
*as* that definition, and editing would detach it — which is a coherent and arguably nicer
behaviour (nothing is copied until you touch it).

It was not chosen because forcing at `run` is load-bearing for other reasons (see
`decisions.md`), and because "the model IS the term you opened" has consequences for
provenance that are not thought through: `App(Ref(expand), Ref(t))` where `t` is itself a
committed invocation would chain. Worth revisiting if models get large.

## Is there any structural difference between a splice and a dependency?

`Store.references` returns every `Ref` in a term. In a *reified model* that set is
exactly the splices, because reify emits data only — but in a hand-written model
(`Json.spliced` is one) the references to `Json.obj`, `Json.field` and `Json.num` are
constructor *calls*, not embedded data, and they are indistinguishable by structure. The
interface only avoids showing them because it reads the model of a committed invocation,
which is always reified.

So "what are this document's splices" is currently answered by *where the term came
from* rather than by anything in it. That is fine for the interface and wrong for anything
that wants to reason about it. Sharpening it probably means normalizing a hand-written
model on ingest, which is p18's round-trip question from the other side.

## Should the expression box be a vocabulary arm (`uexpr`)?

Today it is attached by `web/widget_view.ml` to every `Slider` and `Field`. That is why it
cost nothing (see `decisions.md`) and it has two consequences worth weighing:

- an editor cannot **place** it — no view can say "this field takes an expression and that
  one does not", or offer one at a position with no scalar widget at all;
- the renderer infers the expected **type** from the widget's arm (`Slider` → `Int`,
  `Field` → `Str`), so there is no way to offer an expression box for a `Bool`, a record,
  or an editor-specific type, even though the substrate would accept the splice.

A `uexpr: { at: Str, on: T -> m }` arm fixes both, and immediately raises the question the
base vocabulary has so far avoided: the arm is **type-indexed**. `Ui[m]` is parametric in
what handlers return, not in what they receive; `uslider` hard-codes `Int -> m`. An arm
that receives an arbitrary `T` would make the vocabulary `Ui[t, m]`, or need one arm per
scalar type, or need the row polymorphism p20 already found absent.

So the cheap version is `uexprInt` / `uexprStr` beside the existing arms, and the honest
version is a question about what the vocabulary is indexed by. Neither is needed until an
editor wants an expression box somewhere the renderer would not put one.

## Should the picker read back what is already spliced?

`Ui_vocab.origin` recovers the definition behind a *scalar* payload, which is why the
expression box can show its source after a re-render. The picker's `at` field is still
blank for the reason recorded as finding 10 — but that reason is now too strong: the host
decoder *can* see provenance even though a view cannot. Reading a composite child's origin
is the same walk one level down. Not done because the picker sits beside the child rather
than at it, so the decoder would need the child's value, not the picker's.
