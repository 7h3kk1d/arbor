# Working in an arbor checkout (p38)

This directory is a **checkout**: a view of your own copy of a codebase. You edit files; the
`p38` command reads them, stores them and reports on them. Nobody else can overwrite your work,
and you cannot overwrite theirs.

## Files

- Each **term** (one definition) is a file `name.p38` holding a single expression. Its name is
  its path without `.p38`: `lib/double.p38` is `lib/double`.
- Directories are directories. A file `~wires` in a directory says how its children's open names
  are wired; `p38` writes it for you. `*.sealed` files are dependencies kept by hash: do not edit
  them.
- A `name.conflict` file is a term a merge could not decide (see "Merges and conflicts").
- A **data file** `name.csv` is the term `name : Text` whose value is the file's bytes, exactly
  (`data/titanic.csv` is `data/titanic`). Use it like any term; do not edit data files.
- Other files (like this one) are ignored.
- Create and edit files with your file tools (they make directories as needed). The shell runs
  only `p38`, one command per call: no `&&`, `;`, pipes, loops, `cd`, heredocs or redirects
  (they are refused, and the turn is lost).
- **Quote free text** (a description, evidence, a comment) in single quotes:
  `p38 board done C4 'merged (clean); v3'`. Unquoted `;` or `(` is refused as shell syntax.
  Or write the text to a file and pass `-F FILE`.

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

## Apps

An app is a term whose value is a record

```
{ init = …, update = \m: Msg. \model: … . …, view = \model: … . …, subs = \model: … . [] }
```

where `view` returns the host's `Node` (from a dependency at `deps/host`: `p38 graft deps/host
REGISTRY` adds it). Messages are usually a declared type (`type Msg = Inc | Dec`).

```
deps/host/Node.El "div" [deps/host/Attr.Class "box"] [ deps/host/Node.Txt "hi" ]
deps/host/Node.El "button" [deps/host/Attr.OnClick Msg.Inc] [deps/host/Node.Txt "+"]
deps/host/Node.Canvas 200 100 [deps/host/Shape.Rect x y w h "#7fd3a7", deps/host/Shape.Circle cx cy r "#f6d76b"]
subs = \model: … . [deps/host/Sub.Every 60 Msg.Tick, deps/host/Sub.Keys Msg.Key]   -- Key takes the key's name
```

`update` returns the new model; there are no effects. A *scripted run* (fold `update` over a
list of messages) makes a good test:

```
let rec run = \ms: [Msg]. \n: Int. case ms of { [] -> n | m :: rest -> run rest (app.update m n) } in
[ expect run [Msg.Inc, Msg.Inc] app.init == 2 ]
```

`p38 run play/app play/script` prints each model on the way and the view as text.

**Use your app as a person does.** A scripted run checks the model; a person sees only the
view. `p38 use APP GESTURE…` shows it the way they see it, and lets you act on it:

```
p38 use csvedit/app show 'type 1 name,age' 'click Add row' 'click age' 'expect [name]  [age ▲]'
```

- `show` prints the view: text, `[buttons]`, and `⟨n title: value⟩` for each box you can type in;
- `click LABEL` presses the button with that text (`LABEL#2`: the second one);
- `type N TEXT` / `type TITLE TEXT` types into the n-th box, or the one whose title matches;
  a title with spaces goes in double quotes: `'type "selected value" 42'`;
- `key K` presses a key by its name (`key ArrowLeft`, `key Enter`, `key " "` for space), `tick`
  (or `tick 5`: the app's timers fire that many times), `model`;
- two buttons with one label: `click Delete#2` presses the second;
- `expect TEXT` / `expect-no TEXT` check what the view shows.

**Then use it in the browser: `p38 use --browser APP GESTURE…`.** Without it, `p38 use` sends
each gesture's message straight to your app. With it, the same gestures go through the play page
a person uses, in a headless browser: a click is a mouse press on the button where it is drawn
(it must be visible, not covered, and reach the app), and typing goes into the box key by key (the
box must take the cursor and hold the text afterwards). Timers are paused, as in `p38 use`: only
`tick N` moves them, so a check gives the same result every run. Add `--live` to let them run on
their own, as they do for a person: use it to explore a game, but write checks that pass without
it (a live check that expects an exact board or score fails at random). `show` also saves a
screenshot in `.p38-shots/` (read it: it is what a person sees).
Things only the browser shows: a box whose value the app sets back to `""` on every key (the
person cannot type into it), an undo that steps back one key at a time, a button that moves
while a game ticks. `p38 use` passing is not enough; `p38 use --browser` passing is what a
person gets.

If a person cannot do it with `p38 use --browser`, they cannot do it. So:

- **every box has a title** saying what to type (`deps/host/Attr.Title "filter text"`);
- **every action is a button** whose label says what it does ("Add row", "Delete selected",
  not "+" or "ok");
- **what changed shows**: the sorted column is marked (▲/▼), the selection is named
  ("selected: /tags/0"), errors appear beside the box that caused them;
- **no two controls share a label** unless the label says what differs;
- **text shows as text**: a JSON string in a tree is `"a"`, not `""a""`.

**Usage checks.** A term under a `qa/` directory whose value is `{app = "PATH/app", steps =
[…gestures…]}` is a usage check, and `p38 qa` runs them all:

```
{app = "csvedit/app", steps = ["type 1 a,b\n2,1\n1,2", "click b", "expect [b ▼]", "expect [2]  [1]"]}
```

Every feature you add to an app needs a usage check that shows it working. `p38 qa --browser`
runs them in the browser (slower: about 3s a check); run it before you propose a change to an
app, and when you test as a QA agent.

**Bugs.** When you find something wrong that your task does not cover, file it:
`p38 board bug PACKAGE 'short title' 'steps (p38 use …), what you expected, what you got'`. It
becomes a task on the board for someone to fix.

**Reports from people.** A person playing an app in the play page can press "report a problem".
That files a bug whose text is their note and every gesture they made since the app started,
with the usage check to add (the replay, plus an `expect` you write for what they expected). Run
the replay with `p38 use --browser` first: see what they saw, then fix it. Their note is the
requirement; if it is unclear, say so on the board rather than guessing.

**One app inside another.** `deps/host/mapNode f view` turns a `Node a` into a `Node b` by passing
its messages through `f` (`mapSub` does the same for subscriptions). A launcher shows a game's
view in its own with `mapNode Msg.Game (game.view model.game)`, where `Msg.Game` wraps the game's
messages, and its `update` passes those to `game.update`. **If you build a game, export its
`app`**: that is what other packages embed.

## Commands

Run every command as `p38 …` from this directory. **Each command first takes in your edited
files**: every edit becomes part of your current change. You never "add" or "commit".

```
p38 status            your terms' status, then tests. Exit 0: everything complete (dependencies
                      too), every test passes. --deps lists dependencies' terms as well
p38 status PATH       one term; a directory: its terms with their types
p38 test              your tests, every check, what it got and what it expected (--deps: theirs too)
p38 diff              what your current change did
p38 rm PATH           remove a term or directory (your file tools cannot delete)
p38 rewrite FIELD TEMPLATE [PATH…]   change a record field everywhere at once: FIELD = e becomes
                      FIELD = TEMPLATE, with _ standing for e (p38 rewrite cost '{base = _, perSeason = 0}' orchard).
                      It says which terms it fixed and what it broke
p38 rewrite type OLD NEW [PATH…]   change a type wherever it is written (record fields in any
                      order): p38 rewrite type '{rows: [[Text]], sel: Int}' app/Model. Give a
                      record type a name (a type alias) and annotate with the name: then adding
                      a field changes one file
p38 rewrite add-field TYPE FIELD VALUE [PATH…]   after adding a field to a record type, add it to
                      every record that has exactly the type's other fields:
                      p38 rewrite add-field csv/Table name '""' (TYPE is a record alias's path,
                      or a record type written out). Says what it fixed and broke
p38 rename FROM TO    rename a term or directory: every use is rewritten (in types too), and a
                      declared type's own name follows. It says what changed at each level: a
                      rename changes text, never what a term computes, so no test reruns
p38 describe MESSAGE  say what the current change is for
p38 new               close the change; your next edit starts another
p38 log               the changes so far
p38 run APP SCRIPT    run an app on a list of messages
p38 use APP GESTURE…  use an app as a person does (see "Apps"); --browser: in the play page
p38 qa [PATH…]        run the usage checks (terms under qa/); --browser: in the play page
p38 board bug PKG TITLE TEXT   file a bug against a package
```

A term's status is one of:

- *complete:* it, and everything it uses, is fine.
- *partial:* it has a hole or a type the checker could not work out; the status says which.
- *relies:* it uses something that is not complete.
- *marked:* it has a type error. It still runs; the mark says where.
- *indeterminate:* its value reached a hole or a mark.
- *open:* it uses a name nothing provides. "did you mean" helps.
- *failed:* it does not parse, or ran out of steps.

Errors do not stop anything: fix them, and `p38 status` again.

## Working with others

**Dependencies** are other agents' checkouts, grafted at a release:

```
p38 graft                          list the checkouts beside yours and their releases
p38 graft deps/core PATH@v2        graft core's release v2 at deps/core (again, to move to another release)
p38 status deps/core               a dependency: its version (and whether a newer one is out),
                                   which of your terms use it, and its terms, types and constructors
p38 release                        tag your head as the next version (v1, v2, …); a release never moves.
                                   Give no version: if a task names one, the next free one is what it meant.
                                   An already released head is not tagged again; status and log show
                                   which release the head is
```

Use a dependency's terms by path, `deps/core/core/maybe/orElse`. When a new release renames or
removes something you use, your term shows the old name as *open*; `p38 status deps/core` shows
what is there now.

Before changing something others use, ask who: `p38 dependents core/dict` lists the checkouts
that graft yours, at which release, and which of their terms use `core/dict`. `p38 release` lists
them too.

**The board.** `p38 board` lists tasks; `p38 board show ID`, `claim ID`, `comment ID 'TEXT'`,
`done ID 'EVIDENCE'`. If nothing needed doing, `p38 board done ID --no-change 'WHY'`. If you work
in a clone of a package you do not maintain, finish with `p38 board propose ID`: the maintainer
gets a task to merge your clone (`M-ID`); close both when merged.

**Merges and conflicts.**

```
p38 merge PATH 'WHY'   merge another checkout's head into yours (a maintainer merging a proposal)
p38 rebase PATH        move your work onto another checkout's head (a contributor catching up)
```

- Give a merge its reason: with a message it is always a merge commit carrying it.
- Both first print what each side did since they parted. **Read it**: a change meant for every
  term of a kind ("every widget …") does not reach a term the other side added meanwhile, and
  the merge says which terms those are. A clean merge is not the same as the change being done.

- Both say `conflict: NAME` for each term the two sides changed differently, and exit 1.
- A conflicted term becomes `NAME.conflict`: **yours** (this checkout's side), then **theirs**
  (the other checkout's), then what it was before.
  - To **resolve** it, write `NAME.p38` with the text you want (one side, or both combined).
    The `.conflict` file then goes away.
  - To **keep one side as it is**: `p38 resolve --ours NAME` or `p38 resolve --theirs NAME`
    (no NAME: every conflict).
  - To **drop** the term, run `p38 rm NAME`.
- **Changes to different parts of one term merge on their own**, as a line merge would: both
  sides adding items to a list, both changing different fields or checks. Two sides changing
  the same part differently, or moving or removing a list item, is a conflict.
- A merge also says what it **broke**: terms that no longer type or resolve, and tests that no
  longer pass (it exits 1, and commits anyway: fix them).
- `p38 status` lists **open proposals** to your package that are not merged yet, with the terms
  each adds. A change meant for every term of a kind should cover those too.
- Until then the term's status is *failed* ("conflict"). What uses it is *relies* or
  *indeterminate*, so `p38 status` exits 1 until every conflict is resolved.
- A term only one side changed, added or removed merges on its own.
- **A rename on one side and an edit on the other** is a conflict at the old name: one side
  "removed it", and the `.conflict` file names the term with the old text (the new name). Keep
  the edit by writing it into the new name's file, then `p38 rm` the old name.
- If two sides grafted releases of a dependency where neither comes after the other, the
  dependency is a conflict too (a `.sealed` file). Graft the release you want again.
