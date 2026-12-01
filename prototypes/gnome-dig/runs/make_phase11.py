"""Phase 11 (p37): the apps keep their state in collections' sealed maps.

Seeded from phase 10's finished packages. Phase 10 sealed collections' Map
and showed a representation change cost half as much inside collections, but
no other package used the maps, so isolation across packages went untested.
Here every package's new work keeps state in collections' modules (IntMap,
TextMap, the Set and Queue modules), and three disruptions land mid-run:

  sealed       collections' map becomes a weight-balanced tree
  sealed       collections' Queue changes representation
  transparent  csv/Table (a record alias) gains a field  (the control)

Measured afterwards: what each disruption made other packages change.

Run: python3 runs/make_phase11.py > runs/phase11.json
"""
import json

P = "{parties}"


def graft(pkg):
    return f"p37 graft deps/{pkg} {P}/{pkg}@vN"


MAPS = ("Keep the state in collections' sealed modules (graft collections, latest release, if your clone "
        "lacks it: " + graft("collections") + "): collections/IntMap or collections/TextMap for maps, "
        "collections/IntSet or TextSet for sets, collections/Queue for queues, and the helpers in collections/map/ "
        "and collections/set/ (functions from a map module: collections/map/toList collections/TextMap m). "
        "Read the README's \"Modules\" section; never look inside a map.")


def contrib(tid, pkg, title, what, after=None, test=None):
    test = test or "its own test term"
    return {"id": tid, "role": "contributor", "package": pkg, "after": after or [],
            "title": f"{pkg}: {title}",
            "body": (f"In {pkg} (your clone of it): {what} {MAPS} Read {pkg}/ first and follow what is there. "
                     f"Add {test} (one test term per function; follow where the package keeps its tests). "
                     f"Every test passes. Propose it.")}


tasks = []

# ---------------------------------------------------------------- foundations
# each maintainer grafts collections first, so contributors' clones have it
for tid, pkg in [("GC1", "text"), ("GC2", "json"), ("GC3", "csv"), ("GC4", "convert"), ("GC5", "jsonedit"),
                 ("GC6", "csvedit"), ("GC7", "launcher")]:
    tasks.append({"id": tid, "role": pkg, "package": pkg, "title": f"{pkg}: graft collections",
                  "body": (f"Graft collections' latest release: {graft('collections')} (if {pkg} already grafts it, "
                           f"move it to the latest). Keep every test passing. Release.")})

# ---------------------------------------------------------------- text
txt = [
    ("wordCounts", "text/wordCounts (a text: a TextMap from each word, as text/words splits it, to how often it occurs)"),
    ("topWords", "text/topWords (n and a text: the n most frequent words with their counts, most frequent first, ties by word)", ["X-wordCounts"]),
    ("histogram", "text/byteHistogram (a text: an IntMap from each byte code to its count)"),
    ("anagrams", "text/anagrams (a list of words: a TextMap from each word's sorted letters to the words with them)"),
    ("dedupLines", "text/dedupLines (a text: its lines with repeats removed, first kept, using a TextSet)"),
]
# ---------------------------------------------------------------- json
jsn = [
    ("index", "json/index (a Json: a TextMap from each object key to the paths where it occurs, as lists of json/Step)"),
    ("keyCounts", "json/keyCounts (a Json: a TextMap from each object key to how many objects have it)"),
    ("toMap", "json/toMap and json/fromMap (an object's fields as a TextMap Json and back; a non-object gives the empty map)"),
    ("diff", "json/diffKeys (two objects: {added, removed, changed}, each a list of keys, using json/toMap)", ["X-toMap"]),
    ("uniqueValues", "json/uniqueScalars (a Json: the TextSet of every scalar, printed with json/print)"),
    ("schema", "json/shape (a Json: a TextMap from each path, printed as a/b/0, to the kinds found there: null, bool, number, string, array, object)"),
]
# ---------------------------------------------------------------- csv
csv = [
    ("columnIndex", "csv/columnIndex (a Table: a TextMap from each header name to its column number)"),
    ("groupBy", "csv/groupBy (a header name and a Table: a TextMap from each value in that column to its rows)"),
    ("countBy", "csv/countBy (a header name and a Table: a TextMap from each value to how many rows have it)"),
    ("join", "csv/join (two tables and a header name in both: their inner join on that column, using a TextMap of the second table's rows)"),
    ("distinct", "csv/distinct (a header name and a Table: the TextSet of its values)"),
    ("lookup", "csv/lookup (a key column, a value column and a Table: a TextMap from key to value)"),
    ("dedupRows", "csv/dedupRows (a Table without repeated rows, first kept)"),
]
# ---------------------------------------------------------------- convert
cnv = [
    ("groupToJson", "convert/groupToJson (a header name and a Table: a JSON object from each value of that column to an array of the rows with it, as objects)"),
    ("indexBy", "convert/indexBy (a header name and a Table: a JSON object keyed by that column, one row object each; a later row with the same key wins)"),
    ("countsToJson", "convert/countsToJson (a TextMap Int, as from csv/countBy: a JSON object of numbers)"),
]
# ---------------------------------------------------------------- the apps
jed = [
    ("keyIndex", "a key index in jsonedit's model (json/index of the document, rebuilt on every successful parse), used by search"),
    ("collapsed", "collapsing tree nodes: the model keeps a TextSet of collapsed paths, and a collapsed node hides its children"),
    ("history", "undo and redo kept as an IntMap from version number to document text (replace any list-based history)"),
    ("bookmarks", "bookmarks: name a selected path, list bookmarks, jump to one (a TextMap from name to path)"),
    ("recent", "a recent-edits panel: the last 10 edits, oldest dropped first, kept in collections/Queue"),
]
ced = [
    ("columnIndex", "find columns by header with csv/columnIndex instead of searching the header list"),
    ("selection", "selecting several rows (click toggles): the model keeps an IntSet of selected rows; delete removes them all"),
    ("filters", "a filter per column: the model keeps a TextMap from header to filter text; rows must match every filter"),
    ("distinct", "a panel listing the selected column's distinct values (csv/distinct) with their counts (csv/countBy)"),
    ("history", "undo and redo kept as an IntMap from version number to table text"),
    ("groupView", "a grouped view: pick a column, see its groups (csv/groupBy) with row counts"),
]
lch = [
    ("scores", "high scores: a TextMap from game name to its best score, updated from each game's events"),
    ("achieved", "achievements kept as a TextSet (replace any list), each shown once"),
    ("plays", "a play count per game (a TextMap Int), shown in the menu"),
]

def add(prefix, pkg, items, after0):
    ids = {}
    for i, it in enumerate(items, 1):
        name, what = it[0], it[1]
        ids[name] = f"{prefix}{i:02d}"
    for i, it in enumerate(items, 1):
        name, what = it[0], it[1]
        after = list(after0) + [ids[a[2:]] for a in (it[2] if len(it) > 2 else [])]
        tasks.append(contrib(ids[name], pkg, name, f"write {what}.", after))

add("TX", "text", txt, ["GC1"])
add("JS", "json", jsn, ["GC2"])
add("CS", "csv", csv, ["GC3"])
add("CV", "convert", cnv, ["GC4", "CS02"])
for i, (name, what) in enumerate(jed, 1):
    tasks.append(contrib(f"JE{i:02d}", "jsonedit", name, f"add {what}, with a scripted-run test.",
                         ["GC5"] + (["JS01"] if name == "keyIndex" else [])))
for i, (name, what) in enumerate(ced, 1):
    dep = {"columnIndex": ["CS01"], "distinct": ["CS05", "CS03"], "groupView": ["CS02"]}.get(name, [])
    tasks.append(contrib(f"CE{i:02d}", "csvedit", name, f"add {what}, with a scripted-run test.", ["GC6"] + dep))
for i, (name, what) in enumerate(lch, 1):
    tasks.append(contrib(f"LA{i:02d}", "launcher", name, f"add {what}, with a scripted-run test.", ["GC7"]))

# ---------------------------------------------------------------- the release train
train = [("R1", "collections", []), ("R2", "text", ["R1"]), ("R3", "parse", ["R1", "R2"]),
         ("R4", "json", ["R3"]), ("R5", "csv", ["R3"]), ("R6", "convert", ["R4", "R5"]),
         ("R7", "ui", ["R1"]), ("R8", "jsonedit", ["R4", "R7"]), ("R9", "csvedit", ["R5", "R6", "R7"]),
         ("R10", "launcher", ["R8", "R9"])]
done_all = {p: [t["id"] for t in tasks if t.get("package") == p] for p in
            ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher"]}
for tid, pkg, after in train:
    # a train measures what the disruptions forced, so it waits for them
    # (added during the run: R1 and R7 had already run, with no tasks of their own)
    waits = [] if pkg in ("collections", "ui") else ["DM", "DQ", "DT"]
    tasks.append({"id": tid, "role": pkg, "package": pkg, "after": after + done_all[pkg] + waits, "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date: p37 status lists each dependency and says when one is behind, "
                           "with what differs. Move what is behind, fix what breaks, keep every test passing and no "
                           f"marks, release (or p37 board done {tid} --no-change 'WHY'). In board done, say what you had "
                           "to change because of each dependency (or that you changed nothing).")})

# ---------------------------------------------------------------- disruptions
disruptions = [
    {"id": "map-weight", "when_done": "JS03",
     "task": {"id": "DM", "role": "collections", "package": "collections", "title": "collections: Map becomes a weight-balanced tree",
              "body": ("Change collections/MakeMap to a weight-balanced tree (each node stores its subtree's size; "
                       "rebalance by size) behind the same Map interface, and make collections/map/size O(1) by adding "
                       "`size: forall v. map v -> Int` to MakeMap and the Map sig. Run p37 dependents collections first and "
                       "say in board done who uses the map. Keep every test passing (isBalanced checks the weight rule). Release.")}},
    {"id": "queue-rep", "when_done": "JE05",
     "task": {"id": "DQ", "role": "collections", "package": "collections", "title": "collections: Queue keeps its size",
              "body": ("Change collections/Queue's representation to keep its size alongside the two lists (size becomes "
                       "O(1)), behind the same functions. Run p37 dependents collections/Queue first and say who uses it. "
                       "Keep every test passing. Release.")}},
    {"id": "table-name", "when_done": "CS04",
     "task": {"id": "DT", "role": "csv", "package": "csv", "title": "csv: a Table has a name",
              "body": ("Breaking change: csv/Table gains `name: Text` (the alias becomes {name: Text, header: [Text], "
                       "rows: [[Text]]}); csv/parse names a table \"\". Change csv/ and its tests. Run p37 dependents csv "
                       "first and say in board done who will have to change. Release.")}},
]

cfg = {"name": "phase 11: the apps keep their state in sealed maps",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase10",
       "keep": ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher",
                "core", "registry", "ana", "ben", "cy", "dee", "eve", "fay"],
       "minutes": 240, "minutes_per_task": 30, "attempts": 2, "meta_model": "opus",
       "meta_every": 30, "max_parallel": 8, "batch_cap": 4,
       "agents": [
           {"name": "collections", "roles": ["collections"], "package": "collections", "model": "opus"},
           {"name": "text", "roles": ["text"], "package": "text", "model": "sonnet"},
           {"name": "parse", "roles": ["parse"], "package": "parse", "model": "sonnet"},
           {"name": "json", "roles": ["json"], "package": "json", "model": "opus"},
           {"name": "csv", "roles": ["csv"], "package": "csv", "model": "sonnet"},
           {"name": "convert", "roles": ["convert"], "package": "convert", "model": "sonnet"},
           {"name": "ui", "roles": ["ui"], "package": "ui", "model": "sonnet"},
           {"name": "jsonedit", "roles": ["jsonedit"], "package": "jsonedit", "model": "sonnet"},
           {"name": "csvedit", "roles": ["csvedit"], "package": "csvedit", "model": "sonnet"},
           {"name": "launcher", "roles": ["launcher"], "package": "launcher", "model": "sonnet"},
           {"name": "ana", "roles": ["contributor"], "model": "sonnet"},
           {"name": "ben", "roles": ["contributor"], "model": "sonnet"},
           {"name": "cy", "roles": ["contributor"], "model": "sonnet"},
           {"name": "dee", "roles": ["contributor"], "model": "sonnet"},
           {"name": "eve", "roles": ["contributor"], "model": "sonnet"},
           {"name": "fay", "roles": ["contributor"], "model": "sonnet"}],
       "tasks": tasks, "disruptions": disruptions, "phases": [{"name": "phase 11", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
import sys
print(f"{len(tasks)} tasks, {len(disruptions)} disruptions", file=sys.stderr)
