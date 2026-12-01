"""Phase 12 (p37): make the apps usable — requirements as user stories, QA agents, bugs.

Seeded from phase 11. Driving the editors in a browser showed their models
hold every feature and every scripted test passes, yet much cannot be reached
from the view: boxes without titles, a JSON tree whose selection fills
nothing, no undo button, header buttons shown twice, strings in doubled
quotes. Scripted runs test the model; nobody used the apps.

New: `p37 use` (an app as a person uses it), usage checks (`qa/` terms run by
`p37 qa`), `p37 board bug` (a bug becomes a task). Three QA agents each own an
app: they turn its user stories into usage checks and file bugs for what fails
(round 1); contributors fix the bugs; a second QA round re-checks and files
what is still wrong; release trains require `p37 qa` to pass.

Run: python3 runs/make_phase12.py > runs/phase12.json
"""
import json

STORIES = {
    "jsonedit": ("someone cleaning up a JSON config file", [
        "paste a document into the text box and see it as a tree; a broken document shows the error, with its line and column, beside the box",
        "strings show as text with one pair of quotes (\"arbor\", not \"\"arbor\"\")",
        "click a node: it is shown as selected, with its path in keys (/tags/0, /name) and its value in a titled box",
        "change the selected value in that box and apply it with a button; the tree and the text both follow",
        "add a key to the selected object, an item to the selected array, and delete the selected node, each with a labelled button",
        "undo and redo every edit with buttons",
        "Pretty and Compact rewrite the text",
        "search keys in a titled box: the matching paths are listed, and clicking one selects it",
        "collapse and expand an object or array node",
        "name the selection as a bookmark with a button, see the bookmarks, and jump to one",
        "see the recent edits",
    ]),
    "csvedit": ("someone tidying a spreadsheet export", [
        "paste CSV into the text box and see a grid under a header row; a broken table shows what is wrong, with its line",
        "click a cell: it is shown as selected (which row and column), its value in a titled box; change it and the grid and text follow",
        "add a row and delete the selected row; add a column (named in a titled box) and remove one",
        "click a header to sort by it; the header shows ▲ or ▼, and a numeric column sorts as numbers",
        "filter: choose a column and type text; only matching rows show, and the view says how many of how many",
        "select several rows and delete them together",
        "for the selected column: its distinct values with counts, and for a numeric one its count, sum, mean, min, max",
        "group by a column: each group with its row count",
        "export the table as JSON and see it",
        "undo and redo with buttons",
        "each control appears once, with a label that says what it does",
    ]),
    "launcher": ("someone with ten minutes and these games", [
        "the menu shows each game and editor; choosing one shows it, and coming back keeps where they were",
        "Lanterns can be played to a win from its controls alone: what to do and how close they are is on screen",
        "Prisms can be played the same way",
        "Orchard can be played for several seasons: what each action costs and does is on screen",
        "achievements appear when earned, each once, and say what earned them",
        "scores and play counts per game are shown in the menu",
        "a setting changes something they can see",
    ]),
}

QA = {"jsonedit": "qa-json", "csvedit": "qa-csv", "launcher": "qa-games"}
APP = {"jsonedit": "jsonedit/app", "csvedit": "csvedit/app", "launcher": "launcher/play/app"}


def qa_task(tid, pkg, rnd):
    who, stories = STORIES[pkg]
    listed = "\n".join(f"  {i}. {s}" for i, s in enumerate(stories, 1))
    if rnd == 1:
        ask = (f"Use {APP[pkg]} as {who} would, with p37 use only (README, \"Apps\"). These are what they need to do:\n"
               f"{listed}\n"
               f"For each, write a usage check under {pkg}/qa/ (a term {{app = \"{APP[pkg]}\", steps = [...]}}, "
               f"named for the story) that does it the way they would and expects what they should see, whether or "
               f"not it works yet. For each that fails, and anything else that gets in their way, file a bug: "
               f"p37 board bug {pkg} 'title' 'the steps (p37 use …), what you expected, what you got, and the usage "
               f"check that shows it'. File it against the package at fault: {pkg}, or ui, json, csv or convert when "
               f"the fault is in a widget or a library ({'a game is part of launcher: file game bugs against launcher, '
               f'which can open and patch its copy' if pkg == 'launcher' else 'p37 status deps/X shows what each offers'}). "
               f"At most 8 bugs this round, the ones that hurt most first; put the rest in your "
               f"board done note. Propose the checks (p37 board propose {tid}).")
    else:
        ask = (f"Round 2. The bugs from round 1 are fixed or closed. Run p37 qa, then use {APP[pkg]} again as {who} "
               f"would, for the needs below and anything else you notice:\n{listed}\n"
               f"Fix any usage check that tests the wrong thing; file a bug (p37 board bug {pkg} …) for each problem "
               f"still there or new, at most 6, the worst first. Propose your check changes (p37 board propose {tid}), "
               f"or finish with p37 board done {tid} 'nothing to change' and your verdict: could {who} do what they "
               f"came to do?")
    return {"id": tid, "role": QA[pkg], "package": pkg, "title": f"{pkg}: QA round {rnd}",
            "body": ask, **({"after_bugs": [pkg, "ui", "json", "csv", "convert"]} if rnd == 2 else {})}


tasks = []
for pkg in ["jsonedit", "csvedit", "launcher"]:
    tasks.append(qa_task(f"QA1-{pkg}", pkg, 1))
    tasks.append(qa_task(f"QA2-{pkg}", pkg, 2))

# release trains: every bug done, the usage checks pass
order = [("RT-ui", "ui", []), ("RT-json", "json", []), ("RT-csv", "csv", []), ("RT-convert", "convert", ["RT-json", "RT-csv"]),
         ("RT-jsonedit", "jsonedit", ["RT-json", "RT-ui", "QA2-jsonedit"]),
         ("RT-csvedit", "csvedit", ["RT-csv", "RT-convert", "RT-ui", "QA2-csvedit"]),
         ("RT-launcher", "launcher", ["RT-jsonedit", "RT-csvedit", "QA2-launcher"])]
for tid, pkg, after in order:
    tasks.append({"id": tid, "role": pkg, "package": pkg, "after": after + ["QA2-jsonedit", "QA2-csvedit", "QA2-launcher"],
                  "after_bugs": [pkg],
                  "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date (p37 status says what is behind), fix what breaks, keep every test "
                           "passing, and make p37 qa pass: a usage check that still fails is a bug not fixed. Release (or "
                           f"p37 board done {tid} --no-change 'WHY').")})

cfg = {"name": "phase 12: usable apps — user stories, QA agents, bugs",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase11",
       "keep": ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher",
                "core", "registry", "ana", "ben", "cy", "dee", "eve", "fay"],
       "minutes": 240, "minutes_per_task": 30, "attempts": 2, "meta_model": "opus",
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
       "tasks": tasks, "disruptions": [], "phases": [{"name": "phase 12", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
import sys
print(f"{len(tasks)} tasks", file=sys.stderr)
