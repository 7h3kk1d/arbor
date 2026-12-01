K-plan: the ui toolkit, from S1 (Maya, csvedit), S2 (Sam, jsonedit), S3 (Priya, csvedit -> jsonedit).

WHAT ALL THREE FOUND: every box is labelled only by a tip/placeholder; nothing is styled, so labels, hints and data look alike; selection is shown by echo lines ("selected: ...", " *", "▶ ") instead of a highlight; the first screen shows every tool at once; the status says too little ("ok"). No clipboard in the host: copy stays a hint ("select all in the text and copy"), never a fake Copy button.

SHARED WIDGETS (two or more stories need them; built now, in ui, shown in play/kit/app, each with a browser usage check under qa/, all 8 qa checks pass with p37 qa --browser):
- ui/theme : Node msg. The one style element; put it first in the app's outer ui/column. It makes that element the page (white, padded, one font) and styles every class below. No widget sets colours inline.
- ui/Tone = Neutral | Good | Bad, and ui/status tone text: the one status line at the top ("5 rows, 4 columns" Good, "not valid JSON: line 3, column 12: ..." Bad, "Paste CSV to start" Neutral). qa/statusSaysWhere.
- ui/field {label, hint, error, value, lines, onInput}: a labelled box. label above (and its title, so p37 use types into it by that name); hint muted under it ("" for none); error red under it instead of the hint (an error belonging to one box goes here, not in the status). lines 1 = one-line box; lines > 1 = monospace text area that tall (the pasted CSV/JSON pane). Use for every box: S1 CSV text, find, value; S2 JSON text, find, value, key name; S3 CSV text, value. qa/fieldLabelHintError.
- ui/table {header, rows: [{id, cells}], selected: {row, col}, onHeader: Int -> msg, onCell: Int -> Int -> msg}: REBUILT. Header and cells in one table (they line up: BUG-80 goes), every header and cell is a button. A row carries its own id, so a found/sorted table reports the original row (onCell id col). selected.row -1 chooses a column (its header is marked), a cell marks the cell and its column's header; col -1 is nothing. Marked = class "selected": highlighted, "(selected)" in p37 use. The "selected: row N, col" line is gone; the tip is gone. Sort marks (▲/▼) are the app's, in the header text. S1 and S3. qa/tableChooses.
- ui/panel title body: a boxed section with a heading naming what the person chose ("Doe, Jane · city", "service › http › timeouts › connect"), holding that thing's value box and actions. S1's choice panel, S2/S3's selected-node panel.
- ui/disclosure {label, shown, toggle, body}: a button (theme draws ▸/▾) that shows body only while shown. For occasional tools (S1 "More: add row or column", S3's tool groups). qa/disclosureShowsWhenWanted.
- ui/tree {root, selected, onSelect}: one tree widget (replaces ui/treeView and ui/treeViewSel): the chosen node's label is highlighted (class selected), no " *" or "▶ ". S2 and S3. qa/treePicksOne.

ONE STORY'S TO BUILD (extend these widgets, propose to K-plan):
- S2 (sam): find narrowing the tree: add to ui/tree an optional shown/matched pair (shown: [Int] -> Bool, matched: [Int] -> Bool), paths stay the original ones; per-node folding in ui/tree if wanted (labels must differ: not a row of identical "▸" buttons); ui/choice for "Format: Pretty | Compact" (a row of options, the current one marked selected, replacing the vanishing-button problem; no host "disabled", so the current option is marked, not greyed); array items labelled by content is jsonedit's (it builds the TreeNode labels).
- S1 (maya): nothing beyond the shared set: find, the column panel, Spell all, Sort A to Z, Keep only these are csvedit/csv work built from ui/field, ui/table, ui/panel, ui/disclosure, ui/button.
- S3 (priya): nothing beyond the shared set (Open in JSON editor is csvedit + deps/host/mapNode).
- Undo/Redo labels ("Undo: set timeoutMs = 5000") are the apps' text on an ordinary ui/button or ui/toolbar.

WHAT GOES (apps move off them during S1/S2/S3-build; K-tidy removes what nothing uses):
- ui/textInput, ui/textArea (tip as the only label) -> ui/field.
- ui/treeView, ui/treeViewSel ("▶ " marker) -> ui/tree.
- ui/tabs's "selected: LABEL" echo line: csvedit drops its tabs (find + column panel replace Filter by / Group by); launcher still uses tabs (v20), so the echo goes in K-tidy with launcher's checks moved to "(selected)" (the theme already highlights the selected tab).
- csvedit/gridBox and its padding (ui/table aligns now); the stats lines; "select a cell first"; Pick row; bookmark box: apps' own, they go in the story builds.
- tips: new widgets take none. ui/button/ui/column/ui/text keep their tip argument for now (many users); K-tidy decides.

COMPATIBILITY: ui/table changed its argument (only csvedit/gridBox uses it, at v22; S1-build replaces gridBox). Everything else is new; no other widget changed, so apps on v20-v23 keep working when they move up, except gridBox.

RULES FOR PROPOSALS TO UI: name it for what it is; data and messages as arguments; a comment saying when to use it instead of another; shown in play/kit/app; a qa check that passes with p37 qa --browser; styled only through ui/theme classes (class "selected" for anything chosen). Note for checks: p37 use's click matches labels ignoring case and takes the first, so "Portland"/"portland" need "#2" or a narrower screen.
