# p34 — apps

**Question.** What does the substrate hold about an app? An app is a value in the
substrate; *running* it is the host's job (user, 2026-11-25: "it's the app but not it running
the app"). Where is the line, and what does each side need from the other?

p34 is p33 with an explicit-stack VM, a host that runs apps, and a play view. Third of p32–p36
(Notion: "Arbor: swarm stress-test plan").

## The line between substrate and host

**In the substrate (content-addressed):**
- the app: a closed term whose type is a record
  `{ init: model, update: msg -> model -> model, view: model -> Node msg, subs: model -> [Sub msg] }`
  (`subs` optional), and its levels down to its value, a record of closures;
- the host's types, `Node`, `Attr`, `Shape`, `Sub`: ordinary declarations, published as the
  registry's `host` package;
- anything computed from the app: a scripted run is a term (fold `update` over a list of
  messages), so its result is a value, and a check on it is a test;
- models and messages are values, so they hash (`Host.value_hash`).

**In the host (not content-addressed):** a *session*: which app (by typed hash), the current
model, the messages so far, timers. The play view keeps sessions outside both the substrate and
the UI's model, steps them through the VM, and asks the UI to redraw.

## What was built

- **The VM's control stack is data.** Blocks and calls push `KBlock` / `KCall` continuations,
  so a million-deep non-tail recursion runs (natively and in the browser), and a call in tail
  position replaces the frame (a four-million-step loop in about 7 MB).
- **`Host`**:
  - the four declarations, built once in a scratch store to get their hashes;
  - `app_type` (an app is recognised by the hash of its view's `Node`);
  - `load`, `step`, `view_value`, `subs` (on the VM, via `Pipeline.apply`);
  - `node` (a view value read into a small OCaml tree) and `render_text`;
  - `run` (a scripted run: every model on the way);
  - `same_model` (does a model of the old app type-check as the new one's: compare model
    types).
- **Command line:** `p34 run DIR APP [SCRIPT] [--views]` prints each model on the way and the
  view as text. This is what an agent reads.
- **The play view** (a tab in the app's column):
  - lists the apps of the tree at the scope's cursor, so any app can be run at any commit;
  - renders the view (elements to DOM, `Canvas` to SVG);
  - a click or an input sends its message value; keys go to the app while its stage has focus
    (and do not move the commit cursor); `Every n msg` subscriptions tick on one timer;
  - a panel with the model and its hash, the messages, ⟲ rewind (rerun all but the last from
    `init`), reset, and pause.
  - When the app's code changes under a running session, the session keeps its model if the
    model's type is unchanged, and restarts otherwise, saying which.
- **Demo:**
  - the registry's `host` package, grafted into the app at `deps/host`;
  - `play/counter` (buttons);
  - `play/seeds`, an original seed catcher: a canvas, arrow keys, ticks, a seeded generator
    from kit;
  - each app tested by a scripted run written in the language (`play/*/test`).
- **Two checker fixes found by the apps:**
  - a polymorphic record is instantiated before projecting from it;
  - two list types join elementwise.

## Findings

1. **An app is recognised by the hash of a type, not by a name or a registration.** Any tree
   holding declarations identical to the host's gets apps the host can run: the test
   `an app is recognised by type` renames `Node` to `Html` and it still runs. The host and the
   apps share a type by sharing its *structure*, which is what p33's identity-by-hash buys.
2. **A scripted run needs nothing from the substrate.** It is a fold over messages, written in
   the language. Its result is cached per typed hash like any test, so it reruns only when the
   app (or the script) changes. The same is true of p33's property tests: the test level is
   general enough that the host needs no test runner of its own.
3. **Hot reload is a type question the substrate can answer.** A session may keep its model
   across an edit exactly when the new app's model type is the old one's (`Host.same_model`, a
   comparison of type hashes). Keeping or restarting is host policy; whether keeping is sound is
   a substrate fact.
4. **Passing tests are not "complete", again.** The demo apps first named `host/Node` where the
   package was grafted at `deps/host`; the names stayed open, the views were holes, and the
   scripted tests (which only exercise `update`) passed. Asserting that the apps are *complete*
   found it, and then found the two checker gaps above (an app generalized over a message type
   nothing fixes was `forall a. {…}`, and projecting `app.update` from it was marked).
5. **Generalization reaches records.** An app whose view sends no messages has a message type
   nothing fixes, so the whole app is generalized. Instantiating on projection makes that
   harmless; the host strips the `forall` when recognising an app.
6. **The browser stack matters.** p31's VM recursed on the OCaml stack, so deep recursion in an
   app's view would overflow in js_of_ocaml long before native. With continuations as data the
   two hosts behave alike (finding 6 of p33 was the same point for arithmetic).

## Limits

- No commands or effects: an app cannot fetch, store or read the clock except through `Every`
  ticks. Determinism is complete, and so is isolation.
- The host's `Node` is small: elements with class, style, value, title, click and input; a canvas
  of rectangles, circles and labels. No keyboard focus management, no animation frames.
- Sessions are not persisted, and a session's history is in memory only (models hash, but are
  not stored).
- A message's *source* is not recorded: a click on two buttons that send the same message
  cannot be told apart in the history.
- `shot` (a PNG of an app's view for agents) is not built; `p34 run --views` gives text.
- Browser: driven in headless Chrome over CDP. Covered: the play tab lists both apps; counter
  clicks (model 2 after + + + −); in the seed catcher, keys move the basket, ticks drop seeds,
  and a miss is counted. Not driven: rewind and reset, editing an app under a running session
  (`same_model` is covered by a native test), input elements.

## Build

From `prototypes/p34-apps`: `eval $(opam env --switch=. --set-switch) && dune build && dune
runtest` (101 alcotest/qcheck cases: p33's 96, one count updated, plus 5 in `test/apps.re`);
`scripts/build-web.sh`, then serve `public/`. CLI: `bin/p34.exe status|test|run|rename DIR …`
over `*.p34` files.
