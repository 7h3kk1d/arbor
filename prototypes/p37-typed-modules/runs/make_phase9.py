"""Phase 9: a standard library and the applications on it, about 160 tasks.

Packages and the shared types their foundation tasks fix (contract first, so
dependent packages can start in parallel; everything else is the maintainers'):

  collections  balanced-tree Map and Set, Heap, Queue, list helpers
  text         strings
  parse        parser combinators: Result, Parser
  json         the Json type, parser, printers, paths
  csv          the Table type, parser, printer, column operations
  convert      csv <-> json
  ui           table, tree view, text area, toolbar widgets
  jsonedit     a JSON editor app
  csvedit      a CSV editor app
  launcher     both editors in its menu

Run: python3 runs/make_phase9.py > runs/phase9.json
"""
import json

P = "{parties}"


def graft(pkg):
    return f"p37 graft deps/{pkg} {P}/{pkg}@vN"


def contrib(tid, pkg, title, what, after, test=None):
    test = test or "its own test term"
    return {"id": tid, "role": "contributor", "package": pkg, "after": after,
            "title": f"{pkg}: {title}",
            "body": (f"In {pkg} (your clone of it): {what} Read {pkg}/ first and follow what is there. "
                     f"Add {test} at {pkg}/test/NAMEWorks (one test term per function; no test hard-codes how "
                     f"many items something has or where one sits). Every test passes. Propose it.")}


tasks = []

# ---------------------------------------------------------------- collections
tasks.append({"id": "COL0", "role": "collections", "package": "collections", "title": "collections: the Map",
  "body": ("collections is the standard library's data structures. Fix the shape everyone builds on: "
           "in collections/map/, a balanced (AVL) tree, `type Tree k v = Leaf | Node (Tree k v) k v (Tree k v) Int` "
           "(left, key, value, right, height), and `type alias Map k v = {cmp: k -> k -> Int, root: Tree k v}` where "
           "cmp returns a negative, zero or positive Int. Write collections/compare/int and collections/compare/text "
           "(comparators), and collections/map/empty, insert, get (returning a Maybe: declare "
           "`type Maybe a = Nothing | Just a` in collections/Maybe), keeping the tree balanced. Tests, including one "
           "that inserts 200 keys in order and checks the height stays small. Release.")})
col = [
  ("remove", "collections/map/remove (keeps the tree balanced)"),
  ("member", "collections/map/member"),
  ("size", "collections/map/size"),
  ("fromList", "collections/map/fromList (a comparator and a list of {key, value})"),
  ("toList", "collections/map/toList (in key order, as {key, value} records)"),
  ("keys", "collections/map/keys and collections/map/values (in key order)"),
  ("fold", "collections/map/fold (in key order)"),
  ("mapValues", "collections/map/mapValues (a function on each value)"),
  ("filter", "collections/map/filter (a predicate on key and value)"),
  ("union", "collections/map/union (the left map's value wins)"),
  ("update", "collections/map/update (a function from Maybe v to Maybe v: insert, change or remove)"),
  ("minmax", "collections/map/min and collections/map/max (the smallest and largest entry, as a Maybe)"),
  ("balanced", "collections/map/isBalanced (checks the AVL invariant and stored heights) and a property test that random inserts and removes keep it"),
  ("setCore", "collections/set/: `type alias Set a = Map a {}`, with empty, insert, member, remove, size, toList"),
  ("setOps", "collections/set/union, intersect and difference"),
  ("setFromList", "collections/set/fromList"),
  ("heap", "collections/heap/: a leftist min-heap with a comparator: empty, insert, peek (a Maybe), pop (a Maybe of {value, rest})"),
  ("heapSort", "collections/heap/sort (heap sort of a list with a comparator)"),
  ("queue", "collections/queue/: a two-list FIFO queue: empty, push, pop (a Maybe of {value, rest}), size"),
  ("sortBy", "collections/list/sortBy (a stable merge sort with a comparator)"),
  ("groupBy", "collections/list/groupBy (a key function: a Map from key to the items with it, in order)"),
  ("uniq", "collections/list/uniq (keeps the first of equal items, with a comparator)"),
  ("range", "collections/list/range (from, to: the Ints in [from, to))"),
  ("zip", "collections/list/zip and collections/list/unzip"),
  ("takeDrop", "collections/list/take, drop and splitAt"),
  ("partition", "collections/list/partition and collections/list/find (a Maybe)"),
  ("indexOf", "collections/list/indexOf (a Maybe Int, with an equality function) and collections/list/nth (a Maybe)"),
]
for i, (n, what) in enumerate(col, 1):
    tasks.append(contrib(f"COL{i:02d}", "collections", n, f"write {what}.", ["COL0"]))

# ---------------------------------------------------------------- text
tasks.append({"id": "TXT0", "role": "text", "package": "text", "title": "text: the basics",
  "body": ("text is the standard library's strings (bytes, as the built-ins: #length, #slice, #code, #fromCode). "
           "Write text/isDigit, text/isAlpha, text/isSpace (each on a byte code, an Int), text/chars (a text as its "
           "one-byte texts), text/join (a separator and a list) and text/concat. Tests. Release.")})
txt = [
  ("split", "text/split sep s (the pieces between separators; an empty separator gives the bytes; keeps empty pieces)"),
  ("trim", "text/trim, text/trimStart and text/trimEnd (spaces, tabs, newlines)"),
  ("startsWith", "text/startsWith and text/endsWith (a prefix or suffix and a text)"),
  ("contains", "text/contains (a needle and a text)"),
  ("indexOf", "text/indexOf (a needle and a text: a Maybe Int; declare nothing new, use collections' Maybe: " + graft("collections") + ")"),
  ("replace", "text/replace (every occurrence: from, to, text)"),
  ("pad", "text/padLeft and text/padRight (a width, a fill text, a text)"),
  ("repeat", "text/repeat (n copies)"),
  ("case", "text/toUpper and text/toLower (ASCII)"),
  ("parseInt", "text/parseInt (an optional sign and digits: a record {ok: Bool, value: Int})"),
  ("showFixed", "text/showFixed (a Float shown with n decimals, rounded half to even)"),
  ("lines", "text/lines (splits on \\n, dropping a \\r before it) and text/words (on runs of spaces)"),
  ("reverse", "text/reverse"),
  ("escape", "text/escape and text/unescape (\\\" \\\\ \\n \\t \\r as JSON writes them)"),
  ("compare", "text/compareIgnoreCase and text/equalsIgnoreCase"),
  ("count", "text/count (occurrences of a needle)"),
  ("between", "text/between (the text between two markers, as a Maybe; use collections' Maybe: " + graft("collections") + ")"),
  ("truncate", "text/truncate (to n bytes, ending with … when cut)"),
  ("isBlank", "text/isBlank and text/isNumeric"),
  ("wrap", "text/wrap (word-wrap to a width: a list of lines)"),
]
for i, (n, what) in enumerate(txt, 1):
    tasks.append(contrib(f"TXT{i:02d}", "text", n, f"write {what}.", ["TXT0"]))

# ---------------------------------------------------------------- parse
tasks.append({"id": "PAR0", "role": "parse", "package": "parse", "title": "parse: Result and Parser",
  "body": ("parse is the standard library's parser combinators. Fix the shape: in parse/, "
           "`type Result a = Ok a Int | Err Text Int` (a value and the next position, or a message and where it "
           "failed) and `type alias Parser a = Text -> Int -> Result a`. Write parse/run (a parser and a text: the "
           "Result of parsing it all from 0, an Err if input is left over), parse/succeed, parse/fail, parse/map, "
           "parse/andThen, parse/satisfy (a predicate on a byte code). Tests. Release.")})
par = [
  ("char", "parse/char (one given byte) and parse/anyChar"),
  ("string", "parse/string (a given text)"),
  ("oneOf", "parse/oneOf (a list of parsers: the first that succeeds; the furthest error otherwise)"),
  ("many", "parse/many and parse/many1"),
  ("sepBy", "parse/sepBy and parse/sepBy1 (items and a separator parser)"),
  ("between", "parse/between (open, close, inner)"),
  ("optional", "parse/optional (a parser: a Maybe; use collections' Maybe: " + graft("collections") + ")"),
  ("spaces", "parse/spaces (zero or more spaces, tabs, newlines) and parse/token (a parser then spaces)"),
  ("int", "parse/int (an optional minus sign and digits, as an Int)"),
  ("float", "parse/float (JSON's number syntax, as a Float: #parseFloat reads the text)"),
  ("quoted", "parse/quoted (a double-quoted text with JSON's escapes \\\" \\\\ \\/ \\n \\t \\r \\b \\f, and \\uXXXX for codes below 128)"),
  ("end", "parse/end (succeeds only at the end of the text)"),
  ("lazy", "parse/lazy (a function from {} to a parser, so a grammar can refer to itself) and an example of a recursive grammar in its test"),
  ("lineCol", "parse/lineCol (a text and a position: {line, col}, both from 1) and parse/explain (a Result shown as \"line L, col C: message\")"),
  ("label", "parse/label (replaces a parser's error message: \"expected NAME\")"),
]
for i, (n, what) in enumerate(par, 1):
    tasks.append(contrib(f"PAR{i:02d}", "parse", n, f"write {what}.", ["PAR0"]))

# ---------------------------------------------------------------- json
tasks.append({"id": "JSN0", "role": "json", "package": "json", "after": ["PAR0", "TXT0"], "title": "json: the type and a printer",
  "body": ("json is JSON. Graft its libraries: " + graft("parse") + " and " + graft("text") + " (the latest releases). "
           "Fix the shape: `type Json = JNull | JBool Bool | JNum Float | JStr Text | JArr [Json] | JObj [{key: Text, value: Json}]` "
           "in json/Json (an object keeps its keys in order). Write json/print (compact; strings escaped; numbers "
           "with #showFloat, but whole numbers without .0). Tests. Release.")})
jsn = [
  ("literals", "json/parse for null, true and false (json/parse: a Text to a parse Result of Json; build on parse's combinators)"),
  ("numbers", "numbers in json/parse"),
  ("strings", "strings in json/parse (with escapes)"),
  ("arrays", "arrays in json/parse (nested values: a grammar that refers to itself, with parse/lazy or let rec … and …)"),
  ("objects", "objects in json/parse"),
  ("whitespace", "whitespace anywhere JSON allows it in json/parse"),
  ("errors", "error messages in json/parse that say what was expected and where (line and column)"),
  ("roundTrip", "a property test: printing then parsing gives the same Json, on generated values"),
  ("pretty", "json/pretty (an indent width: one key or item per line)"),
  ("get", "json/get (a path, a list of `type Step = Key Text | Index Int`, declared in json/Step, and a Json: a Maybe Json)"),
  ("set", "json/set (a path and a value: the Json with it set, creating objects along the way)"),
  ("delete", "json/delete (a path)"),
  ("merge", "json/merge (two objects, deeply; the right wins)"),
  ("equal", "json/equal (objects compare without key order)"),
  ("keys", "json/keys and json/paths (every path to a scalar)"),
  ("stats", "json/stats (counts of each kind of value, and the depth)"),
  ("query", "json/findAll (every value under a given key, anywhere)"),
]
for i, (n, what) in enumerate(jsn, 1):
    tasks.append(contrib(f"JSN{i:02d}", "json", n, f"write {what}.", ["JSN0"]))

# ---------------------------------------------------------------- csv
tasks.append({"id": "CSV0", "role": "csv", "package": "csv", "after": ["PAR0", "TXT0"], "title": "csv: the Table and a printer",
  "body": ("csv is CSV. Graft its libraries: " + graft("parse") + " and " + graft("text") + ". Fix the shape: "
           "`type alias Table = {header: [Text], rows: [[Text]]}` in csv/Table. Write csv/print (commas, \\n line "
           "endings, quoting fields that hold a comma, a quote or a newline, with quotes doubled). Tests. Release.")})
csv = [
  ("parseSimple", "csv/parse for unquoted fields (a Text to a parse Result of Table; the first line is the header)"),
  ("quoted", "quoted fields in csv/parse (commas and newlines inside quotes, doubled quotes)"),
  ("crlf", "\\r\\n line endings and a final newline in csv/parse"),
  ("noHeader", "csv/parseRows (no header: every line a row)"),
  ("column", "csv/column (a header name: the column's values, as a Maybe)"),
  ("sortBy", "csv/sortBy (a header name and whether numeric: rows sorted, stable)"),
  ("filter", "csv/filter (a header name and a predicate on the field)"),
  ("addColumn", "csv/addColumn and csv/removeColumn"),
  ("numbers", "csv/numbers (a header name: the column as Floats, or which rows are not numbers)"),
  ("stats", "csv/stats (a numeric column's count, sum, mean, min, max)"),
  ("roundTrip", "a property test: printing then parsing gives the same Table"),
  ("ragged", "csv/check (rows with a different number of fields than the header, with their line numbers)"),
]
for i, (n, what) in enumerate(csv, 1):
    tasks.append(contrib(f"CSV{i:02d}", "csv", n, f"write {what}.", ["CSV0"]))

# ---------------------------------------------------------------- convert
tasks.append({"id": "CNV0", "role": "convert", "package": "convert", "after": ["JSN0", "CSV0"], "title": "convert: csv to json",
  "body": ("convert turns tables into JSON and back. Graft " + graft("json") + " and " + graft("csv") + ". Write "
           "convert/toJson (a Table to an array of objects, one per row, keys from the header, every value a string). "
           "Tests. Release.")})
cnv = [
  ("infer", "convert/toJsonTyped (numbers, true, false and empty fields become JNum, JBool and JNull)"),
  ("fromJson", "convert/fromJson (an array of flat objects to a Table: the header is every key, in first-seen order; a Maybe)"),
  ("flatten", "convert/flatten (nested objects to dotted keys, a.b.c) and convert/unflatten"),
  ("roundTrip", "a property test: a Table to JSON and back is the same Table"),
]
for i, (n, what) in enumerate(cnv, 1):
    tasks.append(contrib(f"CNV{i:02d}", "convert", n, f"write {what}.", ["CNV0"]))

# ---------------------------------------------------------------- ui
ui = [
  ("UI1", "ui", "a table widget", "ui/table ({tip: Text, header: [Text], rows: [[Text]], onCell: Int -> Int -> msg}): a grid whose cells send their row and column when clicked"),
  ("UI2", "ui", "a tree view", "ui/treeView: a generic tree, `type TreeNode = TreeNode Text [TreeNode]` in ui/TreeNode, shown indented, each node sending its path (a list of Int) when clicked"),
  ("UI3", "ui", "a text area", "ui/textArea (a tooltip, rows, the text, a message taking the new text)"),
  ("UI4", "ui", "a toolbar", "ui/toolbar (a list of {label: Text, msg: msg})"),
  ("UI5", "ui", "a status bar", "ui/statusBar (a list of texts, shown in one line)"),
  ("UI6", "ui", "a split pane", "ui/split (two Node msg side by side, with a width ratio in percent)"),
]
for tid, pkg, title, what in ui:
    tasks.append({"id": tid, "role": "contributor", "package": "ui", "title": f"ui: {title}",
                  "body": (f"In ui (your clone of it): {what}. Read ui/ first and follow its widgets. "
                           f"A test term ui/test/NAMEWorks. Every test passes. Propose it.")})

# ---------------------------------------------------------------- jsonedit
tasks.append({"id": "JED0", "role": "jsonedit", "package": "jsonedit", "after": ["JSN05", "UI2", "UI3"], "title": "jsonedit: the app",
  "body": ("jsonedit is a JSON editor. Graft " + graft("json") + ", " + graft("ui") + " and the host: "
           "p37 graft deps/host {parties}/registry@vN. Build jsonedit/app (init, update, view, subs): a raw text "
           "pane (ui/textArea) whose text is parsed on every change, showing the parse error with its line and "
           "column, and a tree (ui/treeView) of the parsed document. A scripted-run test that types a document and "
           "checks the tree. Release.")})
jed = [
  ("select", "selecting a node in the tree shows its path and value"),
  ("editScalar", "editing the selected scalar value (a text field: parsed as JSON, so 3, \"a\", true all work)"),
  ("addKey", "adding a key to the selected object"),
  ("addItem", "appending an item to the selected array"),
  ("delete", "deleting the selected node"),
  ("pretty", "a toolbar with Pretty (rewrites the raw text with json/pretty) and Compact"),
  ("undo", "undo and redo of edits (a history of documents)"),
  ("search", "searching keys: the paths whose key contains a text"),
  ("stats", "a status bar with the document's stats (json/stats)"),
  ("events", "events in the model for achievements (\"parsed\", \"edited\", \"pretty\")"),
]
for i, (n, what) in enumerate(jed, 1):
    tasks.append(contrib(f"JED{i:02d}", "jsonedit", n, f"add {what}, with a scripted-run test.", ["JED0"]))

# ---------------------------------------------------------------- csvedit
tasks.append({"id": "CED0", "role": "csvedit", "package": "csvedit", "after": ["CSV02", "UI1", "UI3"], "title": "csvedit: the app",
  "body": ("csvedit is a CSV editor. Graft " + graft("csv") + ", " + graft("ui") + " and the host: "
           "p37 graft deps/host {parties}/registry@vN. Build csvedit/app (init, update, view, subs): a raw text "
           "pane (ui/textArea) parsed on every change, showing errors, and a grid (ui/table) of the table. A "
           "scripted-run test that types a table and checks the grid. Release.")})
ced = [
  ("editCell", "editing a cell (click it, type, the raw text follows)"),
  ("addRow", "adding a row and deleting the selected row"),
  ("addColumn", "adding and removing a column"),
  ("sort", "sorting by a column when its header is clicked (numeric when the column is)"),
  ("filter", "a filter box: rows whose field in the chosen column contains a text"),
  ("stats", "a status bar with the stats of the selected numeric column (csv/stats)"),
  ("export", "exporting the table as JSON text (graft convert: " + graft("convert") + ")"),
  ("undo", "undo and redo"),
  ("check", "highlighting ragged rows (csv/check)"),
  ("events", "events in the model for achievements (\"parsed\", \"edited\", \"sorted\")"),
]
for i, (n, what) in enumerate(ced, 1):
    tasks.append(contrib(f"CED{i:02d}", "csvedit", n, f"add {what}, with a scripted-run test.", ["CED0"]))

# ---------------------------------------------------------------- launcher
tasks.append({"id": "LCH1", "role": "launcher", "package": "launcher", "after": ["JED0", "CED0"], "title": "launcher: the editors",
  "body": ("Add jsonedit and csvedit to the launcher's menu, each shown with deps/host/mapNode like the games: "
           + graft("jsonedit") + " and " + graft("csvedit") + ". Achievements for their events. Scripted-run tests "
           "that open each editor and edit something. No marks. Release.")})

# ---------------------------------------------------------------- the release train
train = [("T1", "collections", []), ("T2", "text", ["T1"]), ("T3", "parse", ["T1", "T2"]),
         ("T4", "json", ["T3"]), ("T5", "csv", ["T3"]), ("T6", "convert", ["T4", "T5"]),
         ("T7", "ui", ["T1"]), ("T8", "jsonedit", ["T4", "T7"]), ("T9", "csvedit", ["T5", "T6", "T7"]),
         ("T10", "launcher", ["T8", "T9", "LCH1"])]
done_all = {p: [t["id"] for t in tasks if t.get("package") == p] for p in
            ["collections", "text", "parse", "json", "csv", "convert", "ui", "jsonedit", "csvedit", "launcher"]}
for tid, pkg, after in train:
    tasks.append({"id": tid, "role": pkg, "package": pkg, "after": after + done_all[pkg], "title": f"{pkg}: release train",
                  "body": ("Bring the package up to date: p37 status lists each dependency and says when one is behind, "
                           "with what differs. Move what is behind, fix what breaks, keep every test passing and no "
                           f"marks, release (or p37 board done {tid} --no-change 'WHY').")})

# ---------------------------------------------------------------- disruptions
disruptions = [
  {"id": "map-redblack", "when_done": "COL15",
   "task": {"id": "D1", "role": "collections", "package": "collections", "title": "collections: Map becomes a red-black tree",
            "body": ("Change collections' Map to a red-black tree behind the same functions (Tree's shape changes: "
                     "colours instead of heights). Run p37 dependents collections/map first and say in board done who "
                     "uses Tree directly. Keep every test passing (isBalanced checks the red-black rules now). Release.")}},
  {"id": "parse-errors", "when_done": "JSN05",
   "task": {"id": "D2", "role": "parse", "package": "parse", "title": "parse: errors become records",
            "body": ("Breaking change: Err carries `{message: Text, expected: [Text]}` instead of a Text, so a parser "
                     "can say everything it expected at a position. Change parse/ and its tests. Run p37 dependents "
                     "parse first and say in board done who will have to change. Release.")}},
  {"id": "split-empty", "when_done": "TXT10",
   "task": {"id": "D3", "role": "text", "package": "text", "title": "text: split drops empty pieces",
            "body": ("text/split now drops empty pieces (\"a,,b\" gives [\"a\", \"b\"]); add text/splitKeep for the "
                     "old behaviour. Run p37 dependents text/split first and say who uses it. Release.")}},
  {"id": "csv-quotes", "when_done": "CSV06",
   "task": {"id": "D4", "role": "csv", "package": "csv", "title": "csv: a quoting bug",
            "body": ("csv/print must also quote fields that start or end with a space (spreadsheets trim them "
                     "otherwise). Fix it; tests elsewhere may change. Release.")}},
  {"id": "table-record", "when_done": "UI1",
   "task": {"id": "D5", "role": "ui", "package": "ui", "title": "ui: table takes a selected cell",
            "body": ("ui/table's record gains `selected: {row: Int, col: Int}` (shown highlighted). Run p37 dependents "
                     "ui/table first. Update ui's own uses. Release.")}},
  {"id": "json-objects", "when_done": "JED03",
   "task": {"id": "D6", "role": "json", "package": "json", "title": "json: duplicate keys",
            "body": ("JSON objects must not hold a key twice: json/parse reports a duplicate key as an error, and "
                     "json/set replaces rather than appends. Run p37 dependents json first. Release.")}},
]

cfg = {"name": "phase 9: a standard library and its applications",
       "from": "../../docs/prototypes/p37-typed-modules/runs/phase8",
       "keep": ["core", "ui", "launcher", "registry"],
       "minutes": 300, "minutes_per_task": 30, "attempts": 2, "meta_model": "opus",
       "meta_every": 40, "max_parallel": 8,
       "agents": [
           {"name": "collections", "roles": ["collections"], "package": "collections", "model": "opus"},
           {"name": "text", "roles": ["text"], "package": "text", "model": "sonnet"},
           {"name": "parse", "roles": ["parse"], "package": "parse", "model": "opus"},
           {"name": "json", "roles": ["json"], "package": "json", "model": "opus"},
           {"name": "csv", "roles": ["csv"], "package": "csv", "model": "sonnet"},
           {"name": "convert", "roles": ["convert"], "package": "convert", "model": "sonnet"},
           {"name": "ui", "roles": ["ui"], "package": "ui", "model": "opus"},
           {"name": "jsonedit", "roles": ["jsonedit"], "package": "jsonedit", "model": "sonnet"},
           {"name": "csvedit", "roles": ["csvedit"], "package": "csvedit", "model": "sonnet"},
           {"name": "launcher", "roles": ["launcher"], "package": "launcher", "model": "sonnet"},
           {"name": "ana", "roles": ["contributor"], "model": "sonnet"},
           {"name": "ben", "roles": ["contributor"], "model": "sonnet"},
           {"name": "cy", "roles": ["contributor"], "model": "sonnet"},
           {"name": "dee", "roles": ["contributor"], "model": "sonnet"},
           {"name": "eve", "roles": ["contributor"], "model": "sonnet"},
           {"name": "fay", "roles": ["contributor"], "model": "sonnet"}],
       "tasks": tasks, "disruptions": disruptions, "phases": [{"name": "phase 9", "tasks": None}]}

print(json.dumps(cfg, indent=1, ensure_ascii=False))
import sys
print(f"{len(tasks)} tasks, {len(disruptions)} disruptions", file=sys.stderr)
