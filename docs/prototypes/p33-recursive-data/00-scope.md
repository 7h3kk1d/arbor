# p33 — recursive data

**Question.** Can recursive data be content-addressed? A declared type has to refer to
itself, and its hash cannot contain itself. What is a declared type's identity, and what
happens to it in a merge?

p33 is p32 with declared, recursive, ML-style variants (with holes, as in Hazel), plus the
smaller language pieces the planned game engine and UI framework need: record update, 32-bit
`Int` with division, and text built-ins. Second of p32–p36 (Notion: "Arbor: swarm stress-test
plan").

## The language

```
type Tree a = Leaf | Node (Tree a) a (Tree a)          -- a whole entry, e.g. core/Tree

Tree.Node Tree.Leaf 5 Tree.Leaf                       -- constructors: curried, through the type's name
case t of { Leaf -> 0 | Node l x r -> size l + 1 }    -- patterns: bare (or Tree.Node), by the scrutinee's type
\t: Tree Int. …        forall a. Tree a -> [a]        -- a type applied to arguments

{ p with y = 7 }                                      -- record update
7 / 2   (0 - 7) % 3                                   -- division rounds down; % takes the divisor's sign
#length s   #slice start len s   #showInt n   #compareText a b
```

- **A declaration is an entry.** Its text names the type (`type Tree a = …`), but that name
  is a *recursive binder*, like `let rec f`: inside the declaration it means the type being
  declared; outside, the type is reached by the entry's path (`core/Tree`), looked up and wired
  like any name.
- **Linked form:** `Decl(n, ctors)` — the parameter count, and the constructors sorted by name,
  each with its field types. Parameters are `Var(n-1)…Var(0)`; the type itself is
  `Data(HRec, …)`. So the binder's name, the parameters' names and the constructors' order are
  not in the hash.
- **Types:** `Ty.Data(head, args)`, with head `HRef(h)` for the declaration at hash `h` (a
  hash path, as p31's abstract types are), `HFree(x)` while unwired. A declaration's own type is
  `Ty.Kind(n)`; it evaluates to `‹a type›`.
- **Constructors** are `Tree.Node`: a projection from the declaration's ref, typed
  `forall a. Tree a -> a -> Tree a -> Tree a` and compiled to a function building the tag
  `` `Node {_0, _1, _2} ``. **Patterns** `Node l x r -> b` desugar to the tag arm
  `` `Node p -> let l = p._0 in … ``, so p31's variant machinery (exhaustiveness, joins,
  holes, the VM's case) carries over unchanged.
- **Unfolding:** where a declared type's structure matters (a `case` on it, a tag built against
  it, comparing it with a structural type) it unfolds one level, to the variant of its
  constructors with the arguments substituted and the type itself left folded. Two declared
  types agree only when they have one hash and consistent arguments.
- **Type names are names.** `Tree` in `\t: Tree Int` is a free name like any other: looked up
  down from the term's directory, wired from above, open when nothing declares it (it used to
  be marked "unknown type").

## Also

- `Int` wraps at 32 bits natively (`Int32` truncation) as it does under js_of_ocaml, so a code
  hash computes one value everywhere. `/` (where it does not join two name parts) and `%`; by
  zero is indeterminate.
- Built-ins `#name`: not names, so nothing can wire or shadow them; a fixed type and arity;
  partially applied, a function. Text is bytes.
- Property tests are library code: the demo's kit has a seeded generator (`random/ints`, a
  linear congruential generator over wrapping `Int`) and two properties of a search tree, each
  a `list/map` of `expect` over generated cases (40 and 25 checks).

## Findings

1. **Recursion through a binder makes declarations converge.** `type Tree a = Leaf | Node …`
   and `type B x = Node (B x) x (B x) | Leaf` are one object, so one type: a `Bush Int` is a
   `Tree Int` (`test/data.re`). The p31 question "minted (generative) types?" gets the hash-path
   answer here too: a declaration's identity is its structure.
2. **Declared types are nominal between themselves and structural against literals.** Two
   declarations agree only if they are one hash, but a tag literal (`` `Leaf {} ``) fits a
   declared type, because against a structure the declaration unfolds. Identity by hash, with
   no tag namespace of its own.
3. **Adding a constructor is not a conflict; it is marks.** One side adds `Tri` to `Shape`,
   the other adds `perimeter` casing on the old constructors: the merge has no conflicts (two
   different entries), and both `area` and the new `perimeter` are marked "case misses `Tri".
   The breakage is visible, located and typed, and the tree still runs.
4. **Two sides adding constructors conflict on the declaration, and its uses go gradual.** The
   declaration entry becomes a conflict hole; a type naming it can no longer be unfolded, so
   `case`s on it type-check as unknown and carry no marks. That is p31 finding 2 again (a
   conflict hides from its users' types), now for a type rather than a value.
5. **A test covers the types it uses.** `tested_by` reaches declarations through the type
   heads in refs, so `core/Tree` is "tested by test/treeWorks" with no extra machinery.
6. **Determinism across hosts needed one decision, and a test proves it.** With `Int`
   wrapping at 32 bits on both, the demo's `randomIsFixed` (the generator's output, pinned)
   passes natively and in the browser; its seed multiplication overflows on the first step.
7. **Property testing needs nothing from the substrate.** A generator and a map make a
   `[Test]`; results are cached per typed hash like any test, so a property reruns only when the
   code it exercises or its generator changes.

## Limits

- **Bare constructors in expressions** are not supported (`Tree.Node …` is required): a bare
  capitalized name is a free name (modules are capitalized too). Patterns can be bare because
  the scrutinee's type decides.
- **No inference from patterns.** `\t. case t of { Leaf -> … }` still needs `t` annotated:
  constructors are resolved by the scrutinee's type, so they cannot tell inference which
  declaration it is (p31's "variants are not inferred from case").
- **Mutually recursive declarations** are not supported (one entry declares one type).
- **Lists stay built-in** (not moved into a library), and `Test` stays a base type (no
  groups).
- **Marks still have no source spans.**
- Arity is checked in declarations only; a declared type applied to the wrong number of
  arguments in an ordinary annotation unfolds to unknown, silently.
- Text built-ins work on bytes; no code points.
- Browser: driven in headless Chrome over CDP: the tests view shows kit's property tests
  (40/40, 25/25) and `randomIsFixed` passes there. Declarations in the editor were checked only
  natively.

## Build

From `prototypes/p33-recursive-data`: `eval $(opam env --switch=. --set-switch) && dune build
&& dune runtest` (96 alcotest/qcheck cases: p32's 91, one updated because an unknown type name is
now open, plus 5 in `test/data.re`); `scripts/build-web.sh`, then serve `public/`. CLI:
`bin/p33.exe status|test|rename DIR` over `*.p33` files.
