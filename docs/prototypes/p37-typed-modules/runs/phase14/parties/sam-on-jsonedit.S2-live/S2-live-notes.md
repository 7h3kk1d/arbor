S2 (Sam, jsonedit): lived in the browser with Sam's config. Screenshots are in sam-on-jsonedit.S2-live/.p37-shots/: 174904-5547 (01 empty, 02 pasted), 174951-6396 (01 search, 02 connect selected, 05 after Undo), 175039-7888 (01 after Add key, 02 after Delete + Pretty), 175414-15975 (storyS2 run).

(1) WHAT HAPPENED

- Opening (174904-5547/01.png): an empty grey box with "JSON text" as its placeholder, then five more boxes and three lines of instructions for a document that is not there yet ("selected value", "new key", "bookmark name", "search", "type a name in new key first, then press Add key", a tree that says "(no document) *"). Sam has to read all of it to find out that the first thing to do is paste. Nothing is styled: labels, help text and data look the same.
- After pasting (174904-5547/02.png): the status is the single word "ok". Sam is scared of breaking the file: "ok" does not say "this is valid JSON". The "selected value" box immediately fills with the WHOLE document on one line, and Apply value is live: one stray Apply replaces the whole config.
- Finding the timeouts: the tree is fully expanded and fits, but Sam does not know to look under service > http and service > db. The search box is BELOW the tree, under "bookmark name", out of sight on a laptop screen. Its results are bare paths ("/service/http/timeouts", "/service/db/pool/timeoutMs") drawn below it, at the very bottom, and the tree does not change at all: nothing is highlighted, nothing is hidden. In 174951-6396/01.png the search and its answer are off-screen.
- Selecting (174951-6396/02.png): the only sign of the selection is " *" after the label ("connect: 5 *"). The page scrolls so the value box is out of view; Sam clicks in the tree at the bottom and has to scroll up to type the value, then down again to see that it changed. The help line "click a node in the tree, edit its JSON value here, then press Apply value to replace that node (strings need quotes)" is always there, long, and is the only label the value box has.
- Changing values worked (connect 10, read 60, timeoutMs 5000), and recent edits names each one ("set /service/http/timeouts/connect = 10"). Good, but the list is at the very bottom.
- Undo (174951-6396/05.png): the button says only "Undo"; Sam cannot see that it will undo "timeoutMs = 5000" before pressing it. Afterwards "undo" is logged as if it were an edit. Undo is strictly last-first: had Sam regretted the read change after adding retries, they would have to throw away the retries work to get it back.
- Adding retries (175039-7888/01.png): Add key adds "retries: null" and keeps the PARENT (timeouts) selected. Right under the box a line now says "key retries already exists", which reads as an error just after it worked. Sam's next natural move is to type 3 in the value box and press Apply value; that REPLACES THE WHOLE timeouts OBJECT WITH 3: connect and read are gone ({"timeouts": 3}). This is the worst moment of the story: the exact breakage Sam fears, caused by the obvious next step. (Reproduced with p37 use; it is why storyS2 fails on connect/read/timeoutMs.) Doing it right takes a hidden extra step: click "retries: null" in the tree first.
- Deleting deprecated: "Delete selected" did it, and the selection jumped to the root, so the value box holds the whole document again (the same trap as on paste).
- Ending (175039-7888/02.png): Pretty worked and the text pane shows indented JSON, but in a proportional font, and the Pretty button vanished (Sam may think it failed). The status still says "ok". Nothing says how to get the text out; there is no "copy" and the host cannot write the clipboard, so Sam must click in the box, select all, copy, without being told.
- In the way the whole time: the stats line ("objects 7, arrays 1, strings 4, numbers 6, bools 1, nulls 0, depth 5"), the bookmark name box and its button, Collapse, Compact (Sam never needs it), the permanent help line, and the "selected: / = {…whole document…}" line.

(2) WHAT IT SHOULD BE

Layout: two panes. Left, the document as text (monospace, the pane Sam pastes into and copies from). Right, the structure: a "Find" box at the top of the tree, the tree, and under the tree one "selected" panel for the node Sam picked. Above both, one line of status and the toolbar.

- Empty: only the text pane, with its label "Paste your JSON here", and the status "Paste JSON to start". No tree, no edit boxes, no bookmarks, no search until there is a document.
- Pasted: status "valid JSON, 7 objects" (green) or "not valid JSON: line 3, column 12: expected ," (red, beside the text). Nothing is selected, so the selected panel is empty and the value box is not shown: there is no way to overwrite the whole document by accident. (Editing the root stays possible by selecting it, but never by default.)
- Find (title "find a key or value"): typing narrows the tree to the matching nodes and the path down to them, matches highlighted; "2 matches" beside it; clearing it shows everything again. Sam types "timeout" and sees exactly service > http > timeouts (connect, read) and service > db > pool > timeoutMs. The separate list of path buttons goes.
- Selected panel: a heading naming the node as a person reads it, "service › http › timeouts › connect", its value in a box titled "value" with "Apply value" next to it, and the actions that make sense for this node: "Add key here" (objects), "Add item" (arrays), "Delete connect" (the label names what goes). The tree marks the selection with a highlight (the toolkit's selected style), not " *". The help sentence goes; a short hint ("text needs quotes: \"abc\"") appears only when Apply fails, next to the box.
- Add key: the new key box and its value: "key name" and "value" boxes with "Add key". Pressing it adds "retries": 3 in one step, and selects the new key. If Sam only gives a name, the key is added as null AND selected, so the next value typed goes into it, never the parent. "already exists" only shows when it would actually stop the add, i.e. before pressing.
- Delete: selects the parent afterwards (deprecated was under the root: select nothing), never the whole document by default.
- Undo/Redo: labels say what they will do, "Undo: set timeoutMs = 5000", "Redo: …". The change list ("changes", newest first, beside the toolbar or under the selected panel) shows each edit with its own "Revert" so a change regretted later can be undone alone when it does not touch later ones. Undo/Redo themselves are not logged as changes.
- Done: "Pretty" stays visible (disabled-looking or marked current) so Sam sees it took. Status "valid JSON · formatted · select all in the text and copy". Compact moves behind Pretty as a choice ("Format: Pretty | Compact", ui/choice), not two equal buttons.
- Take away: the stats line (or fold it into the status line as a count), bookmarks (hidden behind a "Bookmarks" disclosure, or gone: nobody in S2 or S3 needs them), Collapse buttons (the tree's own disclosure triangles instead), the permanent help, the "selected: / = …" dump.

Shared with S3 (Priya also uses jsonedit: checks amounts are numbers, fixes one value, copies out): everything above helps her too (valid JSON status, find, value box only for a picked node, copy hint). Number vs text matters to her: the tree should show text in quotes and numbers bare (it already does: name: "billing", port: 8080); keep that. I am commenting on S3-live to agree.

(3) CHANGES BY PACKAGE

ui (proposals to the toolkit owner, K-plan):
- ui/theme: the style element; monospace text pane; label/help/data distinguishable; a .selected style for tree rows; error and ok colours.
- ui/field: a labelled input (label above, hint/error under, title = label) replacing textInput's tip-as-only-label. Used for value, key name, find.
- ui/treeView: selection by the selected style (p37 use then shows "(selected)"), an optional "visible" filter (show only paths leading to matches, highlight matches), per-node disclosure instead of external Collapse buttons. Merge treeView and treeViewSel into one.
- ui/split (exists) for the two panes; ui/disclosure for bookmarks if they stay; ui/choice for Pretty/Compact.
- ui/toolbar: a disabled state instead of dropping buttons (Pretty disappearing reads as failure).

jsonedit:
- view: two panes, status line, empty state, selected panel, find above the tree; remove stats, bookmarks (or disclose), Collapse buttons, help line, "selected:" dump.
- update: Add key selects the new key and takes an optional value; Delete selects the parent; paste/Pretty/Compact keep the selection by path when it still exists and otherwise select nothing (not the root); Undo/Redo labelled with what they do and not logged; per-change Revert.
- search: filter the tree (collapse/mark already exist; add a "visible paths" step).
- status: "valid JSON" / "not valid JSON: line L, column C: …" wording; copy hint.

json: nothing needed (parse, print, layout are right). host: no clipboard: copy stays "select all and copy"; noting it here rather than faking a Copy button.

Journey check: jsonedit/qa/storyS2 (proposed with this task). It fails now on: find not narrowing the tree, Add key not selecting the new key (and so Apply value wiping timeouts), "valid JSON" wording, and bookmark/help still shown.
