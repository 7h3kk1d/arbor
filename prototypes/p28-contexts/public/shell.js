// p28's side of the window manager, in plain JS: the kinds of windows we draw,
// the starting layout, one container type of our own (compare), and palette
// commands. Everything inside the windows is drawn by the OCaml app (p28.js).
//
// Payloads are partial addresses: a container's payload ({tree, at, level,
// against}) is the default for everything inside it; a window's payload pins
// what it sets itself. A settings panel (view "context") edits the container
// it sits in.
;(() => {
  const { core, addTarget, focusTo } = CwmElement

  // payloads are addresses: a term is (tree, path), a view is its name
  const term = (tree, path) => core.makeLeaf(path.at(-1), 'p28/term', { tree, path })
  const view = (name) => core.makeLeaf(name, 'p28/view', { view: name })

  // explorer docked left, the settings panel for everything docked at the
  // bottom; terms and views in a scrolling strip of columns (niri-style)
  function initialDoc() {
    const root = core.makeContainer('', 'dock')
    const doc = { root: root.id, nodes: { [root.id]: root } }
    core.addChild(doc, root.id, view('explorer'), { meta: { dock: { side: 'left', collapsed: false } } })
    core.addChild(doc, root.id, view('context'), { meta: { dock: { side: 'bottom', collapsed: false } } })
    const strip = core.makeContainer('', 'scroll')
    core.addChild(doc, root.id, strip, { meta: { dock: { side: 'main', collapsed: false } } })
    for (const leaf of [term('unison', ['main']), view('timeline')]) {
      const col = core.makeContainer('', 'tabs')
      core.addChild(doc, strip.id, col, { meta: { scroll: { width: 0.5 } } })
      core.addChild(doc, col.id, leaf)
    }
    return doc
  }

  // Compare: two windows side by side under a header we fill (the trees it
  // compares). A pure layout: the workspace draws the frames.
  const compare = {
    id: 'compare',
    label: 'Compare',
    icon: '⇹',
    blurb: 'The same name in two trees, side by side',
    regions: ['header'],
    layout(c, { w, h }) {
      const head = 34
      const half = (w - 6) / 2
      return [
        { region: 'header', x: 0, y: 0, w, h: head - 4 },
        ...c.slots.map((s, i) =>
          i < 2 ? { slotId: s.id, x: i * (half + 6), y: head, w: half, h: h - head } : { slotId: s.id, x: 0, y: 0, w: 0, h: 0, hidden: true },
        ),
      ]
    },
  }

  const VIEWS = ['explorer', 'timeline', 'tree', 'graph', 'compare', 'inspector']

  document.addEventListener('cwm-connect', (e) => {
    const ws = e.detail
    ws.configure({ doc: initialDoc(), views: ['tabs', 'split', 'scroll', 'dock'], keyboard: 'window' })
    // two editors on one term both edit the same draft: a term may be mirrored
    ws.registerKind({ id: 'p28/term', label: 'Term', icon: 'λ', mirrorable: true })
    // views keep their state globally in the model: one of each
    ws.registerKind({ id: 'p28/view', label: 'View', icon: '◫' })
    // a diff of two addresses: read-only, fixed by what it compares
    ws.registerKind({ id: 'p28/diff', label: 'Diff', icon: '±' })
    ws.registerView(compare)
    ws.registerCommands({
      id: 'p28',
      items(ctx) {
        const items = VIEWS.map((v) => ({
          id: 'p28-open-' + v,
          title: 'Open ' + v,
          group: 'p28',
          run: () => ws.open('p28/view', { view: v }, { title: v }),
        }))
        items.push({
          id: 'p28-add-context',
          title: 'Add a settings panel to this container',
          group: 'p28',
          keywords: ['context', 'level', 'commit', 'scope', 'settings'],
          // a panel sets tree / commit / level for everything in its container
          run: () => {
            const t = addTarget(ctx)
            let sid = null
            ctx.ws.act((d) => {
              sid = core.addChild(d, t.container.id, view('context'), { meta: t.meta, index: t.index, parentView: t.view })
            })
            if (sid) focusTo(ctx.ws, [...t.path, sid])
          },
        })
        items.push({
          id: 'p28-reset-layout',
          title: 'Reset layout',
          group: 'p28',
          keywords: ['start over', 'default', 'fresh'],
          hint: '⌘Z undoes',
          // replaces the whole layout as one undoable step (and saves it)
          run: () => (ws.doc = initialDoc()),
        })
        const n = ctx.node
        if (n.type === 'leaf' && n.content.kind === 'p28/term' && n.content.data.tree) {
          const { tree, path } = n.content.data
          items.unshift({
            id: 'p28-compare',
            title: `Compare “${path.join('/')}” across trees`,
            group: 'p28',
            keywords: ['diff', 'side by side'],
            run: () => {
              // one undo step: the container, its payload (which trees), and its two sides
              const t = addTarget(ctx)
              let sid = null
              ctx.ws.act((d) => {
                const c = core.makeContainer('', 'compare')
                c.data = { a: tree, b: tree === 'git' ? 'unison' : 'git' }
                sid = core.addChild(d, t.container.id, c, { meta: t.meta, index: t.index, parentView: t.view })
                // the sides carry only the path: the tree comes from the container
                for (let i = 0; i < 2; i++) core.addChild(d, c.id, core.makeLeaf(path.at(-1), 'p28/term', { path }))
              })
              if (sid) focusTo(ctx.ws, [...t.path, sid])
            },
          })
        }
        return items
      },
    })
  })
})()
