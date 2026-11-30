"""Phase 13 (p37): real use — the browser, and a person.

Seeded from phase 12. Phase 12's QA agents used the apps through `p37 use`,
which sends each gesture's message straight to the app; the play page a
person uses was never exercised. The user then played the apps and could not
leave a running game, nor type into a text box (both the player's, fixed).
On phase 12's final jsonedit, `p37 qa` passes 18 of 18 usage checks and
`p37 qa --browser` fails 4, both causes real.

New: `p37 use --browser` / `p37 qa --browser` (the same gestures through the
play page in headless Chrome, with real mouse and key events; timers paused
unless --live), and a person playing the apps during the run, whose "report a
problem" files a bug carrying their note and a replay (`p37 board report`).

  B1-*   QA agents re-test each app in the browser and file what fails there
  PLAY   a person plays and reports (role "person": no agent takes it; the
         run waits while it is open)
  B2-*   after the bugs (the person's included): a second look in the browser
  R13-*  release trains: every bug done, `p37 qa --browser` passes

Measured afterwards: bugs the browser found that `p37 use` had passed; the
person's reports against the agents' (found, fixed, how long); whether a fixer
could work from a note and a replay alone.

Run: python3 runs/make_phase13.py > runs/phase13.json
"""
import json
import sys

STORIES = {
    "jsonedit": ("someone cleaning up a JSON config file", [
        "paste a document into the text box and see it as a tree; a broken document shows the error, with its line and column, beside the box",
        "click a node: it is shown as selected, with its path in keys and its value in a titled box",
        "change the selected value in that box and apply it with a button; the tree and the text both follow",
        "add a key to the selected object (typing its name), an item to the selected array, and delete the selected node",
        "undo and redo edits with buttons: one undo undoes one edit as the person sees it, not one keystroke",
        "Pretty and Compact rewrite the text",
        "search keys in a titled box and jump to a match",
        "collapse and expand a node; bookmark the selection and jump back to it; see the recent edits",
    ]),
    "csvedit": ("someone tidying a spreadsheet export", [
        "paste CSV into the text box and see a grid under a header row; a broken table shows what is wrong, with its line",
        "click a cell: it is shown as selected, its value in a titled box; change it and the grid and text follow",
        "add a row and delete the selected row; add a column (named in a titled box) and remove one",
        "click a header to sort by it; the header shows its direction, and a numeric column sorts as numbers",
        "filter by a column's text; the view says how many rows of how many show",
        "select several rows and delete them together; group by a column; export as JSON",
        "undo and redo with buttons; each control appears once, labelled with what it does",
    ]),
    "launcher": ("someone with ten minutes and these games", [
        "the menu shows each game and editor; choosing one shows it, and they can leave it at any time, even mid-game",
        "Lanterns can be played to a win from its controls alone: what to do and how close they are is on screen",
        "Prisms can be played the same way",
        "Orchard can be played for several seasons: what each card costs and does is on screen, and does what it says",
        "the editors in the launcher are the current ones",
        "achievements appear when earned, each once; scores and play counts in the menu mean something",
        "a setting changes something they can see",
    ]),
}

QA = {"jsonedit": "qa-json", "csvedit": "qa-csv", "launcher": "qa-games"}
APP = {"jsonedit": "jsonedit/app", "csvedit": "csvedit/app", "launcher": "launcher/play/app"}
LIBS = ["ui", "json", "csv", "convert"]


def browser_qa(tid, pkg, rnd):
    who, stories = STORIES[pkg]
    listed = "\n".join(f"  {i}. {s}" for i, s in enumerate(stories, 1))
    game = pkg == "launcher"
    how = (f"use {APP[pkg]} in the browser as {who} would: p37 use --browser {APP[pkg]} … (README, \"Apps\": "
           f"clicks land where the button is drawn, typing goes in key by key, and `show` saves a screenshot in "
           f".p37-shots/ that you should read, since it is what the person sees)"
           + (". For the games add --live to play with the timers running, as a person does, but write checks "
              "that pass without --live" if game else ""))
    if rnd == 1:
        ask = (f"Phase 12's usage checks were run with p37 use, which sends each gesture's message straight to the "
               f"app; a person uses the play page in a browser, and there some fail (in jsonedit, a box the app "
               f"clears on every key, and an undo that steps back one key at a time). First run p37 qa --browser "
               f"and note which checks fail only in the browser. Then {how}. These are what they need to do:\n"
               f"{listed}\n"
               f"For each problem a person would hit, make sure a usage check under {pkg}/qa/ shows it in the "
               f"browser (fix one that tests the wrong thing, or add one), and file a bug: p37 board bug PKG 'title' "
               f"'the gestures, what you expected, what you got, and the usage check that shows it (it fails with "
               f"p37 qa --browser)'. File it against the package at fault: {pkg}, or {', '.join(LIBS)} when the "
               f"fault is in a widget or a library"
               + (" (a game is part of launcher: file game bugs against launcher)" if game else "")
               + ". Before filing, read the board (p37 board) and do not file what is already there, "
               f"including bugs a person filed. At most 8 bugs, the worst first; list the rest in your board done "
               f"note. Propose the checks (p37 board propose {tid}).")
    else:
        ask = (f"Second look. The bugs filed so far against {pkg} and the libraries are fixed or closed, a person's "
               f"reports among them (filed by \"a person (play page)\"). Run p37 qa --browser, then {how}, for the "
               f"needs below and anything else:\n{listed}\n"
               f"Fix any usage check that tests the wrong thing; file a bug for each problem still there or new, "
               f"at most 6, the worst first, not what is already on the board. Propose your check changes "
               f"(p37 board propose {tid}), or finish with p37 board done {tid} 'nothing to change' and your "
               f"verdict: could {who} do what they came to do, in the browser?")
    t = {"id": tid, "role": QA[pkg], "package": pkg, "title": f"{pkg}: browser QA round {rnd}", "body": ask}
    if rnd == 2:
        t["after"] = [f"B1-{pkg}"]
        t["after_bugs"] = [pkg] + LIBS
    return t


tasks = []
for pkg in ["jsonedit", "csvedit", "launcher"]:
    tasks.append(browser_qa(f"B1-{pkg}", pkg, 1))
for pkg in ["jsonedit", "csvedit", "launcher"]:
    tasks.append(browser_qa(f"B2-{pkg}", pkg, 2))

# a person plays during the run; whoever runs the session closes it
tasks.append({"id": "PLAY", "role": "person", "title": "a person plays the apps and reports problems",
              "body": ("A person plays jsonedit, csvedit and the launcher in the play page (scripts/play-serve.py, one "
                       "server per package, each showing its maintainer's checkout as it is now) and files what gets "
                       "in their way with \"report a problem\": a bug carrying their note and a replay of what they "
                       "did. No agent takes this task; it is closed when they are done.")})

order = [("R13-ui", "ui", []), ("R13-json", "json", []), ("R13-csv", "csv", []),
         ("R13-convert", "convert", ["R13-json", "R13-csv"]),
         ("R13-jsonedit", "jsonedit", ["R13-json", "R13-ui"]),
         ("R13-csvedit", "csvedit", ["R13-csv", "R13-convert", "R13-ui"]),
         ("R13-launcher", "launcher", ["R13-jsonedit", "R13-csvedit"])]
for tid, pkg, after in order:
    tasks.append({"id": tid, "role": pkg, "package": pkg,
                  # after the user, mid-run: a package releases when its own work is done (its
                  # bugs, its own second QA round, the releases it grafts), not when every
                  # package's QA and the person's session are
                  # (a library's bugs are found by the apps' first QA rounds, so it waits for those)
                  "after": after + ([f"B2-{pkg}"] if pkg in STORIES else ["B1-jsonedit", "B1-csvedit", "B1-launcher"]),
                  "after_bugs": [pkg],
                  "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date (p37 status says what is behind; the launcher grafts the "
                           "editors' latest releases), fix what breaks, keep every test passing, and make "
                           "p37 qa --browser pass: a usage check that fails in the browser is a bug not fixed. "
                           f"Release (or p37 board done {tid} --no-change 'WHY').")})

cfg = {"name": "phase 13: real use — the browser, and a person",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase12",
       "keep": ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher",
                "core", "registry", "qa-json", "qa-csv", "qa-games", "ana", "ben", "cy", "dee", "eve", "fay"],
       "minutes": 300, "minutes_per_task": 30, "attempts": 2, "meta_model": "opus",
       "meta_every": 30, "max_parallel": 8, "batch_cap": 4,
       "agents": [
           {"name": "ui", "roles": ["ui"], "package": "ui", "model": "sonnet"},
           {"name": "json", "roles": ["json"], "package": "json", "model": "sonnet"},
           {"name": "csv", "roles": ["csv"], "package": "csv", "model": "sonnet"},
           {"name": "convert", "roles": ["convert"], "package": "convert", "model": "sonnet"},
           {"name": "jsonedit", "roles": ["jsonedit"], "package": "jsonedit", "model": "sonnet"},
           {"name": "csvedit", "roles": ["csvedit"], "package": "csvedit", "model": "sonnet"},
           {"name": "launcher", "roles": ["launcher"], "package": "launcher", "model": "sonnet"},
           {"name": "qa-json", "roles": ["qa-json"], "model": "opus"},
           {"name": "qa-csv", "roles": ["qa-csv"], "model": "opus"},
           {"name": "qa-games", "roles": ["qa-games"], "model": "opus"},
           {"name": "ana", "roles": ["contributor"], "model": "sonnet"},
           {"name": "ben", "roles": ["contributor"], "model": "sonnet"},
           {"name": "cy", "roles": ["contributor"], "model": "sonnet"},
           {"name": "dee", "roles": ["contributor"], "model": "sonnet"},
           {"name": "eve", "roles": ["contributor"], "model": "sonnet"},
           {"name": "fay", "roles": ["contributor"], "model": "sonnet"}],
       "tasks": tasks, "disruptions": [], "phases": [{"name": "phase 13", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
print(f"{len(tasks)} tasks", file=sys.stderr)
