// First-run guided tour, as in compositional-window-management's demo
// (apps/demo/src/tour/tour.ts): driver.js spotlights a part of the screen with
// an explanation. Steps are prepared just in time: a step may first switch a
// tab (`before`), then its target is looked up, since a window's content only
// exists once its tab is showing. Steps whose windows the current layout lacks
// are skipped. Plain JS: driver.js comes as an IIFE (window.driver.js).
;(() => {
  const TOUR_KEY = 'p33-tour-v1'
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
    below(col(name), (n) => n.type === 'leaf' && n.content?.kind === 'p33/view' && n.content.data?.view === v)
  const termIn = (name) => below(col(name), (n) => n.type === 'leaf' && n.content?.kind === 'p33/term')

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
        title: 'p32: tests are part of the tree',
        body:
          'An app whose dependencies are <b>grafted</b> into its own tree from a registry, in a typed language where a type error is a <b>mark</b>, never a rejection.<br><br>' +
          'p32 makes tests first-class: <code>expect a == b</code> (or <code>expect</code> on a Bool) makes a check, and any term of type <code>Test</code> or <code>[Test]</code> is a test. Its result is a level like any other: computed once per typed hash, so it reruns only when it or something it uses changes.<br><br>' +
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
          'Everything can be read at any level: <b>text</b> (what you type) → cst → syntax tree → named → <b>resolved</b> (a name is a path down from its directory, or open) → <b>linked</b> (each directory on its own, open names left open) → <b>wired</b> (as its containers wire it) → <b>typed</b> (every term with a type, and marks where it is wrong) → <b>code</b> (closure-converted, one code object per term) → <b>value</b>.<br><br>' +
          'Open <code>lib/peek</code>: it uses <code>Counter.t</code> as a number, so it is marked and its value is indeterminate, while everything else still runs. A merge conflict is a typed hole the same way.<br><br>' +
          'Up to linked, a directory means the same wherever it is mounted, plain or grafted. Only wired depends on where it sits.',
        target: () => firstVisible('.pipe'),
        side: 'bottom',
      },
      {
        title: 'Tests',
        body:
          'The <b>tests</b> tab lists every test with its result, grouped by directory with roll-ups, and says whether each was <b>rerun</b> for this commit or <b>reused</b> (nothing it uses changed). A dot per commit is its history: click one to move the cursor there.<br><br>' +
          'Pick <code>homePage</code>: each check is quoted from the text, a failing one shows what it got beside what it expected, and the report says which commit broke it and what it uses. A term’s editor says which tests use it; the scrubber marks each commit ✓ or ✗.<br><br>' +
          'Results belong to the <b>wired</b> term: kit’s own <code>listTests</code> runs inside the app, as the app wires it.',
        target: () => firstVisible('.testsview'),
        side: 'left',
        requires: () => !!firstVisible('.testsview'),
      },
      {
        title: 'Dependencies are grafts',
        body:
          'A <b>⇢ graft</b> pins another party’s history by hash, inside your tree: <code>deps/blog</code> is blog@1.1.0, which grafts markdown, which grafts base@1.1.0, while the app itself uses base@2.0.0. Several versions coexist, and identical terms are stored once.<br><br>' +
          'A dependency is <b>pinned</b>: one row in your tree, by version. Your code can use it as soon as its code is in this party’s store; <b>add dependency…</b> (below, in any party’s tree) pins a version and installs its code, as <code>npm install &lt;pkg&gt;</code> does. <b>install</b> fetches whatever else the tree is missing.<br><br>' +
          '◳ <b>edit</b> is only for changing it, never for using it: it unfolds the dependency (its own dependencies stay pinned). Unfolding alone changes nothing; your first edit inside makes a <b>patch</b>, a commit on the package’s own history whose parent is the pinned version. ' +
          '<b>version…</b> moves it to any version, newer or older, and replays your patches onto it (the commits since the release it sits on); a patch the new version already contains drops out, and one that survives keeps its change id. Choosing a package you already have in <b>add dependency…</b> does the same. To pin an exact commit instead of a version, open any commit (in a timeline, the registry, a commit’s parents) and <b>⧉ copy</b> it, then <b>⇣</b> on the dependency’s row. To drop your patches, remove it and add it again. ⊻ squashes its patches.',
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
          'Type here: every keystroke is a commit, and the status shows the value or what is missing. A name is looked up <i>down</i> from the term’s directory only. Anything else is open until a directory above <b>wires</b> it; the editor does that as you type, at the lowest directory that has the name. Hover a term’s dot to see what it leaves open on its own.',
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
        title: 'Dependencies, merge, rebase, install',
        body:
          '<b>add dependency…</b> grafts a registry version at <code>deps/&lt;pkg&gt;</code> and installs it. <b>install</b> fetches what this tree needs to run from the other parties: the code at every pinned version, dependencies of dependencies included, but no history. ' +
          '<b>merge from…</b> and <b>rebase onto…</b> first fetch the other tree with its full history. Merge joins it: per directory, three-way, fast-forwarding where one side contains the other. Rebase replays this tree’s changes onto it; a change that becomes empty drops out.<br><br>' +
          'A dependency both sides changed merges like <code>git pull --rebase</code>, never with a merge commit inside it: one side’s dependency is kept and the other side’s patches are replayed on top (yours on top of theirs; on top of whichever side changed the version). If both changed the version, differently, or one removed it, it is a <b>version conflict</b>: take a side. “Upstream” is everything the registry ever published, so unlisting changes nothing here.<br><br>' +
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
        title: 'A teammate’s clone',
        body:
          'The teammate cloned the app’s own code and history from the app, without entering its grafts, then installed the dependencies from the registry: code at the pinned versions, no history. Their store holds only that: a path through something unfetched is <b>unavailable</b>, never looked up somewhere else.<br><br>' +
          'They have two changes of their own and one in progress. One sets <code>config/postsPerPage</code>, which the app changed too: merge them to see a conflict.',
        target: () => frame(col('Teammate')),
        side: 'left',
        requires: () => !!col('Teammate'),
      },
      {
        title: 'The registry',
        body:
          'The registry is a tree like any other: <code>packages/&lt;pkg&gt;/</code> holds each package, and that directory’s history is the package’s line; <code>index/&lt;pkg&gt;/&lt;version&gt;</code> is a tag, a graft of a commit on that line. <b>⇄ tree view</b> shows it as that tree (and edits it, like any tree); <b>⇄ packages view</b> goes back. Consumers add a version from their own tree (<b>add dependency…</b>).<br><br>' +
          '<b>unlist</b> removes a version from the index only: everything that already pins it still builds, and its objects stay fetchable by hash. (Left-pad would not have broken anyone.)',
        before: show(() => viewIn('Registry', 'registry')),
        target: () => win(viewIn('Registry', 'registry')) ?? frame(col('Registry')),
        side: 'left',
        requires: () => !!col('Registry'),
      },
      {
        title: 'Your turn',
        body:
          `Try: <code>deps/comments</code> is 1.1.0 plus a local patch pinning its base to 1.1.0 for a security fix. Pick 1.2.0 from its <b>version…</b> menu: it ships the same fix, so the patch drops out. Go back to 1.0.0 and the patch is replayed there instead. Or, in the App column, <b>merge from…</b> the teammate and resolve the page-size conflict.<br><br>` +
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
      popoverClass: 'p33-tour',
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

  window.p33Tour = { start }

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
