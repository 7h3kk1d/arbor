# p19 — open questions

Running list. Answered items keep their entry with the answer.

## Answered: should a synonym itself be content-addressed?

**Yes, and it cost almost nothing.** A synonym is now a fourth `Definition.t` sort
holding an arity and a body whose free type variables are its parameters; expansion
is `Typecheck.retarget`, the parallel telescope substitution already written for
ascription and open. Aliases, renames, and a memo that cannot go stale all follow
from the name being an ordinary namespace binding. The distinction that made it
cheap: hashing the type *function* needs F-omega, hashing the *abbreviation* does
not. See `decisions.md` (2026-08-04, later) and finding 4.

What remains open from it: parameter names are now dropped and regenerated, so
`type Ui[m]` and `type Ui[model]` are one definition — right by the substrate's own
lights, and still worth watching for whether declaration text wants a place to live
(the same question p9 raised about comments and p18 about source formatting).

## Splices, and whether they really need holes

The next thing wanted from the JSON editor is a **splice**: a node whose value is a
*client sub-expression* rather than a literal — `{ "total": <2 + 2> }` — evaluated live
inside the editor. p18 filed this as needing holes, and holes are what this line
dropped at p12. The tree editor makes it worth re-examining, because it may be much
cheaper here than that framing suggests.

In Hazel a splice needs a hole because the expansion is a *term with a gap* and the
client expression fills the gap. In a content-addressed store the enclosing term does
not need a gap: it can `Ref` another definition. So a splice could be

    jexpr: <a reference to a definition of type Json>

and the committed expansion contains `Ref(h)` at that position. Liveness of the splice
is then just evaluating that definition, which already works, and "editing the splice"
is opening an editor on it — a nested session, which is an interface concern rather
than a term one.

What is actually missing is **quotation in its minimal form**: a value that *names* a
definition without dereferencing it. `Node.Ref(h)` exists and type-checks
(`type_of_ref`), but evaluating it dereferences, so a model cannot hold a reference —
and a model is a value. That suggests one small addition: a type constructor and a value
form for a quoted reference (`Quoted T` / `VRef(h)`), with `Reify` mapping `VRef(h)` to
`Ref(h)`. Note the shape is the same as the previous three fixes: a value carrying what
its term form needs.

Open sub-questions if that route is taken: does the checker need `Quoted T` to be
covariant in any sense; what happens when the referenced definition is *rebound* (the
splice follows the hash, so nothing dangles — which is the p18 editor-versioning answer
again); and whether a *hole* is still wanted for the case where the client expression
does not exist yet, or whether "a reference to a definition that is itself an editor's
output" covers it.

## Where does editor-only state live?

Every model so far is exactly the document. A tree editor wants a **selection** or a
collapsed/expanded set, which is state the editor needs and `expand` should drop —
`model = { doc: Json, focus: List Int }` with `expand = \m. m#doc`. Nothing blocks it;
what is missing is any way for the vocabulary to *show* focus, since it has no styling
at all. So the honest question is whether selection is a widget-vocabulary concern (a
`uselected` wrapper?), a host concern (the renderer highlights whatever the model says),
or a sign that the vocabulary needs attributes.

## The retype bar is noisy, and that is a view problem

Every JSON node renders six retype buttons, always. It reads as clutter, and the fix is
not in the substrate or the renderer — it is in `Json.retype` and `Json.view`, which are
stored definitions the user can edit. That is the migration paying off in an unglamorous
way: the *taste* of the interface is now user-editable, and the ugliness is attributable
to the view rather than to the host.

## Can notation be recovered from a stored type without a memo?

`Pretty.ty` folds `Ui[Colour]` back from `Namespace.expansions`, which only knows
the expansions the resolver performed this session. A type that arrived by
instantiating a `forall` prints as its full unrolling.

A complete alternative exists and was deliberately not built: resolve each synonym
once against a *sentinel* type per parameter, keep the resulting skeleton, and fold
a target type by first-order matching against it (collecting what sits where the
sentinels are, unshifting by the number of binders crossed, and requiring the
collected arguments to agree). That is a decision procedure over the stored bytes
rather than a cache, so it would answer for types this session never resolved. It
is ~50 lines with real de Bruijn subtlety, for a printing nicety. Worth doing if a
successor makes synonyms load-bearing in more than one place.

## What is the right unit for "a vocabulary" as a first-class thing?

Right now a vocabulary is a *convention*: a synonym named `Ui`, a set of tag names,
and an interface that knows them. `Rich_editor` takes `~vocab` so a second one can
coexist, but nothing ties the datatype, its constructors and its renderer together
as an object the substrate can see. A module (a sig with a `type ui` member and the
constructors as values) is the obvious candidate — but a *renderer* is host code,
so the bundle is inherently half in the store and half out. Is there a useful thing
to name for the half that is in?

## Should a new primitive widget be able to describe its own rendering?

A vocabulary extension type-checks and evaluates but draws as a named placeholder.
The next step down would be a *primitive drawing* vocabulary (boxes, text, fills,
pointer events) in the store, with today's widgets defined over it — pushing the
host boundary further down without removing it. That is roughly "arbor gets a
retained-mode scene graph", and it trades a small fixed widget vocabulary for a
small fixed *graphics* vocabulary. Whether that is a better place for the line to
sit is a real question, not a rhetorical one.

## Does the fold-into-a-function idiom mean lists need destructuring?

Sharpened by the JSON editor, which needed `updAt` (rebuild element i by applying a
function) as well as `setAt`/`dropAt`, and defined all three *again* because there is no
library layer — both editors have their own copies. Two editors is where the absence of
a place to put shared definitions stops being theoretical.


`Tab.setAt` and `Tab.removeAt` fold into a function of the index and apply it to
`0`, because `fold` is the only list eliminator. It works, it is even elegant, and
it is unreadable to anyone meeting it for the first time. The alternatives are a
`case` on a list (`nil`/`cons` patterns — a second elimination form, or lists as an
ordinary variant over `Mu`, which p19 can now express) or an indexed fold in the
substrate. Note that **lists could now be a library**: `mu w. variant { lnil: Int,
lcons: { hd: a, tl: w } }` — the `List`/`Nil`/`Cons`/`Fold` nodes may be as
retirable as the widget nodes were.

## Is `Str` too primitive to be useful?

`++` and `==` only. No length, no slicing, no `Int` conversion — so a text cell
cannot be validated or parsed inside arbor, and the table editor cannot turn a typed
string into a number. A minimal set (`length`, `sub`, `to_int`, `of_int`) would be
four more prims; a better answer might be that strings are lists of characters and
need a `Char`.

## Answered: what replaces `Bool -> m` for a button?

`{}`. The guess in this entry was right — an empty record *is* unit here, since a
record's fields are labels — and the only thing in the way was the grammar requiring
at least one field. Two productions, no node, no tag, no rule; the bootstrap binds
the name `Unit`. `Ui.button`'s handler is `{} -> m`, and half of `Tab.Action`'s arms
carry `{}`. See `decisions.md` (2026-08-05, "Unit is the empty record").

## Do the tag names belong in the namespace at all?

`Ui_vocab.decode` resolves the nine tag names FORWARD through the namespace and
compares label hashes (`is_tag`), rather than reading a name back off a label — only
the forward direction is a function, since a label may carry several names. That
removes the aliasing hazard but not the coupling: renaming `uslider` still breaks the
renderer, because the name is what the host looks up. It is the same arrangement the
rich-editor protocol has with `view`, and the same question applies to both — should
an interface resolve its vocabulary once and hold the hashes, so a rename is
invisible to it? Cheap either way; worth deciding deliberately.

## Answered: is the widget vocabulary expressible in the language?

**Yes**, and the missing piece was smaller than expected: not higher-kinded
quantification but a type-level *alias*. See `00-scope.md` findings 1–3 and
`decisions.md` (2026-08-04, "The widget vocabulary moves into the store").
