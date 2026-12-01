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

The owners also rebuild the ui toolkit, as their stories need it (the user:
"they should rebuild ui as they need stuff making sure they're building
actual useful and reusable tools"): a widget is built when a story needs it,
named for what it is, app-agnostic, documented, shown in ui/play with a
browser check; extended rather than copied; folded together in the "again"
pass. The toolkit gives the apps their look (ui/theme, a style element), now
that the play page styles nothing, and the text view agents read marks
selection and leaves out what is hidden.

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

# phase 13 was stopped (by the user) before these were fixed; its leftovers are closed when
# phase 14 begins, and the owners read them as evidence instead of patching around them
LEFT = {"csvedit": ["BUG-79", "BUG-80", "BUG-81", "BUG-82", "BUG-83"], "jsonedit": []}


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
            f"with p37 board comment on both tasks and agree before you build. "
            + "".join(f"Phase 13 stopped with {pkg} bugs unfixed that bear on this story ({', '.join(LEFT[pkg])}: "
                      f"p37 board show ID); they are closed, so treat them as evidence of what is in the person's way. "
                      for pkg in s["apps"] if LEFT.get(pkg))
            + TOOLKIT)


TOOLKIT = ("The toolkit (the ui package) is the three story owners' to rebuild, as the stories need it. It was "
           "written for a text view of the apps, not for a person: every widget takes a \"tip\" that became the only "
           "label a field gets; tabs and tables print \"selected: …\" lines because the text view could not show a "
           "highlighted element (it can now: p37 use marks a selected element \"(selected)\" and leaves out hidden "
           "ones); the classes it names were never styled, and the play page now styles nothing, so the look is the "
           "toolkit's: one term, ui/theme, renders a style element (deps/host/Node.El \"style\" [] "
           "[deps/host/Node.Txt css]) that each app's view includes once.\n\n"
           "Build a widget when your story needs it, not before, and make it a real tool others can use: "
           "(1) first look in ui, and at the other owners' proposals on the board, for one that does the job, and "
           "extend it rather than add a near-copy; (2) name it for what it is (ui/field, ui/table, ui/choice, "
           "ui/disclosure), not for your story; (3) it takes its data and messages as arguments and knows nothing "
           "about any app; (4) its comment says what it is for and when to use it instead of another; (5) ui/play "
           "shows it, with a usage check that passes with p37 qa --browser; (6) if you change a widget other apps "
           "use, theirs keep working (their checks pass). ui has an owner, the toolkit owner (the agent ui), who keeps "
           "it one coherent toolkit: read the toolkit plan (p37 board show K-plan) before building a widget, and "
           "propose ui changes to it; it may ask you to reuse or generalise one before it goes in. "
           "The host gives elements, inline styles, classes, a click and typing; that is all (no change or Enter "
           "events, no per-element keys): if a person needs something the host cannot do, say so on the board "
           "rather than faking it.")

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
    tasks.append({"id": f"{sid}-build", "role": who, "package": pkg, "after": [f"{sid}-live", "K-plan"],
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
                      f"pass too: p37 qa --browser). Look over ui as a whole too: fold near-duplicate widgets into one, move anything "
                      f"story-specific back into the app, and make sure each widget's comment says what it is for. Then finish with p37 board done {sid}-again and your verdict: could "
                      f"the person do what they came to do? Name the screenshots from the start of the phase and now, and "
                      f"say honestly what is still awkward.")})

# the toolkit owner: plans what is shared once the stories are lived, reviews every ui
# change as it merges (merge_notes), and tidies at the end (the user: "let's just add
# the toolkit owner now")
KIT = ("You own the ui toolkit: what it offers, how it looks (ui/theme), and that it stays one coherent set of "
       "real, reusable tools, not a pile of story-specific widgets. Three story owners (maya S1, sam S2, priya S3) "
       "build their stories on it and change it as they need; every ui change comes to you as a proposal. "
       + TOOLKIT)
tasks.append({"id": "K-plan", "role": "kit", "package": "ui", "after": [f"{s['id']}-live" for s in STORIES],
              "title": "ui: the toolkit plan, from the three stories",
              "body": KIT + ("\n\nThis task: read what each story owner found and needs (p37 board show S1-live, "
                             "S2-live, S3-live, with their comments and screenshots) and the ui package as it is. Then "
                             "decide the shared toolkit: which widgets two or more stories need (build those yourself, "
                             "now, with ui/theme giving them their look, ui/play showing each, and a browser usage check "
                             "for each), which are one story's to build, the API of each (name, arguments, what it "
                             "sends), and which old widgets and workarounds go. Write that plan as a comment on this "
                             "task (p37 board comment K-plan -F FILE), propose your ui changes (p37 board propose "
                             "K-plan), and finish when they are merged. Keep it to what the stories need, done well.")})
tasks.append({"id": "K-tidy", "role": "kit", "package": "ui", "after": [f"{s['id']}-again" for s in STORIES],
              "title": "ui: tidy the toolkit",
              "body": KIT + ("\n\nThis task: the stories are done. Look over ui as a whole: fold near-duplicates into "
                             "one widget, move anything story-specific back into its app (with its owner's apps kept "
                             "working), remove widgets nothing uses, and make sure each widget's comment says what it "
                             "is for and when to use it, ui/play shows each one, and every usage check passes in the "
                             "browser (p37 qa --browser), the apps' included. Propose it, and finish with a short note "
                             "of what the toolkit now offers.")})

# release trains: an app when its stories are done; libraries after the stories that may change them
story_done = [f"{s['id']}-again" for s in STORIES]
order = [("R14-ui", "ui", []), ("R14-json", "json", []), ("R14-csv", "csv", []),
         ("R14-convert", "convert", ["R14-json", "R14-csv"]),
         ("R14-jsonedit", "jsonedit", ["R14-json", "R14-ui"]),
         ("R14-csvedit", "csvedit", ["R14-csv", "R14-convert", "R14-ui"])]
for tid, pkg, after in order:
    mine = [f"{s['id']}-again" for s in STORIES if pkg in s["apps"]] or story_done
    if pkg == "ui":
        mine = mine + ["K-tidy"]
    tasks.append({"id": tid, "role": pkg, "package": pkg, "after": after + mine, "after_bugs": [pkg],
                  "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date (p37 status says what is behind), fix what breaks, keep every "
                           "test passing, and make p37 qa --browser pass. Release (or p37 board done "
                           f"{tid} --no-change 'WHY').")})

cfg = {"name": "phase 14: agents own whole user stories",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase13",
       "keep": ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher",
                "core", "registry", "ana", "ben", "cy", "dee", "eve", "fay"],
       "close_leftovers": True,
       "minutes": 300, "minutes_per_task": 60, "attempts": 2, "meta_model": "opus",
       "meta_every": 20, "max_parallel": 8, "batch_cap": 4,
       "agents": [
           # the toolkit owner keeps the name ui: an agent's checkout is named for it, and parties/ui holds the package
           {"name": "ui", "roles": ["ui", "kit"], "package": "ui", "model": "opus"},
           {"name": "json", "roles": ["json"], "package": "json", "model": "sonnet"},
           {"name": "csv", "roles": ["csv"], "package": "csv", "model": "sonnet"},
           {"name": "convert", "roles": ["convert"], "package": "convert", "model": "sonnet"},
           {"name": "jsonedit", "roles": ["jsonedit"], "package": "jsonedit", "model": "sonnet"},
           {"name": "csvedit", "roles": ["csvedit"], "package": "csvedit", "model": "sonnet"},
           {"name": "maya", "roles": ["maya"], "model": "opus"},
           {"name": "sam", "roles": ["sam"], "model": "opus"},
           {"name": "priya", "roles": ["priya"], "model": "opus"},
           {"name": "ana", "roles": ["contributor"], "model": "sonnet"},
           {"name": "ben", "roles": ["contributor"], "model": "sonnet"},
           {"name": "cy", "roles": ["contributor"], "model": "sonnet"}],
       "merge_notes": {"ui": ("You own this toolkit. Review each ui proposal before merging it: is it a real, "
                              "reusable tool (named for what it is, knows no app, takes its data and messages as "
                              "arguments, says when to use it, shown in ui/play with a browser check)? Does an "
                              "existing widget already do the job (then ask the owner to use or extend it)? Does it "
                              "keep the look in ui/theme and every app that uses ui working? Merge what is; for what "
                              "is not, comment on the proposal saying what to change, and leave it out.")},
       "tasks": tasks, "disruptions": [], "phases": [{"name": "phase 14", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
print(f"{len(tasks)} tasks", file=sys.stderr)
