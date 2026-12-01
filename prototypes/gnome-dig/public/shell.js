// p30's side of the window manager, in plain JS: the kinds of windows we draw,
// the starting layout, one container type of our own (compare), and palette
// commands. Everything inside the windows is drawn by the OCaml app (p37.js).
//
// Payloads are partial addresses: a container's payload ({tree, at, level,
// against}) is the default for everything inside it; a window's payload pins
// what it sets itself. A settings panel (view "context") edits the container
// it sits in.
;(() => {
  const { core, addTarget, focusTo } = CwmElement

  // payloads are addresses: a term is (tree, path), a view is its name
  const term = (tree, path) => core.makeLeaf(path.join('/'), 'p37/term', { tree, path })
  const view = (name) => core.makeLeaf(name, 'p37/view', { view: name })

  // A settings panel is one line, docked above what it sets.
  const PANEL = { side: 'top', collapsed: false, size: 66 }

  // Three parties side by side, one column each: the app and a teammate (each
  // a dock: its explorer on the left, its terms and timeline as tabs) and
  // the registry. A column's payload sets its tree, so everything inside it
  // looks at that party; the settings line on top sets the rest.
  function initialDoc() {
    const root = core.makeContainer('Workspace', 'dock')
    const doc = { root: root.id, nodes: { [root.id]: root } }
    core.addChild(doc, root.id, view('context'), { meta: { dock: PANEL } })
    const strip = core.makeContainer('Parties', 'scroll')
    core.addChild(doc, root.id, strip, { meta: { dock: { side: 'main', collapsed: false } } })
    for (const [name, tree, first] of [['App', 'app', window.PARTY ? ['dig', 'play'] : ['pages', 'post']], ['Teammate', 'mate', ['config', 'postsPerPage']]]) {
      const col = core.makeContainer(name, 'dock')
      col.data = { tree }
      core.addChild(doc, strip.id, col, { meta: { scroll: { width: 0.42 } } })
      core.addChild(doc, col.id, view('explorer'), { meta: { dock: { side: 'left', collapsed: false } } })
      const tabs = core.makeContainer(name + ' terms', 'tabs')
      core.addChild(doc, col.id, tabs, { meta: { dock: { side: 'main', collapsed: false } } })
      core.addChild(doc, tabs.id, term(tree, first))
      core.addChild(doc, tabs.id, view('tests'))
      if (tree === 'app') core.addChild(doc, tabs.id, view('play'))
      core.addChild(doc, tabs.id, view('timeline'))
    }
    // the registry is a tree too: its column looks at it, as packages or as
    // a tree (each view switches to the other)
    const reg = core.makeContainer('Registry', 'tabs')
    reg.data = { tree: 'registry' }
    core.addChild(doc, strip.id, reg, { meta: { scroll: { width: 0.3 } } })
    core.addChild(doc, reg.id, view('registry'))
    return doc
  }

  /**
   * Give a container its own settings: a panel docked on top of it. A dock
   * gets the panel directly; anything else is wrapped in a named dock (its
   * scope), so the panel never becomes a tab hiding what it controls.
   */
  function addPanel(ctx) {
    const c = ctx.container
    const path = ctx.containerPath
    let panelPath = null
    ctx.ws.act((d) => {
      if (ctx.view === 'dock') {
        const sid = core.addChild(d, c.id, view('context'), { meta: { dock: PANEL } })
        panelPath = [...path, sid]
        return
      }
      const name = core.displayTitle(d, c.id) + ' settings'
      if (!path.length) {
        // the root: a new dock becomes the root
        const scope = core.makeContainer(name, 'dock')
        d.nodes[scope.id] = scope
        scope.slots.push({ id: core.newId('s'), nodeId: c.id, meta: { dock: { side: 'main', collapsed: false } }, view: ctx.view })
        d.root = scope.id
        const sid = core.addChild(d, scope.id, view('context'), { meta: { dock: PANEL } })
        panelPath = [sid]
        return
      }
      const parentPath = path.slice(0, -1)
      const parent = core.resolvePath(d, parentPath).nodes.at(-1)
      const scopeId = core.wrap(d, parent.id, path.at(-1), 'dock', name)
      const scope = d.nodes[scopeId]
      scope.slots[0].meta = { dock: { side: 'main', collapsed: false } }
      const sid = core.addChild(d, scopeId, view('context'), { meta: { dock: PANEL } })
      panelPath = [...path, sid]
    })
    if (panelPath) focusTo(ctx.ws, panelPath)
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

  const VIEWS = ['explorer', 'timeline', 'tests', 'play', 'tree', 'graph', 'compare', 'registry', 'inspector']

  document.addEventListener('cwm-connect', (e) => {
    const ws = e.detail
    ws.configure({ doc: initialDoc(), views: ['tabs', 'split', 'scroll', 'dock'], keyboard: 'window' })
    // two editors on one term both edit the same draft: a term may be mirrored
    ws.registerKind({ id: 'p37/term', label: 'Term', icon: 'λ', mirrorable: true })
    // views keep their state globally in the model: one of each
    ws.registerKind({ id: 'p37/view', label: 'View', icon: '◫' })
    // a diff of two addresses: read-only, fixed by what it compares
    ws.registerKind({ id: 'p37/diff', label: 'Diff', icon: '±' })
    ws.registerView(compare)
    ws.registerCommands({
      id: 'p37',
      items(ctx) {
        const items = VIEWS.map((v) => ({
          id: 'p37-open-' + v,
          title: 'Open ' + v,
          group: 'p37',
          run: () => ws.open('p37/view', { view: v }, { title: v }),
        }))
        items.push({
          id: 'p37-add-context',
          title: 'Add a settings panel to this container',
          group: 'p37',
          keywords: ['context', 'level', 'commit', 'scope', 'settings'],
          // a panel sets tree / commit / level for everything in its container
          run: () => addPanel(ctx),
        })
        items.push({
          id: 'p37-tour',
          title: 'Take the tour',
          group: 'p37',
          keywords: ['help', 'tutorial', 'guide', 'intro'],
          run: () => window.p37Tour?.start(),
        })
        items.push({
          id: 'p37-reset-layout',
          title: 'Reset layout',
          group: 'p37',
          keywords: ['start over', 'default', 'fresh'],
          hint: '⌘Z undoes',
          // replaces the whole layout as one undoable step (and saves it)
          run: () => (ws.doc = initialDoc()),
        })
        const n = ctx.node
        if (n.type === 'leaf' && n.content.kind === 'p37/term' && n.content.data.tree) {
          const { tree, path } = n.content.data
          items.unshift({
            id: 'p37-compare',
            title: `Compare “${path.join('/')}” across trees`,
            group: 'p37',
            keywords: ['diff', 'side by side'],
            run: () => {
              // one undo step: the container, its payload (which trees), and its two sides
              const t = addTarget(ctx)
              let sid = null
              ctx.ws.act((d) => {
                const c = core.makeContainer('Compare ' + path.join('/'), 'compare')
                c.data = { a: tree, b: tree === 'app' ? 'mate' : 'app' }
                sid = core.addChild(d, t.container.id, c, { meta: t.meta, index: t.index, parentView: t.view })
                // the sides carry only the path: the tree comes from the container
                for (let i = 0; i < 2; i++) core.addChild(d, c.id, core.makeLeaf(path.at(-1), 'p37/term', { path }))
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

// p31: retitle a tab (a renamed term keeps its tab, under its new name)
window.p37Retitle = (node, title) => {
  try {
    const el = document.querySelector('cwm-workspace')
    const ws = typeof el?.workspace === 'function' ? el.workspace() : el?.workspace
    ws?.act?.(doc => { const n = doc.nodes[node]; if (n) n.title = title }, { key: 'title:' + node })
  } catch (e) { console.warn('p37Retitle', e) }
}
