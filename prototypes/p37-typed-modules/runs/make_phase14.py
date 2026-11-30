"""Phase 14 (p37): agents own whole user stories.

Seeded from phase 13. The user played phase 13's editors and found them
confusing: every feature from phase 12's story checklists is on screen as
an always-visible, equally weighted control, each with a usage check, and
nobody owns the screen as a whole. Bugs and requests fixed symptoms one at a
time. The user (2026-11-30): "I want the agents to take more control over the
full user story and not just check things off … I just want for there to be
a more holistic approach to solving the problems."

Three stories, each a person, a situation and a goal (not a feature list),
each owned end to end by one agent:

  live   play it in the browser as the person would; write what happened and
         what the experience should be (the flow, the layout, the words, and
         what to take away), and a journey check that does the whole story
  build  make it so, in any package it needs (the apps, ui, csv, json,
         convert): proposals to each maintainer; coordinate on the board
         where another story wants the same screen
  again  a second pass: live it again from the start, fix what is still in
         the way
  verdict  before/after screenshots, and whether the person could do what
         they came to do

After the three "live" tasks, one owner rebuilds the ui toolkit from what
all three stories need (T-toolkit), and the builds wait for it (the user:
"let the story owners rebuild the ui toolkit too"). The toolkit gives the
apps their look (a style element), now that the play page styles nothing,
and the text view agents read marks selection and leaves out what is hidden.

Done (the user's choice): the owner's verdict, and the journey check passing
in the browser. Maintainers merge and keep each screen coherent; there is no
feature-checklist QA this phase.

Run: python3 runs/make_phase14.py > runs/phase14.json
"""
import json
import sys

STORIES = [
    {"id": "S1", "owner": "maya", "apps": ["csvedit"],
     "person": "Maya, who exported her contacts from an old address book as CSV",
     "situation": ("The export is messy: a header row, quoted fields with commas in them (\"Doe, Jane\"), some cities "
                   "typed in different case (portland, Portland), a phone column she does not need."),
     "goal": ("Find everyone who lives in Portland, fix the city spellings, drop the phone column, sort the people "
              "by name, and get clean CSV text back to paste into her new address book."),
     "data": ('name,city,phone,email\n"Doe, Jane",portland,555-0101,jane@example.com\nAda Lovelace,London,555-0102,'
              'ada@example.com\n"Smith, Bo",Portland,555-0103,bo@example.com\nLinus T,Portland ,555-0104,'
              'linus@example.com\nGrace H,Arlington,555-0105,grace@example.com')},
    {"id": "S2", "owner": "sam", "apps": ["jsonedit"],
     "person": "Sam, who maintains a service and has to change its JSON configuration by hand",
     "situation": ("The config is nested three or four levels deep. Sam does not remember where the timeout settings "
                   "are, is afraid of breaking the file, and is in a hurry."),
     "goal": ("Find the timeout settings, change two of them, add a retry count next to them, remove the section marked "
              "deprecated, undo one change they regret, and end with valid, neatly formatted JSON to copy back."),
     "data": ('{"service": {"name": "billing", "http": {"port": 8080, "timeouts": {"connect": 5, "read": 30}}, '
              '"db": {"host": "db.internal", "pool": {"size": 10, "timeoutMs": 2000}}}, '
              '"deprecated": {"oldFlag": true, "legacyPort": 9090}, "features": ["invoices", "refunds"]}')},
    {"id": "S3", "owner": "priya", "apps": ["csvedit", "jsonedit"],
     "person": "Priya, an analyst who has a CSV of orders and a tool that only accepts JSON",
     "situation": ("She has never used either editor. She knows what she wants the JSON to look like (one object per "
                   "order, numbers as numbers) and wants to check it before pasting it into the tool."),
     "goal": ("Turn the orders CSV into JSON in the CSV editor, open that JSON in the JSON editor, check that the "
              "amounts are numbers and that nothing was lost, fix one wrong value, and copy the result out."),
     "data": "order,customer,amount,paid\n1001,Acme,250.00,yes\n1002,Globex,99.5,no\n1003,Acme,12,yes\n1004,Initech,1300,no"},
]

APP = {"csvedit": "csvedit/app", "jsonedit": "jsonedit/app"}


def brief(s):
    apps = " and ".join(f"{a} ({APP[a]})" for a in s["apps"])
    return (f"You own this user story, end to end:\n\n  Who: {s['person']}.\n  Situation: {s['situation']}\n"
            f"  Goal: {s['goal']}\n  Their data:\n\n{s['data']}\n\n"
            f"It happens in {apps}. Owning it means the whole experience is yours: not one feature, not a checklist. "
            f"What would this person see, understand, try, and get stuck on? Judge the screen as they meet it, not "
            f"the controls one by one: what is in the way matters as much as what is missing, and taking things away "
            f"(or showing them only when they are needed) is often the fix. You may change any package the story "
            f"needs: the apps, and ui (the widgets), csv, json and convert. Use the browser: p37 use --browser APP "
            f"… and read the screenshots it saves in .p37-shots/ (README, \"Apps\"); that is what the person sees. "
            f"Other owners have stories on the same apps (p37 board shows S1-S3): read their notes, keep each "
            f"screen coherent for all of them, and when your change and theirs pull a screen different ways, say so "
            f"with p37 board comment on both tasks and agree before you build. " + TOOLKIT)


TOOLKIT = ("The toolkit (the ui package) is yours too: the three story owners rebuild it together, from what the "
           "stories need. It was written for a text view of the apps, not for a person: every widget takes a \"tip\" "
           "that became the only label a field gets; tabs and tables print \"selected: …\" lines because the text "
           "view could not show a highlighted element (it can now: p37 use marks a selected element \"(selected)\" "
           "and leaves out hidden ones); the classes it names (table, selected, toolbar, tabs, …) were never styled, "
           "and the play page now styles nothing, so the look is the toolkit's to give: render a style element "
           "(deps/host/Node.El \"style\" [] [deps/host/Node.Txt css]) from one term, such as ui/theme, that each "
           "app's view includes once. The host gives elements, inline styles, classes, a click and typing; that is "
           "all (no change or Enter events, no per-element keys): if a person needs something the host cannot do, "
           "say so on the board rather than faking it.")

tasks = []
for s in STORIES:
    sid, who = s["id"], s["owner"]
    pkg = s["apps"][0]
    tasks.append({"id": f"{sid}-live", "role": who, "package": pkg, "title": f"{sid}: live the story and decide what it should be",
                  "body": brief(s) + (
                      f"\n\nThis task: play the story in the browser from the start, as the person would, with their "
                      f"data. Then write, as a comment on this task (p37 board comment {sid}-live -F FILE), (1) what "
                      f"happened: where they would hesitate, misread, or get stuck, with the screenshots that show it; "
                      f"(2) what the experience should be instead: the flow, the layout, the words, and what to take away "
                      f"or hide; (3) the changes that needs, by package. Add a journey check under {pkg}/qa/ (named "
                      f"story{sid}) that does the whole story the way the person would and expects what they should see "
                      f"at the end; it is expected to fail now. Propose it (p37 board propose {sid}-live).")})
    tasks.append({"id": f"{sid}-build", "role": who, "package": pkg, "after": [f"{sid}-live", "T-toolkit"],
                  "title": f"{sid}: build the experience",
                  "body": brief(s) + (
                      f"\n\nThis task: make the experience you described in {sid}-live (p37 board show {sid}-live). "
                      f"Work in your clone of each package you change and propose each change to its maintainer "
                      f"(a task per package: for another package, file a request on the board with p37 board bug PKG "
                      f"'…' saying exactly what and why, or write it yourself in a clone of it and propose). Keep every "
                      f"test passing; usage checks that tested a control you removed on purpose should be rewritten to "
                      f"test what replaced it, not kept. Finish when your journey check story{sid} passes with "
                      f"p37 qa --browser, or say on the board what still stands in the way.")})
    tasks.append({"id": f"{sid}-again", "role": who, "package": pkg, "after": [f"{sid}-build"],
                  "after_bugs": s["apps"] + ["ui", "csv", "json", "convert"],
                  "title": f"{sid}: live it again",
                  "body": brief(s) + (
                      f"\n\nThis task: your changes and the other owners' are merged. Play the story again from the start "
                      f"in the browser, as someone who has never seen the app. Fix what is still in the way (the same way "
                      f"as before: proposals), keeping the other stories on these screens working (their journey checks "
                      f"pass too: p37 qa --browser). Then finish with p37 board done {sid}-again and your verdict: could "
                      f"the person do what they came to do? Name the screenshots from the start of the phase and now, and "
                      f"say honestly what is still awkward.")})

# the toolkit, rebuilt once from all three stories (any owner takes it), before anyone builds on it
tasks.append({"id": "T-toolkit", "role": "owner", "package": "ui", "after": [f"{s['id']}-live" for s in STORIES],
              "title": "ui: rebuild the toolkit from the three stories",
              "body": ("You are one of the three story owners (S1 Maya's contacts, S2 Sam's config, S3 Priya's orders; "
                       "p37 board show S1-live, S2-live, S3-live for what each found and what each needs). " + TOOLKIT +
                       "\n\nThis task: rebuild ui as the toolkit these people need, and give it its look. Expect at "
                       "least: a field (its label, the box, help, and an error, together); a table whose header lines "
                       "up with its cells, with the selected cell and the sort visible; actions grouped, the main one "
                       "standing out; a way to keep what is not needed now out of the way (show more / less); a choice "
                       "among a few (instead of a row of buttons per option); messages for empty, error and done. Keep "
                       "it small: what the stories use, done well. Remove the \"selected: …\" lines and other workarounds "
                       "for the old text view. Old widgets the apps still use may stay until the stories' builds move "
                       "the apps over; say in each old widget's comment what to use instead. Keep "
                       "every ui test passing (rewrite those that tested a workaround), add usage checks in the "
                       "browser for the new widgets (a small app under ui/play shows each), propose it "
                       "(p37 board propose T-toolkit), and say on the board what the owners should use for what.")})

# release trains: an app when its stories are done; libraries after the stories that may change them
story_done = [f"{s['id']}-again" for s in STORIES]
order = [("R14-ui", "ui", []), ("R14-json", "json", []), ("R14-csv", "csv", []),
         ("R14-convert", "convert", ["R14-json", "R14-csv"]),
         ("R14-jsonedit", "jsonedit", ["R14-json", "R14-ui"]),
         ("R14-csvedit", "csvedit", ["R14-csv", "R14-convert", "R14-ui"])]
for tid, pkg, after in order:
    mine = [f"{s['id']}-again" for s in STORIES if pkg in s["apps"]] or story_done
    tasks.append({"id": tid, "role": pkg, "package": pkg, "after": after + mine, "after_bugs": [pkg],
                  "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date (p37 status says what is behind), fix what breaks, keep every "
                           "test passing, and make p37 qa --browser pass. Release (or p37 board done "
                           f"{tid} --no-change 'WHY').")})

cfg = {"name": "phase 14: agents own whole user stories",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase13",
       "keep": ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher",
                "core", "registry", "ana", "ben", "cy", "dee", "eve", "fay"],
       "minutes": 300, "minutes_per_task": 60, "attempts": 2, "meta_model": "opus",
       "meta_every": 20, "max_parallel": 8, "batch_cap": 4,
       "agents": [
           {"name": "ui", "roles": ["ui"], "package": "ui", "model": "sonnet"},
           {"name": "json", "roles": ["json"], "package": "json", "model": "sonnet"},
           {"name": "csv", "roles": ["csv"], "package": "csv", "model": "sonnet"},
           {"name": "convert", "roles": ["convert"], "package": "convert", "model": "sonnet"},
           {"name": "jsonedit", "roles": ["jsonedit"], "package": "jsonedit", "model": "sonnet"},
           {"name": "csvedit", "roles": ["csvedit"], "package": "csvedit", "model": "sonnet"},
           {"name": "maya", "roles": ["maya", "owner"], "model": "opus"},
           {"name": "sam", "roles": ["sam", "owner"], "model": "opus"},
           {"name": "priya", "roles": ["priya", "owner"], "model": "opus"},
           {"name": "ana", "roles": ["contributor"], "model": "sonnet"},
           {"name": "ben", "roles": ["contributor"], "model": "sonnet"},
           {"name": "cy", "roles": ["contributor"], "model": "sonnet"}],
       "tasks": tasks, "disruptions": [], "phases": [{"name": "phase 14", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
print(f"{len(tasks)} tasks", file=sys.stderr)
