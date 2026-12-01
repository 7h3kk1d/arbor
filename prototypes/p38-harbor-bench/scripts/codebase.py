#!/usr/bin/env python3
"""p38: what the swarm built, as one page. Writes RUN_DIR/codebase.html.

    scripts/codebase.py RUN_DIR

For each package, its published head (arbor: the maintainer's checkout; git:
main of its repo, with its submodules): its terms with their text, type,
status and value, which tests use each, the names each uses (linked to their
definitions, across packages), its dependencies and the release each is
pinned to, and its releases. Answers show whether they are right.
"""
import html, json, os, pathlib, re, subprocess, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import score  # noqa: E402

P38 = score.P38


def run_p38(d, *args):
    r = subprocess.run([str(P38), "-C", str(d), *args], capture_output=True, text=True,
                       env=dict(os.environ, ARBOR_EVENTS="/dev/null", P38_FUEL="200000000"))
    return r.stdout


def releases_arbor(run):
    """release hash -> 'pkg vN', from every party's .arbor/releases"""
    out = {}
    for d in (run / "parties").iterdir():
        rd = d / ".arbor" / "releases"
        if rd.is_dir() and "-on-" not in d.name:
            for f in rd.iterdir():
                out[f.read_text().strip()] = f"{d.name} {f.name}"
    return out


def package_view(run, cfg, pkg, vcs, tmp, rel_names, labels, mono=None):
    name = pkg["name"]
    if vcs == "mono":
        # one repository: this package's directories of main; no releases or pins
        libs = [p["name"] for p in cfg["packages"] if not p.get("questions")]
        mine = (lambda t: t["path"].split("/")[0] == name) if name in libs else (lambda t: t["path"].split("/")[0] not in libs)
        all_terms, rels, deps = [t for t in mono if mine(t)], [], [{"path": "(one repository)", "pin": "main"}]
    elif vcs == "arbor":
        d = run / "parties" / name
        rels = sorted(p.name for p in (d / ".arbor" / "releases").iterdir()) if (d / ".arbor" / "releases").is_dir() else []
        deps = []
        try:
            heads = json.loads(run_p38(d, "deps", "--json"))
            for g in (heads[-1]["grafts"] if heads else []):
                deps.append({"path": g["path"], "pin": rel_names.get(g["hash"], g["hash"][:10] + " (not a release)")})
        except Exception:
            pass
    else:
        d = score.git_published(run, name, tmp)
        bare = run / "git" / f"{name}.git"
        rels = subprocess.run(["git", "--git-dir", str(bare), "tag", "--sort=version:refname"], capture_output=True, text=True).stdout.split()
        deps = []
        for line in subprocess.run(["git", "-C", str(d), "submodule", "status", "--recursive"], capture_output=True, text=True).stdout.split("\n"):
            parts = line.split()
            if len(parts) >= 2:
                tag = subprocess.run(["git", "-C", str(d / parts[1]), "describe", "--tags", "--exact-match"],
                                     capture_output=True, text=True).stdout.strip()
                deps.append({"path": parts[1], "pin": f"{pathlib.Path(parts[1]).name} {tag}" if tag else parts[0].lstrip("+-U")[:10] + " (not a tag)"})
    if vcs != "mono":
        all_terms = score.status(d)
    terms = []
    for t in all_terms:
        if t["path"].startswith("data/"):
            t = dict(t, text=f"(data file, {len(t.get('text') or '')} bytes)", value=(t.get("value") or "")[:200] + " …")
        terms.append(t)
    answers = {}
    if pkg.get("questions"):
        for r in score.score_answers(terms, labels, pkg["questions"]):
            answers[f"answers/q{r['id']}"] = {"correct": r["correct"], "pasted": r["pasted"],
                                              "expected": " ".join(f"@{a}[{b}]" for a, b in labels[r["id"]]["common_answers"])}
    return {"name": name, "kind": "analysis" if pkg.get("questions") else "library", "releases": rels,
            "deps": deps, "terms": terms, "answers": answers}


PAGE = """<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Swarm codebase</title>
<style>
:root{--bg:#fbfbfa;--panel:#fff;--line:#e4e4e0;--text:#1d1d1b;--muted:#6b6b66;--accent:#2f6fdb;--ok:#2e8b57;--bad:#c0392b;--warn:#b7791f;--code:#f4f4f1}
@media (prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#121316;--panel:#191b1f;--line:#2a2d33;--text:#e7e7e4;--muted:#9a9a94;--accent:#6ea0ff;--ok:#5cc98a;--bad:#ff7a6b;--warn:#e0b050;--code:#202329}}
:root[data-theme=dark]{--bg:#121316;--panel:#191b1f;--line:#2a2d33;--text:#e7e7e4;--muted:#9a9a94;--accent:#6ea0ff;--ok:#5cc98a;--bad:#ff7a6b;--warn:#e0b050;--code:#202329}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:14px/1.5 system-ui,-apple-system,sans-serif}
header{padding:14px 20px;border-bottom:1px solid var(--line);display:flex;gap:16px;align-items:baseline;flex-wrap:wrap}
header h1{font-size:16px;margin:0}header .m{color:var(--muted)}
.wrap{display:grid;grid-template-columns:300px 1fr;min-height:calc(100vh - 52px)}
nav{border-right:1px solid var(--line);overflow:auto;max-height:calc(100vh - 52px);position:sticky;top:0;padding:8px 0}
nav .pkg{padding:8px 16px 4px;font-weight:600;display:flex;justify-content:space-between;gap:8px}
nav .pkg small{color:var(--muted);font-weight:400}
nav a{display:block;padding:2px 16px 2px 26px;color:var(--text);text-decoration:none;font:12.5px ui-monospace,Menlo,monospace;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
nav a:hover,nav a.on{background:var(--code)}
.dot{display:inline-block;width:7px;height:7px;border-radius:50%;margin-right:6px;background:var(--muted)}
.dot.ok{background:var(--ok)}.dot.bad{background:var(--bad)}.dot.warn{background:var(--warn)}
main{padding:20px 24px;max-width:1100px;min-width:0}
.card{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:16px;margin-bottom:16px}
.card h2{margin:0 0 6px;font:600 15px ui-monospace,Menlo,monospace;word-break:break-all}
pre{background:var(--code);padding:12px;border-radius:6px;overflow:auto;font:12.5px/1.5 ui-monospace,Menlo,monospace;margin:8px 0;white-space:pre-wrap;word-break:break-word}
.kv{display:grid;grid-template-columns:110px 1fr;gap:4px 12px;font-size:13px}.kv div:nth-child(odd){color:var(--muted)}
.tag{display:inline-block;border:1px solid var(--line);border-radius:10px;padding:0 8px;font-size:12px;margin:2px 4px 2px 0}
a.ref{color:var(--accent);text-decoration:none;font-family:ui-monospace,Menlo,monospace}a.ref:hover{text-decoration:underline}
.ok{color:var(--ok)}.bad{color:var(--bad)}.muted{color:var(--muted)}
@media (max-width:760px){.wrap{grid-template-columns:1fr}nav{position:static;max-height:40vh;border-right:0;border-bottom:1px solid var(--line)}main{padding:16px}}
</style></head><body>
<header><h1>Swarm codebase</h1><span class="m" id="sub"></span></header>
<div class="wrap"><nav id="nav"></nav><main id="main"></main></div>
<script>
const D = __DATA__;
const esc = s => String(s ?? "").replace(/[&<>"]/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]));
const id = (p, t) => p + "::" + t;
const all = {}; D.packages.forEach(p => p.terms.forEach(t => all[id(p.name, t.path)] = [p, t]));
function resolve(p, name) {  // a name used in p: its own term, or a dependency's (deps/X/... -> package X)
  if (all[id(p.name, name)]) return id(p.name, name);
  const m = name.match(/^(?:.*\\/)?deps\\/([^/]+)\\/(.*)$/); if (m && all[id(m[1], m[2])]) return id(m[1], m[2]);
  return null;
}
function dot(p, t) {
  const a = p.answers[t.path]; if (a) return a.correct ? "ok" : "bad";
  if (t.test) return String(t.test).startsWith("pass") ? "ok" : "bad";
  return t.complete ? (t.tested_by && t.tested_by.length ? "ok" : "") : "warn";
}
document.getElementById("sub").textContent = `${D.vcs} arm · ${D.run} · ${D.packages.length} packages · ${D.packages.reduce((n,p)=>n+p.terms.filter(t=>!t.path.startsWith("data/")).length,0)} terms`;
const nav = document.getElementById("nav");
nav.innerHTML = D.packages.map(p => {
  const ts = p.terms.filter(t => !t.path.startsWith("deps/"));
  const right = p.kind === "analysis" ? `${Object.values(p.answers).filter(a=>a.correct).length}/${Object.keys(p.answers).length} right` : `${p.releases.length ? p.releases[p.releases.length-1] : "no release"}`;
  return `<div class="pkg"><a class="ref" style="padding:0" href="#${encodeURIComponent(id(p.name,""))}">${esc(p.name)}</a><small>${esc(right)}</small></div>` +
    ts.map(t => `<a href="#${encodeURIComponent(id(p.name, t.path))}"><span class="dot ${dot(p,t)}"></span>${esc(t.path)}</a>`).join("");
}).join("");
function pkgView(p) {
  return `<div class="card"><h2>${esc(p.name)} <span class="muted">(${p.kind})</span></h2><div class="kv">
  <div>releases</div><div>${p.releases.map(r=>`<span class="tag">${esc(r)}</span>`).join("") || "none"}</div>
  <div>depends on</div><div>${p.deps.map(d=>`<span class="tag">${esc(d.path)} → ${esc(d.pin)}</span>`).join("") || "nothing"}</div>
  <div>terms</div><div>${p.terms.filter(t=>!t.path.startsWith("data/")).length} (${p.terms.filter(t=>t.test).length} tests)</div></div></div>`;
}
function termView(p, t) {
  const a = p.answers[t.path];
  const uses = (t.names || []).map(n => { const r = resolve(p, n.reaches || n.name); return r ? `<a class="ref" href="#${encodeURIComponent(r)}">${esc(n.name)}</a>` : `<span class="tag">${esc(n.name)}</span>`; }).join(" ");
  const usedBy = D.packages.flatMap(q => q.terms.filter(u => (u.names||[]).some(n => resolve(q, n.reaches || n.name) === id(p.name, t.path))).map(u => `<a class="ref" href="#${encodeURIComponent(id(q.name,u.path))}">${esc(q.name)}:${esc(u.path)}</a>`)).join(" ");
  const tests = (t.tested_by || []).map(x => `<a class="ref" href="#${encodeURIComponent(id(p.name, x.test))}">${esc(x.test)}</a> <span class="${x.outcome==="pass"?"ok":"bad"}">${esc(x.outcome)}</span>`).join(", ");
  return `<div class="card"><h2>${esc(p.name)} : ${esc(t.path)}</h2><div class="kv">
   <div>status</div><div>${esc(t.status)}${t.failure ? " — " + esc(t.failure) : ""}</div>
   <div>type</div><div><code>${esc(t.type)}</code></div>
   <div>value</div><div><code>${esc((t.value||"").slice(0,400))}</code></div>
   ${a ? `<div>answer</div><div class="${a.correct?"ok":"bad"}">${a.correct?"right":"wrong"}${a.pasted?" (pasted)":""} — expected <code>${esc(a.expected)}</code></div>` : ""}
   ${t.test ? `<div>test</div><div>${esc(t.test)}</div>` : ""}
   <div>tested by</div><div>${tests || '<span class="muted">no tests</span>'}</div>
   <div>uses</div><div>${uses || '<span class="muted">nothing named</span>'}</div>
   <div>used by</div><div>${usedBy || '<span class="muted">nothing</span>'}</div></div>
   <pre>${esc(t.text)}</pre>${(t.marks||[]).map(m=>`<div class="bad">⚠ ${esc(m.message)}</div>`).join("")}</div>`;
}
function show() {
  const h = decodeURIComponent(location.hash.slice(1));
  const main = document.getElementById("main");
  nav.querySelectorAll("a").forEach(a => a.classList.toggle("on", decodeURIComponent(a.getAttribute("href").slice(1)) === h));
  if (all[h]) { const [p,t] = all[h]; main.innerHTML = pkgView(p) + termView(p,t); return; }
  const p = D.packages.find(q => id(q.name,"") === h) || D.packages[0];
  main.innerHTML = pkgView(p) + p.terms.filter(t=>!t.path.startsWith("data/") && !t.path.startsWith("deps/")).map(t=>termView(p,t)).join("");
}
window.addEventListener("hashchange", show); show();
</script></body></html>"""


def main():
    run = pathlib.Path(sys.argv[1]).resolve()
    cfg = json.load(open(run / "config.json"))
    vcs = cfg.get("vcs", "arbor")
    labels = {}
    for l in open(cfg["labels"]):
        x = json.loads(l)
        labels[x["id"]] = x
    rel_names = releases_arbor(run) if vcs == "arbor" else {}
    with tempfile.TemporaryDirectory() as tmp:
        mono = score.status(score.git_published(run, "mono", tmp)) if vcs == "mono" else None
        pkgs = [package_view(run, cfg, p, vcs, tmp, rel_names, labels, mono) for p in cfg["packages"]]
    data = {"vcs": vcs, "run": run.name, "packages": pkgs}
    page = PAGE.replace("__DATA__", json.dumps(data).replace("</", "<\\/"))
    (run / "codebase.html").write_text(page)
    print(f"wrote {run / 'codebase.html'}")


if __name__ == "__main__":
    main()
