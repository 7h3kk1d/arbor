# p33 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Entries are **agreed** (the user chose or accepted
it) or **made alone** (decided while building, open to reversal), as in p32.

---

### 2026-11-25 — Declared, recursive, ML-style variants with holes — agreed

**Decision.** p33 adds declared types: `type Tree a = Leaf | Node (Tree a) a (Tree a)`, with
constructors whose fields may be holes.

**Why.** User (2026-11-25): "ML style recursive variants similar to Hazel with holes"; records
stay structural without rows.

---

### 2026-11-25 — A declaration's identity is its hash — agreed

**Decision.** Identical declarations (up to the binder's name, parameter names and constructor
order) are one object and so one type. No mints.

**Why.** Recommended in the p32–p36 proposal ("hash it and record the consequences"); the user
accepted the proposal. Findings 1 and 2 are the consequences.

---

### 2026-11-25 — A declaration is a whole entry; its own name is a recursive binder — made alone

**Decision.** A `type` declaration is the whole text of an entry. The name written in it is
bound inside the declaration (recursion), like `let rec`; other terms reach the type by the
entry's path.

**Why.** Entries are how everything else is named, shared and wired. Making the written name a
binder keeps the entry's path out of the hash (finding 1) and avoids the self-reference p32 found
(finding 5 there): a declaration that said its own *path* would resolve to itself and fail as a
cycle.

**Alternatives.** Declarations inside modules (`struct { type t = … }`, made recursive), or
`type … in e` local declarations. Neither needed for the planned workload.

---

### 2026-11-25 — Constructors through the type's name, curried; patterns bare or qualified — made alone

**Decision.** `Tree.Node l x r` builds (a projection from the declaration's ref, a curried
function); `Node l x r ->` or `Tree.Node l x r ->` matches, resolved by the scrutinee's type.
Constructors are capitalized.

**Why.** A bare constructor in an expression would be a free name (looked up, wired), and every
module name is capitalized too, so it cannot be told apart at link time. In a pattern the
scrutinee's type decides, so the qualifier can be dropped. Curried fields need no tuples (the
language has none).

**Cost.** Construction is verbose (`core/Tree.Node core/Tree.Leaf 1 core/Tree.Leaf` from outside
the directory). Revisit with bidirectional resolution against an expected type.

---

### 2026-11-25 — Constructors and patterns desugar to the variant machinery — made alone

**Decision.** A constructor builds `` `Node {_0, _1, _2} ``; a pattern binds its fields by
projecting `_0`, `_1`, …; a declared type unfolds (one level) to the variant of its constructors.

**Why.** p31's variants already have case typing, exhaustiveness (`MMissing`), joins, holes and a
VM case. Reusing them kept the change to linking, unfolding and two compile rules.

---

### 2026-11-25 — Declared types: one hash agrees with one hash; against structure, unfold — made alone

**Decision.** In `sub`, two `Data` types agree iff same head and consistent arguments; a `Data`
against anything else unfolds one level. Unification equates arguments of the same declaration
and records nothing for a declaration against a structure.

**Why.** Comparing two different declarations structurally would need a coinductive check (both
unfold forever). Since identical declarations already share a hash, "same hash" loses nothing
real. Against a finite structure, unfolding terminates.

---

### 2026-11-25 — Type names are free names — made alone

**Decision.** A type name that is not a type variable, a type member in scope, a declaration's
own name or parameter, or built in (`Int`, `Bool`, `Text`, `Test`) is a free name: resolved
down, wired, open if nothing declares it.

**Why.** Declared types live in the namespace. **Consequence:** a misspelt type name is now
*open* (with "did you mean") rather than marked "unknown type"; one p31 test changed.

---

### 2026-11-25 — `Int` wraps at 32 bits everywhere; `/` floors, `%` takes the divisor's sign — made alone

**Decision.** `+ - * /` wrap to signed 32 bits natively (`Int32.of_int`), matching js_of_ocaml.
Division rounds toward negative infinity; `x % y` has `y`'s sign; by zero is indeterminate.

**Why.** The plan said "32-bit Int"; the proposal's reason was that native and browser
must compute the same value for one code hash (finding 6). Flooring division makes `%` usable for
wrapping indices (`(i - 1) % n`), which games need.

**Note.** `/` divides only where it does not join two name parts: `a/b` is the qualified name,
`a / b` divides, `x/2` divides (a digit cannot start a name).

---

### 2026-11-25 — Text built-ins as `#name`, on bytes — made alone

**Decision.** `#length`, `#slice start len s`, `#showInt`, `#compareText`, written with `#` so
they are not names (nothing can wire or shadow them), each with a fixed type and arity. Text is
bytes.

**Why.** Prims were binary operators only; text needs unary and ternary functions. A sigil keeps
them out of the namespace (as operators are). Bytes are the same natively and in the browser.

---

### 2026-11-25 — Lists stay built-in; `Test` stays a base type; spans wait — made alone

**Decision.** Not done in p33, though the plan listed them: moving lists into a library,
redeclaring `Test` with groups, and source spans on marks.

**Why.** Lists are woven through the parser, checker, VM and p32's `[Test]`; moving them would
touch everything for no new capability. Spans are an editor/agent concern: they move to p35,
where agents read marks.

---

### 2026-11-25 — Property tests are library code — made alone

**Decision.** No substrate support for property tests; the demo's kit shows a seeded generator
and properties as ordinary `[Test]` terms.

**Why.** Finding 7: a generator plus a map is a property test, and caching by typed hash already
gives it the right rerun behaviour.
