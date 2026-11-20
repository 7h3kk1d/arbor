// First-run guided tour, as in compositional-window-management's demo
// (apps/demo/src/tour/tour.ts): driver.js spotlights a part of the screen with
// an explanation. Steps are prepared just in time: a step may first switch a
// tab (`before`), then its target is looked up, since a window's content only
// exists once its tab is showing. Steps whose windows the current layout lacks
// are skipped. Plain JS: driver.js comes as an IIFE (window.driver.js).
;(() => {
  const TOUR_KEY = 'p29-tour-v1'
  const { core } = CwmElement

  const el = () => document.querySelector('cwm-workspace')
  const ws = () => el()?.workspace
  const doc = () => el()?.doc
  const nodes = () => Object.values(doc()?.nodes ?? {})
  const byTitle = (t) => nodes().find((n) => n.title === t)

  /** The first node below `root` (inclusive) matching `f`. */
  function below(root, f) {
    const d = doc()
    const go = (id) => {
      const n = d.nodes[id]
      if (!n) return undefined
      if (f(n)) return n
      for (const s of n.slots ?? []) {
        const r = go(s.nodeId)
        if (r) return r
      }
      return undefined
    }
    return root ? go(root.id) : undefined
  }
  const col = (name) => byTitle(name)
  const viewIn = (name, v) =>
    below(col(name), (n) => n.type === 'leaf' && n.content?.kind === 'p29/view' && n.content.data?.view === v)
  const termIn = (name) => below(col(name), (n) => n.type === 'leaf' && n.content?.kind === 'p29/term')

  const visible = (e) => {
    const r = e.getBoundingClientRect()
    return r.width > 0 && r.height > 0
  }
  const firstVisible = (sel, within = document) => Array.from(within.querySelectorAll(sel)).find(visible) ?? null

  /** A container's or window's frame (in the workspace's shadow DOM). */
  const frame = (n) => (n ? firstVisible(`[data-node="${n.id}"]`, el().shadowRoot) : null)
  /** What the app draws inside a window (slotted, in the light DOM). */
  const win = (n) => {
    if (!n) return null
    for (const p of el().placements.filter((p) => p.nodeId === n.id)) {
      const w = document.querySelector(`[slot="${p.id}"]`)
      if (w && visible(w)) return w
    }
    return null
  }
  const inWin = (n, sel) => {
    const w = win(n)
    return w ? firstVisible(sel, w) : null
  }

  /** Switch every tab along the way so the node is on screen. */
  const show = (get) => () => {
    const n = get()
    const w = ws()
    if (!n || !w) return
    const p = core.occurrences(doc(), n.id, 1)[0]
    if (p) w.act((d) => core.reveal(d, p))
  }

  const kbd = (k) => `<kbd>${k}</kbd>`
  const appEx = () => viewIn('App', 'explorer')

  function steps() {
    const demo = !!(col('App') && col('Teammate') && col('Registry') && appEx())
    return [
      {
        title: 'p29: a monorepo that isn’t one',
        body:
          'An app whose dependencies are <b>grafted</b> into its own tree from a registry: one tree and one history for your code and everything it uses, while only what you need is fetched.<br><br>' +
          'Along the way: jj-style changes (every edit is a commit), merge, rebase, and conflicts that stay conflicts. About two minutes.' +
          (demo ? '' : '<br><br><i>Your layout differs from the start, so some steps are skipped. ⌘K → “Reset layout” shows the full tour.</i>'),
      },
      {
        title: 'Three parties, three stores',
        body:
          'Each column is a party with its <b>own store</b>: the <b>App</b>, a <b>Teammate</b> who cloned it, and the <b>Registry</b>. ' +
          'Nothing is shared by magic: objects move between parties by fetching, and every fetched object is checked against its hash.',
        target: () => frame(byTitle('Parties')),
        // the strip fills the screen: the card sits on it
        side: 'over',
        align: 'center',
        requires: () => !!byTitle('Parties'),
      },
      {
        title: 'Levels are views, not passes',
        body:
          'Everything can be read at any level: <b>text</b> (what you type) → cst → syntax tree → named → <b>resolved</b> (names become paths from their package root) → <b>linked</b> (name-free, shared) → <b>value</b>.<br><br>' +
          '<b>↳ absolute</b> sits apart: the same paths rooted at the app, one per graft site. Linking never reads it; a property test checks the two agree.',
        target: () => firstVisible('.pipe'),
        side: 'bottom',
      },
      {
        title: 'Dependencies are grafts',
        body:
          'A <b>⇢ graft</b> pins another party’s history by hash, inside your tree: <code>deps/blog</code> is blog@v2, which has its own <code>deps/base</code>@v2. Several versions of base coexist, and identical terms are stored once.<br><br>' +
          'A graft is <b>sealed</b>: grafting fetches nothing. ' +
          '◳ opens it (fetches its own code; its dependencies stay sealed), ⇡ upgrades it to the registry’s latest carrying your patches, ⊻ squashes its patches.',
        before: show(appEx),
        target: () => inWin(appEx(), '.xrow.dir.graft'),
        side: 'right',
        requires: () => !!appEx(),
      },
      {
        title: 'Every edit is a commit',
        body:
          'As in jj, there is no staging step. Each edit snapshots a commit that <b>amends the current change</b>; the change id (here, once you edit) stays the same while its commits evolve.<br><br>' +
          '<b>New change</b> starts the next one. ⊻ squashes into the change below, ↶ undoes the last edit, ✕ abandons the change. Editing inside an opened graft makes a patch on top of the pinned version.',
        before: show(appEx),
        target: () => inWin(appEx(), '.scm'),
        side: 'right',
        requires: () => !!appEx(),
      },
      {
        title: 'Terms are edited as text',
        body:
          'Type here: every keystroke is a commit, and the status shows the value or what is missing. A name like <code>deps/blog/postUrl</code> is looked up from the term’s directory upward to its package root; a grafted package can’t see your names.',
        before: show(() => termIn('App')),
        target: () => win(termIn('App')),
        side: 'left',
        requires: () => !!termIn('App'),
      },
      {
        title: 'History shows changes',
        body:
          'One column per <b>change</b>, not per keystroke; the snapshots inside a change are its evolution (in the private operation log). Rows are names, at the level you pick; directories and grafts unfold in place.',
        before: show(() => viewIn('App', 'timeline')),
        target: () => win(viewIn('App', 'timeline')),
        side: 'left',
        requires: () => !!viewIn('App', 'timeline'),
      },
      {
        title: 'Merge, rebase, install',
        body:
          '<b>merge from…</b> joins another tree: per directory, three-way, fast-forwarding where one side contains the other. <b>rebase onto…</b> replays this tree’s changes onto another; a change that becomes empty drops out. <b>install</b> fetches what this tree lacks from the other parties.<br><br>' +
          'Merges are <b>convergent</b>: merging a into b gives the same commit as b into a.',
        before: show(appEx),
        target: () => inWin(appEx(), '.syncrow'),
        side: 'right',
        requires: () => !!appEx(),
      },
      {
        title: 'Conflicts stay conflicts',
        body:
          'When both sides change a term, the merged entry is a <b>conflict object</b> (adds and removes, as in jj), committed like anything else. It is never resolved silently: each level maps the sides, and the conflict disappears only at the levels where they agree. Two formattings of the same code conflict as text but not as a syntax tree.<br><br>' +
          'Open a ⚠ entry to see where it still differs, take a side, or edit it as <code>&lt;&lt;&lt;&lt;&lt;&lt;&lt;</code> markers. A deletion against a change stays a conflict at every level.',
      },
      {
        title: 'A teammate’s shallow clone',
        body:
          'The teammate fetched the app’s own code from the app, and its dependencies from the registry, by hash and without history. Their store holds only that: a path through something unfetched is <b>unavailable</b>, never looked up somewhere else.<br><br>' +
          'Edit here too, then merge or rebase between the two columns.',
        target: () => frame(col('Teammate')),
        side: 'left',
        requires: () => !!col('Teammate'),
      },
      {
        title: 'The registry',
        body:
          'One history per package; a version is a commit in it, and the index maps <code>pkg/version</code> to that commit. <b>graft</b> pins a version into a tree, sealed.<br><br>' +
          '<b>unlist</b> removes a version from the index only: everything that already pins it still builds, and its objects stay fetchable by hash. (Left-pad would not have broken anyone.)',
        before: show(() => viewIn('Registry', 'registry')),
        target: () => win(viewIn('Registry', 'registry')) ?? frame(col('Registry')),
        side: 'left',
        requires: () => !!col('Registry'),
      },
      {
        title: 'Your turn',
        body:
          `Try: ◳ open <code>deps/comments</code>, change something in it, then ⇡ upgrade it and watch the patch be carried along (or drop out). Or edit the same term in both columns and merge.<br><br>` +
          `${kbd('⌘K')} opens the palette: more views, a settings panel for any container, “Reset layout”. ` +
          'Replay this tour any time with the <b>?</b> button or ⌘K → “Take the tour”.',
        target: () => document.querySelector('.tourbtn'),
        side: 'bottom',
      },
    ]
  }

  const wait = (ms) => new Promise((r) => setTimeout(r, ms))
  let active = null

  function start() {
    if (active?.isActive()) return
    if (!window.driver?.js?.driver || !el()?.doc) return
    const list = steps().filter((s) => !s.requires || s.requires())
    const ds = list.map((s) => ({ popover: { title: s.title, description: s.body, side: s.side, align: s.align ?? 'start' } }))
    ds[0].popover.nextBtnText = 'Start the tour →'
    ds[0].popover.showButtons = ['next', 'close']
    ds[ds.length - 1].popover.doneBtnText = 'Done'

    const prepare = async (i) => {
      const s = list[i]
      if (s.before) {
        s.before()
        await wait(250) // let the workspace place the window and the app draw it
      }
      ds[i].element = s.target?.() ?? undefined
    }
    let busy = false
    const go = async (i) => {
      if (busy) return
      if (i >= list.length) return d.destroy()
      if (i < 0) return
      busy = true
      await prepare(i)
      busy = false
      d.moveTo(i)
    }

    const d = window.driver.js.driver({
      steps: ds,
      showProgress: true,
      progressText: '{{current}} / {{total}}',
      popoverClass: 'p29-tour',
      stagePadding: 6,
      stageRadius: 8,
      overlayOpacity: 0.7,
      smoothScroll: true,
      disableActiveInteraction: true,
      onNextClick: () => void go((d.getActiveIndex() ?? -1) + 1),
      onPrevClick: () => void go((d.getActiveIndex() ?? 1) - 1),
      onDestroyed: () => {
        active = null
        try {
          localStorage.setItem(TOUR_KEY, 'done')
        } catch {
          /* private mode: the tour may show again next time */
        }
      },
    })
    active = d
    void prepare(0).then(() => d.drive(0))
  }

  window.p29Tour = { start }

  // Show the tour on a first visit, once the workspace has drawn.
  document.addEventListener('cwm-connect', () => {
    let seen = false
    try {
      seen = !!localStorage.getItem(TOUR_KEY)
    } catch {
      seen = true
    }
    if (!seen) setTimeout(start, 900)
  })
})()
