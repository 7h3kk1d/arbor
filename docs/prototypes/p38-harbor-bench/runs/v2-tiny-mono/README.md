# Working here

## Files

- Each **term** (one definition) is a file `name.p38` holding a single expression. Its name is
  its path without `.p38`: `lib/double.p38` is `lib/double`.
- A **data file** `name.csv` is the term `name : Text` whose value is the file's bytes, exactly.
  Do not edit data files.
- Directories are directories. Other files (like this one) are ignored by p38.

## Tests

A term of type `Test` or `[Test]` is a test: `expect a == b` checks two values are equal,
`expect b` that a Bool is true. Put a function's tests beside it (`stats/mean.p38`,
`stats/meanTest.p38`). `p38 test` runs every test and shows what each check got and expected;
`p38 status` lists each term with its status and type, and exits 0 only when every term is
complete and every test passes. `p38 status PATH` shows one term (its value too).

## Names

- **Names look down only.** A term sees the terms in its own directory and below it: from `app/`, `main` means `app/main`,
  and `lib/double` means `app/lib/double`.
- Anything else is an **open name**. `p38` wires it automatically when a directory above holds a
  term at that path: a term in `test/` can say `lib/double` if `lib/double` exists at the top.
- **Do not name a test like what it tests** in the same directory: `test/double.p38` saying
  `double` refers to itself. Name it `test/doubleWorks`.

## The language

```
1   -7   true   "text"            Int (32-bit, wraps), Bool, Text; f 0 -3 passes -3, a - 3 subtracts
a + b   a - b   a * b             arithmetic
a / b   a % b                     division rounds down; % takes b's sign; put spaces around /
a == b   a < b                    no >, <=, !=, &&, ||, not: use b < a, and if … then … else
"a" ++ "b"                        text concatenation
\x. e    \x: Int. e    \(a: Int) (b: Int). e        functions;  f x y  applies
let x = e in b                    let rec f : Int -> Int = \n. … in f
if c then a else b
{x = 1, y = 2}   r.x   {r with x = 3}               records; type {x: Int, y: Int}
[1, 2]   x :: xs                  lists; type [Int]
case xs of { [] -> 0 | x :: rest -> x + 1 }         a list case needs both arms
?                                 a hole: a gap you mean to fill
(e : T)                           say an expression's type; an empty list nothing else
                                  fixes needs it: ([] : [Int])
-- a comment
```

**Declared types** go in their own file, e.g. `core/Maybe.p38`:

```
type Maybe a = Nothing | Just a
```

From `core/`: build with `Maybe.Just 3` and `Maybe.Nothing` (constructors are reached through
the type's name and take their fields one at a time: `Tree.Node l x r`). From elsewhere use the
path: `core/Maybe.Just 3`. Match with the constructors' bare names:

```
\m: Maybe Int. case m of { Nothing -> 0 | Just x -> x }
\n: Node msg. case n of { Txt s -> s | _ -> "" }     _ takes every constructor no arm names
```

**Operators**: `+ - * / %` and `== <` on `Int`, `++` on text, `::` on lists, and `&& || > >= <= !=`
(on `Int`; `>. >=. <=.` on floats). There is no prefix `!`: write `b == false`.

**Mutual recursion** within one term: `let rec f = … and g = … in body`. Two terms cannot
refer to each other (that is a cycle): put such functions in one term.

**Floats**: `Float`, written `1.5`, `2.5e3`, `-0.25`, with their own operators `+.` `-.` `*.`
`/.` `<.` (`+` and `<` are for `Int`), and `==`. Built-ins: `#toFloat n`, `#truncate x`, `#floor x`,
`#round x` (half to even; each gives an `Int`), `#sqrt x`, `#showFloat x`, `#parseFloat t` (a record
`{ok: Bool, value: Float}`), and `#exp x`, `#log x` (natural; `#log 0.0` is -inf, of a negative
nan), `#pow x y`, `#absF x`, `#isNaN x`, `#showFixed d x` (`d` digits after the point:
`#showFixed 2 34.6542` is `"34.65"`). They compute the same bits on every platform. `Int` is
32 bits and wraps: count and sum large things in `Float`.

**Splitting text**: `#split sep t` cuts `t` at every `sep` (`#split "," "a,,b"` is
`["a", "", "b"]`); `#lines t` gives `t`'s lines without their `\n` or `\r\n` (and no empty last
line after a final newline). Both are one step whatever the length of `t`, so use them on data
rather than walking it byte by byte.

**Text escapes**: `\n \t \r \b \f \0 \" \\` and `\xHH` (any byte, two hex digits).

**Bytes**: `#code i t` is the byte at position `i` of `t` (0 to 255), `#fromCode n` the one-byte text.
`#length`, `#slice start len t`, `#showInt`, `#compareText` work on bytes too.

A **type alias** names a type without making a new one: `core/Dict.p38` holding
`type alias Dict v = [{key: Int, value: v}]` lets you write `\d: core/Dict Int.`; a `Dict Int`
*is* that list type. An alias cannot refer to itself (declare a type for that).

A parameter you `case` on, or take a field from, needs its type written (`\m: Maybe Int.`);
everything else is usually inferred. Generic functions: `/\a. \x: a. x`, applied as `f @Int`
(usually inferred).

**Reserved words** (not usable as names): `let rec in if then else case of struct sig type open
as forall true false expect with`.

**Text:** `#length s`, `#slice start len s`, `#showInt n`, `#compareText a b` (-1, 0 or 1),
`#show v` (any value as text: compare views with it, `expect #show (ui/button "Go" 1) == "…"`).

**Equality** `==` works on any value without functions in it, but not at a type variable:
generic code takes a comparison function as an argument. It does not work on the host's `Node`
(an `Attr` can hold a function): compare `#show view` instead, or match on it.

**A dependency's terms:** `p38 status deps/NAME` lists what a sealed dependency offers, with
full paths.

**Tests:** `expect a == b` or `expect cond` is a check. Any term of type `Test` or `[Test]`
(a list of checks) is a test, wherever it lives (`test/` is a convention):

```
[expect core/maybe/withDefault 0 (core/Maybe.Just 3) == 3,
 expect core/maybe/withDefault 0 core/Maybe.Nothing == 0]
```

## Modules: hiding a representation

A **module** is a record that may also hold types. **Sealing** it with a sig (`:>`) hides what
its types are: users see the names, never the representation. A term holding a sealed module
can change its representation without breaking any user, and nobody can build a bad value
(an unsorted map, an unbalanced tree) by hand.

```
struct { type set = [Int], empty = ([] : [Int]), insert = \x: Int. \s: set. …, toList = \s: set. s }
  :> sig { type set, empty: set, insert: Int -> set -> set, toList: set -> [Int] }
```

In `core/IntSet.p38`, users write `core/IntSet.insert 3 core/IntSet.empty` and annotate with
`\s: core/IntSet.set.`. Treating a `set` as a list (`(core/IntSet.empty : [Int])`) is marked.
Inside the struct, its own types are written bare (`set`); a sig's members are separated by
commas, `type NAME` for a hidden type, `type NAME = T` for a visible one.

**Types with parameters**: `type map v` in a sig, `type map v = [{key: Int, value: v}]` in the
struct, used as `map v`, `core/IntMap.map Text`. Values that work for every `v` say so:
`empty: forall v. map v` in the sig, `empty = /\v. ([] : [{key: Int, value: v}])` in the struct.
A struct's `type` members are aliases; a recursive type it uses (a tree) is declared in its own
file (`core/map/Tree.p38`: `type Tree k v = Leaf | Node …`) and named inside the struct
(`type map v = map/Tree K.t v`). Users still cannot reach a sealed map's tree.

**Functors** are functions from a module to a module: annotate the parameter with a sig, and
its types are paths through it (`O.t`):

```
type alias Ord = sig { type t, compare: t -> t -> Int }        -- core/Ord.p38

\K: Ord.                                                         -- core/MakeMap.p38
  struct { type map v = [{key: K.t, value: v}], … }
  :> sig { type map v, empty: forall v. map v, insert: forall v. K.t -> v -> map v -> map v, … }

struct { type t = Int, compare = \a: Int. \b: Int. … } :> sig { type t = Int, compare: t -> t -> Int }
                                                                -- core/IntOrd.p38
MakeMap IntOrd                                                  -- core/IntMap.p38
```

- **Functions over any module with a sig** take the module first: with
  `type alias Map = sig { type key, type map v, … }`, a helper is
  `\M: Map. /\v. \m: M.map v. M.fold (\n: Int. \k: M.key. \x: v. n + 1) 0 m`, used as
  `core/map/size core/IntMap m`. It works for every map module and never sees a representation, so
  keep a module's own terms few (what needs the representation) and write the rest this way.
  A module matches a sig when it has every member the sig names (`type key = K.t` in the
  module stands for the sig's `type key`).
- **Keep an argument's type visible.** Seal `IntOrd` with `type t = Int` (or do not seal it).
  Sealed with `:> Ord`, its `t` is hidden, and `IntMap` would then take only `IntOrd.t` keys,
  never an `Int`.
- **Name what a functor makes.** `core/IntMap.map` is a type because `IntMap` is a term. Two terms
  with the same text are the same term, so `MakeMap IntOrd` written twice gives one map type.
  `(MakeMap IntOrd).insert` in place is marked; write `open MakeMap IntOrd as M in …` instead
  (`let M = …` names its values but not its types). Inside a functor:
  `\K: Ord. open MakeMap K as M in struct { type set = M.map {}, … } :> sig { … }`.
- **`==` does not work on a hidden type.** Export your own (`equal: map Int -> map Int -> Bool`,
  or `toList` and compare those).
- `p38 status core/IntMap` shows a module's sig; a functor shows as
  `(%param: sig { … }) -> sig { … %param.t … }`.


## Version control: git, one repository

This directory is a clone of the one repository that holds every package, each a directory at its
root (csv/, table/, stats/, …; analyses is data/, answers/ and the datasets' helper directories).
p38 checks the files in it (`p38 status`, `p38 test`). There are no versions or dependencies to
manage: a term uses another package's term by its path (`csv/parse`, `stats/mean`), and everyone
builds on main.

```
git status / git diff / git log --oneline      what changed
git add -A then git commit -m 'WHY'          record your work
git fetch origin then git rebase origin/main  bring your branch up to date
git push origin HEAD                         publish your branch (a contributor)
git fetch origin then git merge origin/BRANCH -m 'WHY'   merge a contributor's branch (steward)
git push origin main                         publish main (steward); if refused:
                                              git pull --rebase origin main, check, push again
p38 rm PATH                                  remove a term or directory (its file; then git add -A)
```

A merge or rebase conflict leaves conflict markers in the file: edit the file to the text you want,
then `git add` it and commit (or `git rebase --continue`). `p38 status` shows terms that no longer
parse or type. Main must always pass `p38 status`.
